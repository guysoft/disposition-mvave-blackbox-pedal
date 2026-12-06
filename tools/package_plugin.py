#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Package built plugin binaries for one platform. Does not publish."""
import argparse
import hashlib
import json
import shutil
import tarfile
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

README = """Disposition {version} — {platform} plugins

Formats: VST3, CLAP, LV2. Mono in, stereo out. 48 kHz and 44.1 kHz hosts
resample the internal engine.

Linux install paths
  VST3  ~/.vst3/
  CLAP  ~/.clap/
  LV2   ~/.lv2/

Windows install paths
  VST3  C:\\Program Files\\Common Files\\VST3\\
  CLAP  %LOCALAPPDATA%\\Programs\\Common\\CLAP\\

macOS install paths
  VST3  ~/Library/Audio/Plug-Ins/VST3/
  CLAP  ~/Library/Audio/Plug-Ins/CLAP/
  LV2   ~/Library/Audio/Plug-Ins/LV2/

The plugin is unsigned. On macOS, allow it in System Settings > Privacy &
Security after the first host scan. Nothing here touches pedal firmware.
"""


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def collect(build_dir, dest):
    bin_dir = build_dir / "bin"
    if bin_dir.is_dir():
        build_dir = bin_dir
    found = 0
    for path in sorted(build_dir.iterdir()):
        if path.suffix not in (".vst3", ".clap", ".lv2"):
            continue
        if path.is_dir():
            shutil.copytree(path, dest / path.name)
        else:
            shutil.copy2(path, dest / path.name)
        found += 1
    if not found:
        raise SystemExit(f"no plugin bundles found under {build_dir}")
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", required=True, choices=["linux", "windows", "macos"])
    parser.add_argument("--version", required=True)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/plugin")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/plugin")
    args = parser.parse_args()
    build_dir = args.build_dir if args.build_dir.is_absolute() else ROOT / args.build_dir
    output = args.output if args.output.is_absolute() else ROOT / args.output
    output.mkdir(parents=True, exist_ok=True)
    arch = {"linux": "x86_64", "windows": "x64", "macos": "universal"}[args.platform]
    name = f"disposition-plugins-{args.platform}-{arch}-{args.version}"
    with tempfile.TemporaryDirectory() as tmp:
        staging = Path(tmp) / name
        staging.mkdir()
        count = collect(build_dir, staging)
        shutil.copy2(ROOT / "LICENSE", staging / "LICENSE")
        (staging / "README.txt").write_text(README.format(version=args.version, platform=args.platform))
        if args.platform == "linux":
            archive = output / f"{name}.tar.gz"
            with tarfile.open(archive, "w:gz") as tar:
                tar.add(staging, arcname=name)
        else:
            archive = output / f"{name}.zip"
            with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zf:
                for path in sorted(staging.rglob("*")):
                    zf.write(path, path.relative_to(staging.parent).as_posix())
    summary = {"platform": args.platform, "archive": archive.name,
               "sha256": digest(archive), "bundles": count, "version": args.version}
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
