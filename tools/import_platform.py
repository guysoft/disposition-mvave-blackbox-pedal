#!/usr/bin/env python3
"""Export a pinned, licensed platform subset from an existing local Git clone.

Only committed public source is read. No downloads, dependency installs, private
artifacts, device operations, or edits to the source clone.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
REVISION = "312f1035504a96ba6a36ab042f917e7c558de763"
BSP_REVISION = "5942e68b89ab9ccd23f2c541d712ca38fe635f11"
FILES = (
    "LICENSE", "LICENSING.md", "CREDITS.md",
    "firmware/loader/crt0_ldr.S", "firmware/loader/loader.ld",
    "firmware/loader/ldr_core.c", "firmware/src/lcd.c",
    "firmware/boards/blackbox/fm1_adc.h",
    "firmware/boards/blackbox/fm1_lcd_hw.h",
    "firmware/boards/blackbox/fm1_xip.h",
    "firmware/boards/blackbox/flash_policy.h",
    "firmware/boards/blackbox/input_logic.h",
    "tools/blackbox_pkg.py", "tools/fm1pkg_make.py", "tools/lz4blk.py",
    "tools/fm1_install.py", "tools/blackbox_remote.py",
    "tests/blackbox/loader_test.c", "tests/ldr_test.c",
)


def git(source, *args):
    return subprocess.check_output(["git", "-C", str(source), *args])


def export_files(source):
    """Return path->bytes using immutable Git objects, not the working tree."""
    revision = git(source, "rev-parse", f"{REVISION}^{{commit}}").decode().strip()
    if revision != REVISION:
        raise ValueError("unexpected platform revision")
    entry = git(source, "ls-tree", REVISION, "firmware/bsp").decode()
    if f"160000 commit {BSP_REVISION}\tfirmware/bsp" not in entry:
        raise ValueError("BSP pin mismatch")
    files = {name: git(source, "show", f"{REVISION}:{name}") for name in FILES}
    names = git(source, "ls-tree", "-r", "--name-only", REVISION, "LICENSES").decode().splitlines()
    files.update({name: git(source, "show", f"{REVISION}:{name}") for name in names})
    bsp = source / "firmware" / "bsp"
    names = git(bsp, "ls-tree", "-r", "--name-only", BSP_REVISION).decode().splitlines()
    for name in names:
        if name.startswith(("chip/", "boards/fm1/")) or "/" not in name:
            files[f"firmware/bsp/{name}"] = git(bsp, "show", f"{BSP_REVISION}:{name}")
    return files


def write_export(destination, files):
    """Refuse to overwrite changes to an earlier import."""
    for name, content in files.items():
        path = destination / name
        if path.exists() and path.read_bytes() != content:
            raise ValueError(f"refusing to replace modified import: {path}")
    manifest = {
        "repository": "https://github.com/guysoft/blackbox-fm1",
        "revision": REVISION,
        "bsp_repository": "https://github.com/hugelton/felucca-bsp",
        "bsp_revision": BSP_REVISION,
        "files": {name: hashlib.sha256(content).hexdigest() for name, content in sorted(files.items())},
    }
    encoded = json.dumps(manifest, indent=2) + "\n"
    manifest_path = destination / "IMPORT.json"
    if manifest_path.exists():
        previous = json.loads(manifest_path.read_text())
        if any(previous.get(key) != manifest[key] for key in
               ("repository", "revision", "bsp_repository", "bsp_revision")):
            raise ValueError("refusing to replace a different import manifest")
        if any(manifest["files"].get(name) != digest for name, digest in previous["files"].items()):
            raise ValueError("refusing to change an earlier imported file")
    for name, content in files.items():
        path = destination / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
    manifest_path.write_text(encoded)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    args = parser.parse_args()
    try:
        manifest = write_export(ROOT / "vendor" / "platform", export_files(args.source.resolve()))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"REFUSED: {error}\n")
    print(f"Imported {len(manifest['files'])} pinned source/licence files; no device access.")


if __name__ == "__main__":
    main()
