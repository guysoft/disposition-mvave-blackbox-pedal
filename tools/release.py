#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Assemble release files from a clean, tested build. Does not publish."""
import argparse
import hashlib
import importlib.util
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROJECT = "guysoft/disposition-mvave-blackbox-pedal"
MODES = ("granular",)  # Releases ship the product profile only.


def digest(data):
    return hashlib.sha256(data).hexdigest()


def build_module():
    spec = importlib.util.spec_from_file_location("build_firmware", ROOT / "tools/build_firmware.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


def notes(version, builds, source):
    lines = [
        f"# Disposition {version} — M-VAVE ANN BlackBox V17 firmware and plugins",
        "",
        "Independent ambient micro-looper firmware for the M-VAVE ANN BlackBox V17.",
        "Not an upstream-supported target.",
        "",
        "## Packages",
        "",
    ]
    for mode, build in builds.items():
        lines += [
            f"- `{build['package']}` — sha256 `{build['package_sha256']}`",
            f"  ({mode}; source `{build['source_sha256']}`)",
        ]
    lines += [
        "",
        f"Corresponding source: `disposition-{version}-source.tar.gz` (commit `{source['commit']}`).",
        "",
        "## Desktop plugins",
        "",
        f"- `disposition-plugins-linux-x86_64-{version}.tar.gz` — VST3, CLAP, LV2",
        f"- `disposition-plugins-windows-x64-{version}.zip` — VST3, CLAP, LV2",
        f"- `disposition-plugins-macos-universal-{version}.zip` — VST3, CLAP, LV2",
        "",
        "The plugins reuse the pedal engine and run without hardware. They are",
        "unsigned; macOS requires allowing the plugin after the first host scan.",
        "",
        "## Status for these exact packages",
        "",
        "- Host tests, the browser emulator, sanitizers and the offline loader",
        "  simulation passed for this source.",
        "- These exact packages have **not** been flashed. `hardware_tested` is false",
        "  and automatic flashing is not qualified.",
        "- A physical pilot must start with the passthrough profile; never switch",
        "  profiles silently as a fallback.",
        "- OTA staging overwrites stock sound-bank bytes at `[0xE0000,0xE5000)`.",
        "  Back up the whole device first; a stock `.fwsc` is not a full backup.",
        "- The packages are donor-derived and published as an experimental",
        "  pre-release. A distribution/licence review is required before public",
        "  distribution.",
        "",
    ]
    lines += download_section(version)
    return "\n".join(lines)


def download_section(version):
    def asset(name):
        return f"https://github.com/{PROJECT}/releases/download/{version}/{name}"

    return [
        "## 📥 What to download",
        "",
        "### 1. 🎛️ Pedal firmware",
        f"[**Download the firmware**]({asset('disposition-v17-granular-960.fwsc')})  ",
        "For the M-VAVE ANN BlackBox V17. Experimental — back up your pedal first.",
        "",
        "### 2. 🌐 Try it online",
        "[**Open disposition.kitch.win**](https://disposition.kitch.win/)  ",
        "Runs in the browser. No install, no pedal.",
        "",
        "### 3. 🔌 Plugins — VST3, CLAP, LV2",
        "Unzip, copy into your plugin folder, open in your DAW. No pedal needed.",
        "",
        f"- 🐧 **Linux** (x86_64) — [Download .tar.gz]({asset(f'disposition-plugins-linux-x86_64-{version}.tar.gz')})",
        f"- 🍎 **macOS** (Intel + Apple silicon) — [Download .zip]({asset(f'disposition-plugins-macos-universal-{version}.zip')})",
        f"- 🪟 **Windows** (x64) — [Download .zip]({asset(f'disposition-plugins-windows-x64-{version}.zip')})",
        "",
        f"Checksums, source and manifests: [**all release files**](https://github.com/{PROJECT}/releases/tag/{version}).",
        "",
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True, help="release tag, for example v0.4.0")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/release")
    args = parser.parse_args()
    output = args.output if args.output.is_absolute() else ROOT / args.output
    if output.exists() and any(output.iterdir()):
        parser.exit(2, f"REFUSED: {output} is not empty; use a fresh release directory\n")
    output.mkdir(parents=True, exist_ok=True)

    module = build_module()
    source_sha = module.source_fingerprint()
    builds = {}
    for mode in MODES:
        built = ROOT / "artifacts/firmware" / module.PROFILE / mode / source_sha[:16]
        package = built / f"disposition-v17-{mode}-960.fwsc"
        manifest_path = built / "manifest.json"
        if not package.is_file() or not manifest_path.is_file():
            parser.exit(2, f"REFUSED: no tested {mode} build in {built}; run make firmware first\n")
        manifest = json.loads(manifest_path.read_text())
        if manifest["source_sha256"] != source_sha:
            parser.exit(2, f"REFUSED: {built} was built from another source revision\n")
        prefix = f"disposition-v17-{mode}-960"
        shutil.copyfile(package, output / package.name)
        for name, target in (("manifest.json", f"{prefix}.manifest.json"),
                             ("SHA256SUMS", f"{prefix}.SHA256SUMS"),
                             ("loader-test.log", f"{prefix}.loader-test.log")):
            shutil.copyfile(built / name, output / target)
        builds[mode] = {
            "package": package.name,
            "package_sha256": digest(package.read_bytes()),
            "source_sha256": manifest["source_sha256"],
        }

    tarball = f"disposition-{args.version}-source.tar.gz"
    (output / tarball).write_bytes(git("archive", "--format=tar.gz",
                                       f"--prefix=disposition-{args.version}/", "HEAD"))
    source = {
        "commit": git("rev-parse", "HEAD").decode().strip(),
        "version": args.version,
        "tarball": tarball,
        "tarball_sha256": digest((output / tarball).read_bytes()),
    }
    (output / "RELEASE-SOURCE.json").write_text(json.dumps(
        {"version": args.version, "source": source, "builds": builds}, indent=2) + "\n")
    (output / "RELEASE-NOTES.md").write_text(notes(args.version, builds, source))
    files = [path for path in sorted(output.iterdir()) if path.name != "SHA256SUMS"]
    (output / "SHA256SUMS").write_text("".join(
        f"{digest(path.read_bytes())}  {path.name}\n" for path in files))
    for mode, build in builds.items():
        print(f"{mode}: {build['package']} sha256 {build['package_sha256']}")
    print(f"Release files: {output}")


if __name__ == "__main__":
    main()
