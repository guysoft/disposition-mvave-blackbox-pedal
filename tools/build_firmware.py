#!/usr/bin/env python3
"""Build and offline-validate a V17 Disposition package. Never opens a device."""
import argparse
import hashlib
import importlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / "vendor/platform"
APP_XIP = 0x02000120
APP_LO, APP_HI = 0x4000, 0xA3000
PROFILE = "blackbox-v17"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def verify_import(root=VENDOR):
    manifest = json.loads((root / "IMPORT.json").read_text())
    for name, expected in manifest["files"].items():
        if sha((root / name).read_bytes()) != expected:
            raise ValueError(f"modified platform import: {name}")
    return manifest


def source_fingerprint(root=ROOT):
    digest = hashlib.sha256()
    files = []
    for directory in ("firmware", "tools", "tests", "vendor"):
        files.extend(p for p in (root / directory).rglob("*")
                     if p.is_file() and "__pycache__" not in p.parts and p.suffix != ".pyc")
    files.extend(root / name for name in ("Makefile", "pyproject.toml"))
    for path in sorted(files):
        digest.update(path.relative_to(root).as_posix().encode() + b"\0")
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


def symbol(symbols, name):
    found = re.search(r"^([0-9a-fA-F]+)\s.*\s" + re.escape(name) + r"$", symbols, re.M)
    if not found:
        raise ValueError(f"missing linker symbol {name}")
    return int(found[1], 16)


def budget(symbols):
    ram = symbol(symbols, "_bss_end") - 0x01C08000
    pool = symbol(symbols, "_pool_end") - symbol(symbols, "_pool_start")
    if ram < 0 or ram > 72 * 1024 - 4096:
        raise ValueError(f"general RAM headroom below 4096 bytes: {ram}")
    if pool < 0 or pool > 360 * 1024 - 8192:
        raise ValueError(f"pool headroom below 8192 bytes: {pool}")
    return {"ram_used": ram, "ram_free": 72 * 1024 - ram,
            "pool_used": pool, "pool_free": 360 * 1024 - pool}


def check_rom_references(disassembly):
    """Same decoded-instruction check as the platform builder, not a byte scan."""
    line_pattern = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*\t(.*)$")
    for line in disassembly.splitlines():
        instruction = line_pattern.match(line)
        if not instruction:
            continue
        for decimal, hexadecimal in re.findall(
                r"= (-?\d+) <|call -?\d+ <[^:>]*: ([0-9a-f]+) >", instruction[3]):
            value = (int(decimal) if decimal else int(hexadecimal, 16)) & 0xFFFFFFFF
            if 0xFFC00000 <= value < 0xFFD00000:
                raise ValueError(f"unexpected ROM reference: {line.strip()}")


def wrap_loader(image, fmt, lz4):
    blocks = bytearray()
    for offset in range(0, len(image), 4096):
        raw = image[offset:offset + 4096]
        compressed = lz4.compress(raw)
        if len(compressed) > 4096 or lz4.decompress(compressed) != raw:
            raise ValueError("invalid loader compression")
        blocks += struct.pack("<II", len(compressed), len(raw)) + compressed

    def header(crc, a, b, attributes):
        body = struct.pack("<HIIBBH16s", crc, a, b, attributes, 0, 0, b"usb_hid_ota.bin")
        return struct.pack("<H", fmt.crc16(body)) + body

    inner = header(fmt.crc16(image), len(image), 0x01C0A800, 0)
    body = inner + blocks
    result = header(fmt.crc16(body), 0x20, len(body), 0x41) + body
    if len(result) >= 0x4F00:
        raise ValueError("update loader exceeds staging budget")
    return result


def unwrap_loader(data, fmt, lz4):
    if len(data) < 64 or len(data) >= 0x4F00:
        raise ValueError("invalid staged loader size")
    for offset in (0, 32):
        if fmt.crc16(data[offset + 2:offset + 32]) != int.from_bytes(data[offset:offset + 2], "little"):
            raise ValueError("loader header CRC mismatch")
        if data[offset + 16:offset + 32].rstrip(b"\0") != b"usb_hid_ota.bin":
            raise ValueError("unexpected loader name")
    expected_crc, start, length = struct.unpack_from("<HII", data, 2)
    if start != 32 or length != len(data) - 32 or fmt.crc16(data[32:]) != expected_crc:
        raise ValueError("loader outer bounds/CRC mismatch")
    image_crc, image_size, address = struct.unpack_from("<HII", data, 34)
    if not 0 < image_size <= 0x14000 or address != 0x01C0A800:
        raise ValueError("invalid loader RAM image")
    position, image = 64, bytearray()
    while position < len(data):
        if position + 8 > len(data):
            raise ValueError("truncated loader block")
        compressed, raw = struct.unpack_from("<II", data, position)
        position += 8
        if not 0 < compressed <= 4096 or not 0 < raw <= 4096 or compressed > len(data) - position:
            raise ValueError("invalid loader block bounds")
        decoded = lz4.decompress(data[position:position + compressed])
        if len(decoded) != raw or len(image) + raw > image_size:
            raise ValueError("invalid loader decoded length")
        image.extend(decoded); position += compressed
    if len(image) != image_size or fmt.crc16(image) != image_crc:
        raise ValueError("loader image length/CRC mismatch")
    return bytes(image)


