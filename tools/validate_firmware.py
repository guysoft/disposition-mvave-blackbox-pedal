#!/usr/bin/env python3
"""Offline verification of a current-source V17 build. Never installs it."""
import argparse
import importlib
import json
from pathlib import Path
import sys

from build_firmware import (
    APP_LO, APP_HI, PROFILE, VENDOR, source_fingerprint, verify_import, sha, unwrap_loader,
)

HEAD_SHA = "d540d2217091c3eb8948bcdcc7133375256cf2d764cf9d024870255e1554ddcf"


def validate_metadata(manifest):
    if (manifest.get("project"), manifest.get("board"), manifest.get("product")) != (
            "Disposition", PROFILE, "BlackBox_960"):
        raise ValueError("wrong project, profile or identity")
    if manifest.get("mode") not in ("passthrough", "granular"):
        raise ValueError("unsupported mode")
    if manifest.get("application_range") != [APP_LO, APP_HI] or manifest.get("staging_range") != [0xE0000, 0xE5000]:
        raise ValueError("unexpected write boundaries")
    if manifest.get("ble") is not False or manifest.get("persistence") is not False:
        raise ValueError("unreviewed radio/storage feature flags")
    memory = manifest["memory"]
    if memory["ram_free"] < 4096 or memory["pool_free"] < 8192:
        raise ValueError("insufficient memory headroom")
    if manifest.get("offline_loader_test") != "passed":
        raise ValueError("offline loader test did not pass")
    if manifest.get("preserved_head_sha256") != HEAD_SHA:
        raise ValueError("unexpected V17 boot head")


def validate(path):
    manifest = json.loads((path.parent / "manifest.json").read_text())
    validate_metadata(manifest)
    verify_import()
    if manifest["source_sha256"] != source_fingerprint():
        raise ValueError("build is stale: rebuild from the current source")
    raw = path.read_bytes()
    if manifest["package"] != path.name or manifest["package_sha256"] != sha(raw):
        raise ValueError("package hash/name mismatch")
    sys.path.insert(0, str(VENDOR / "tools"))
    pkg = importlib.import_module("blackbox_pkg")
    inspected = pkg.inspect(raw)
    pkg.validate_profile(inspected, PROFILE)
    if inspected.product != manifest["product"] or sha(inspected.flash[:APP_LO]) != HEAD_SHA:
        raise ValueError("package identity or preserved head mismatch")
    if manifest["stock_sha256"] != pkg.PROFILES[PROFILE]["stock_sha256"]:
        raise ValueError("unexpected stock reference")
    app = (path.parent / "app.bin").read_bytes()
    if len(app) != manifest["app_bytes"] or inspected.area[0x120:0x120 + len(app)] != app:
        raise ValueError("application mismatch")
    identity = f"Disposition/v17/{manifest['mode']}/{manifest['source_sha256']}".encode()
    if identity not in app or bytes.fromhex(manifest["source_sha256"]) not in app:
        raise ValueError("compiled source/mode marker mismatch")
    loader = (path.parent / "loader.bin").read_bytes()
    ota = (path.parent / "ota.bin").read_bytes()
    fmt = importlib.import_module("fm1pkg_make")
    lz4 = importlib.import_module("lz4blk")
    if (inspected.files["ota.bin"][1] != ota or b"ota-BlackBox_960" not in loader or
            unwrap_loader(ota, fmt, lz4) != loader):
        raise ValueError("update loader mismatch")
    required = {path.name, "app.bin", "ota.bin", "loader.bin"}
    checked = set()
    for line in (path.parent / "SHA256SUMS").read_text().splitlines():
        digest, name = line.split("  ", 1)
        if name not in required or name in checked or sha((path.parent / name).read_bytes()) != digest:
            raise ValueError("component checksum mismatch")
        checked.add(name)
    if checked != required:
        raise ValueError("missing component checksums")
    return {
        "offline_valid": True, "mode": manifest["mode"], "source_sha256": manifest["source_sha256"],
        "package_sha256": sha(raw), "hardware_tested": False,
        "automatic_flashing_qualified": False,
        "next_gate": "separately authorized supervised V17 passthrough pilot",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(validate(args.package.resolve()), indent=2))
    except (OSError, ValueError, KeyError, ImportError) as error:
        parser.exit(2, f"REFUSED: {error}\n")


if __name__ == "__main__":
    main()
