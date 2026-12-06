#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Explicit project-local tool and stock-firmware download.

Without --fetch, verifies existing files only. A checksum mismatch is a hard
stop, not an excuse to replace a pin or upgrade a tool. No system packages are
installed or upgraded.
"""
import argparse
import hashlib
import json
import shutil
import tarfile
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def verify(path, sha):
    if hashlib.sha256(path.read_bytes()).hexdigest() != sha:
        raise ValueError(f"checksum mismatch: {path}; existing file preserved")


def obtain(item, downloads, fetch):
    path = downloads / item["file"]
    if path.exists():
        verify(path, item["sha256"])
        return path
    if not fetch:
        raise FileNotFoundError(f"{path}: run tools/bootstrap.py --fetch explicitly")
    downloads.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=downloads, prefix="download-", delete=False) as tmp:
        temporary = Path(tmp.name)
        try:
            with urllib.request.urlopen(item["url"], timeout=300) as response:
                shutil.copyfileobj(response, tmp)
            tmp.close()
            verify(temporary, item["sha256"])
            temporary.replace(path)
        except BaseException:
            print(f"failed download retained at {temporary}")
            raise
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fetch", action="store_true", help="download pinned tools and stock files locally")
    args = parser.parse_args()
    lock = json.loads((ROOT / "docs/reference-lock.json").read_text())
    for item in lock["downloads"]:
        path = obtain(item, ROOT / "artifacts/downloads", args.fetch)
        print(f"verified {item['file']}")
        if args.fetch and item.get("extract"):
            dest = ROOT / "artifacts/toolchain"
            dest.mkdir(parents=True, exist_ok=True)
            with tarfile.open(path) as archive:
                top = archive.getmembers()[0].name.split("/")[0]
                if not (dest / top).exists():
                    archive.extractall(dest, filter="data")
    print("No system software installed or upgraded. Use the project-local uv with sync --frozen.")


if __name__ == "__main__":
    main()