def run(command):
    result = subprocess.run(list(map(str, command)), cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise ValueError(f"command failed: {' '.join(map(str, command))}\n{result.stdout}{result.stderr}")
    if result.stderr:
        sys.stderr.write(result.stderr)
    return result.stdout


def build(toolchain, stock_path, mode, version="0.1.0-dev"):
    if mode not in ("passthrough", "granular"):
        raise ValueError("unsupported mode")
    imported = verify_import()
    sys.path.insert(0, str(VENDOR / "tools"))
    pkg = importlib.import_module("blackbox_pkg")
    fmt = importlib.import_module("fm1pkg_make")
    lz4 = importlib.import_module("lz4blk")
    stock = stock_path.read_bytes()
    donor = pkg.inspect(stock)
    pkg.validate_profile(donor, PROFILE, stock=True)
    compiler = toolchain / "pi32v2/bin/clang"
    if not compiler.is_file():
        raise ValueError("toolchain must contain pi32v2/bin/clang (no automatic installation)")
    source = source_fingerprint()
    out = ROOT / "artifacts/firmware" / PROFILE / mode / source[:16]
    out.mkdir(parents=True, exist_ok=True)
    overlay = out / "include"
    overlay.mkdir(exist_ok=True)
    # Quoted include precedence requires the unchanged flash header beside our
    # Blackbox XIP adapter, never the FM-1 plaintext mapping in the BSP.
    shutil.copyfile(VENDOR / "firmware/bsp/chip/fm1_flash.h", overlay / "fm1_flash.h")
    shutil.copyfile(VENDOR / "firmware/boards/blackbox/fm1_xip.h", overlay / "fm1_xip.h")
    (overlay / "build_identity.h").write_text(
        f'#define DP_SOURCE_HEX "{source}"\n'
        f'#define DP_MODE_TAG "{mode}"\n'
        f'#define DP_BUILD_WORD 0x{source[:8]}u\n'
        '#define DP_SOURCE_BYTES {' + ",".join(f"0x{b:02x}" for b in bytes.fromhex(source)) + '}\n'
    )
    includes = [overlay, ROOT / "firmware/boards/blackbox",
                VENDOR / "firmware/boards/blackbox", VENDOR / "firmware/bsp/chip",
                VENDOR / "firmware/bsp/boards/fm1"]
    flags = ["-target", "pi32v2", "-std=gnu11", "-Os", "-ffunction-sections", "-fno-builtin",
             "-Wall", "-Wno-unused-function", "-Wno-unused-variable",
             "-DBLACKBOX=1", f"-DBB_APP_LO={APP_LO}", f"-DBB_APP_HI={APP_HI}",
             f"-DDP_GRANULAR={int(mode == 'granular')}",
             *[f"-I{directory}" for directory in includes]]
    assembler_flags = ["-target", "pi32v2", "-c"]
    common = toolchain / "common/bin"
    linker = toolchain / "pi32v2/bin/ld"
    for name in ("crt0", "fm1_vec", "fm1_isr"):
        run([compiler, *assembler_flags, VENDOR / f"firmware/bsp/chip/{name}.S",
             "-o", out / f"{name}.o"])
    run([compiler, *flags, "-c", ROOT / "firmware/target/app.c", "-o", out / "app.o"])
    elf = out / "app.elf"
    run([linker, "-T", ROOT / "firmware/target/app.ld",
         *[out / f"{name}.o" for name in ("crt0", "fm1_vec", "fm1_isr", "app")],
         # USB playback's resampler needs the target unsigned-to-float builtin.
         *([toolchain / "pi32v2/lib/libcompiler-rt.a"] if mode == "granular" else []),
         "-o", elf])
    symbols = run([common / "objdump", "-t", elf])
    disassembly = run([common / "objdump", "-d", elf])
    ram_disassembly = run([common / "objdump", "-d", "-j", ".ram_text", elf])
    check_rom_references(disassembly)
    (out / "app.symbols").write_text(symbols)
    (out / "app.dis").write_text(disassembly)
    if symbol(symbols, "_start") != APP_XIP:
        raise ValueError("application entry does not match SPL XIP base")
    if re.search(r"\bcall\b", ram_disassembly):
        raise ValueError("RAM flash routine contains a call; unsafe while XIP is off")
    usage = budget(symbols)
    sections = {}
    for section in ("text", "ram_text", "data"):
        path = out / f"{section}.bin"
        run([common / "objcopy", "-O", "binary", "-j", f".{section}", elf, path])
        sections[section] = path.read_bytes()
    image = bytearray(sections["text"])
    for section, load in (("ram_text", "_rt_load"), ("data", "_data_load")):
        offset = symbol(symbols, load) - APP_XIP
        blob = sections[section]
        if blob:
            if offset % 4 or offset < len(image):
                raise ValueError("overlapping/misaligned application load sections")
            image += b"\xff" * (offset - len(image)) + blob
    image += b"\xff" * (-len(image) % 4)
    if image[:4] != bytes.fromhex("04818000") or len(image) > min(donor.app_size, 0x8DFBC):
        raise ValueError("application entry/size invalid")
    marker = f"Disposition/v17/{mode}/{source}".encode()
    if marker not in image or bytes.fromhex(source) not in image:
        raise ValueError("source/mode identity missing from compiled application")
    (out / "app.bin").write_bytes(image)

    run([compiler, *assembler_flags, VENDOR / "firmware/loader/crt0_ldr.S",
         "-o", out / "loader-entry.o"])
    run([compiler, *flags, "-c", ROOT / "firmware/target/loader.c", "-o", out / "loader.o"])
    loader_elf = out / "loader.elf"
    run([linker, "--gc-sections", "-e", "_start", "-T", VENDOR / "firmware/loader/loader.ld",
         out / "loader-entry.o", out / "loader.o", "-o", loader_elf])
    headers = run([common / "objdump", "-h", loader_elf])
    for line in headers.splitlines():
        fields = line.split()
        if len(fields) > 4 and fields[1].startswith(".") and int(fields[2], 16):
            if not 0x01C0A800 <= int(fields[3], 16) < 0x01C1E800:
                raise ValueError("loader section lies outside its RAM region")
    run([common / "objcopy", "-O", "binary", "-j", ".text", loader_elf, out / "loader.bin"])
    loader = (out / "loader.bin").read_bytes()
    if not loader or len(loader) > 0x14000:
        raise ValueError("empty/oversized loader")
    ota = wrap_loader(loader, fmt, lz4)
    if unwrap_loader(ota, fmt, lz4) != loader:
        raise ValueError("staged loader does not round-trip")
    (out / "ota.bin").write_bytes(ota)
    package = pkg.build(stock, bytes(image), ota, PROFILE, "BlackBox_960")
    inspected = pkg.inspect(package)
    pkg.validate_profile(inspected, PROFILE)
    if inspected.flash[:APP_LO] != donor.flash[:APP_LO]:
        raise ValueError("package modified the preserved boot head")
    package_path = out / f"disposition-v17-{mode}-960.fwsc"
    package_path.write_bytes(package)
    # Exercise the same imported loader core against simulated NOR, not hardware.
    host_test = out / "loader-host-test"
    run([os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wno-unused-function",
         f"-DBB_APP_LO={APP_LO}", f"-DBB_APP_HI={APP_HI}",
         VENDOR / "tests/blackbox/loader_test.c", "-o", host_test])
    loader_test = run([host_test, stock_path.resolve(), package_path])
    (out / "loader-test.log").write_text(loader_test)
    if source_fingerprint() != source:
        raise ValueError("source changed during build; package not qualified")
    manifest = {
        "project": "Disposition", "version": version, "board": PROFILE, "mode": mode,
        "product": "BlackBox_960", "loader_product": "ota-BlackBox_960",
        "source_sha256": source, "platform_revision": imported["revision"],
        "bsp_revision": imported["bsp_revision"], "stock_sha256": sha(stock),
        "app_bytes": len(image), "app_slot_bytes": donor.app_size,
        "application_range": [APP_LO, APP_HI], "staging_range": [0xE0000, 0xE5000],
        "preserved_head_sha256": sha(donor.flash[:APP_LO]),
        "memory": usage, "package": package_path.name, "package_sha256": sha(package),
        "loader_bytes": len(loader), "staged_loader_bytes": len(ota),
        "offline_loader_test": "passed", "hardware_tested": False,
        "automatic_flashing_qualified": False, "ble": False, "persistence": False,
        "target_cpu_measurement": "unavailable; requires hardware pilot",
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    (out / "SHA256SUMS").write_text("".join(
        f"{sha(path.read_bytes())}  {path.name}\n"
        for path in (package_path, out / "app.bin", out / "ota.bin", out / "loader.bin")
    ))
    print(json.dumps(manifest, indent=2))
    print(f"Package: {package_path.relative_to(ROOT)}")
    print(loader_test.strip())
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--toolchain", type=Path, required=True)
    parser.add_argument("--stock", type=Path, required=True, help="exact pinned official V17 package")
    parser.add_argument("--mode", choices=["passthrough", "granular"], default="passthrough")
    parser.add_argument("--version", default="0.1.0-dev", help="release tag recorded in the manifest")
    args = parser.parse_args()
    try:
        build(args.toolchain.resolve(), args.stock.resolve(), args.mode, args.version)
    except (OSError, ValueError, KeyError, ImportError) as error:
        parser.exit(2, f"REFUSED: {error}\n")


if __name__ == "__main__":
    main()
