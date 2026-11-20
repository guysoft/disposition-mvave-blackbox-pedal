import importlib.util
from pathlib import Path

import pytest

SPEC = importlib.util.spec_from_file_location(
    "import_platform", Path(__file__).resolve().parents[1] / "tools/import_platform.py"
)
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


def test_export_is_repeatable_and_keeps_hashes(tmp_path):
    files = {"LICENSE": b"licence\n", "firmware/test.c": b"source\n"}
    first = module.write_export(tmp_path, files)
    assert module.write_export(tmp_path, files) == first
    assert len(first["files"]["LICENSE"]) == 64
    assert (tmp_path / "firmware/test.c").read_bytes() == b"source\n"


def test_export_refuses_modified_files(tmp_path):
    module.write_export(tmp_path, {"test.c": b"original"})
    (tmp_path / "test.c").write_bytes(b"user changes")
    with pytest.raises(ValueError, match="modified import"):
        module.write_export(tmp_path, {"test.c": b"original"})
    assert (tmp_path / "test.c").read_bytes() == b"user changes"
