import importlib.util
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("build_firmware", ROOT / "tools/build_firmware.py")
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


def symbols(ram_end=0x01C09000, pool_size=240000):
    return (
        f"{ram_end:08x} g .bss 00000000 _bss_end\n"
        "01c1a000 g .pool 00000000 _pool_start\n"
        f"{0x01C1A000 + pool_size:08x} g .pool 00000000 _pool_end\n"
    )


def test_memory_gates():
    assert module.budget(symbols())["ram_free"] == 68 * 1024
    with pytest.raises(ValueError, match="RAM headroom"):
        module.budget(symbols(ram_end=0x01C1A000))
    with pytest.raises(ValueError, match="pool headroom"):
        module.budget(symbols(pool_size=360 * 1024))
    with pytest.raises(ValueError, match="missing linker symbol"):
        module.budget("")


def test_rom_calls_are_refused_without_matching_arbitrary_constants():
    with pytest.raises(ValueError, match="ROM reference"):
        module.check_rom_references("02000124: 00 00 \tcall -2 <bad: ffc00100 >")
    module.check_rom_references("02000124: 00 00 \tr1 = 16384 <normal>")


def test_import_integrity(tmp_path):
    (tmp_path / "source.c").write_bytes(b"pinned")
    manifest = {"files": {"source.c": module.sha(b"pinned")}}
    (tmp_path / "IMPORT.json").write_text(json.dumps(manifest))
    assert module.verify_import(tmp_path) == manifest
    (tmp_path / "source.c").write_bytes(b"changed")
    with pytest.raises(ValueError, match="modified platform"):
        module.verify_import(tmp_path)


def test_fingerprint_includes_new_source_not_artifacts(tmp_path):
    (tmp_path / "firmware").mkdir()
    (tmp_path / "Makefile").write_text("build")
    (tmp_path / "pyproject.toml").write_text("project")
    first = module.source_fingerprint(tmp_path)
    (tmp_path / "artifacts").mkdir()
    (tmp_path / "artifacts/private.bin").write_bytes(b"private")
    assert module.source_fingerprint(tmp_path) == first
    (tmp_path / "firmware/new.c").write_text("code")
    assert module.source_fingerprint(tmp_path) != first


def test_loader_compression_roundtrip(monkeypatch):
    monkeypatch.syspath_prepend(str(ROOT / "vendor/platform/tools"))
    import fm1pkg_make
    import lz4blk
    image = b"FELUCCA-LOADER-1" + b"fixed loader image" * 500
    wrapped = module.wrap_loader(image, fm1pkg_make, lz4blk)
    # Two JLFS headers, then [compressed length][raw length][LZ4 data].
    import struct
    position, result = 64, bytearray()
    while position < len(wrapped):
        compressed, raw = struct.unpack_from("<II", wrapped, position)
        position += 8
        decoded = lz4blk.decompress(wrapped[position:position + compressed])
        assert len(decoded) == raw
        result.extend(decoded); position += compressed
    assert bytes(result) == image
    assert module.unwrap_loader(wrapped, fm1pkg_make, lz4blk) == image
    damaged = bytearray(wrapped); damaged[-1] ^= 1
    with pytest.raises(ValueError, match="CRC"):
        module.unwrap_loader(damaged, fm1pkg_make, lz4blk)


def test_pinned_import_exists_and_is_unmodified():
    assert module.verify_import()["revision"] == "312f1035504a96ba6a36ab042f917e7c558de763"


def test_validator_rejects_unreviewed_features(monkeypatch):
    monkeypatch.syspath_prepend(str(ROOT / "tools"))
    import validate_firmware
    manifest = {
        "project": "Disposition", "board": "blackbox-v17", "product": "BlackBox_960",
        "mode": "granular", "application_range": [0x4000, 0xA3000],
        "staging_range": [0xE0000, 0xE5000], "ble": False, "persistence": False,
        "memory": {"ram_free": 4096, "pool_free": 8192}, "offline_loader_test": "passed",
        "preserved_head_sha256": validate_firmware.HEAD_SHA,
    }
    validate_firmware.validate_metadata(manifest)
    with pytest.raises(ValueError, match="feature flags"):
        validate_firmware.validate_metadata({**manifest, "ble": True})
    with pytest.raises(ValueError, match="write boundaries"):
        validate_firmware.validate_metadata({**manifest, "application_range": [0, 0xFF000]})
