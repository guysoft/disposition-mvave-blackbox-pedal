#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

usage() {
    echo "Usage: $0 [--pre | --local]"
    echo "Install the stable Linux x86-64 VST3, a GitHub prerelease (--pre), or the existing local build (--local)."
}

if (( $# > 1 )); then usage >&2; exit 2; fi
pre=false
local_build=false
case "${1:-}" in
    "") ;;
    --pre|--prerelease) pre=true ;;
    --local) local_build=true ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac
if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
    echo "This installer requires Linux x86-64." >&2
    exit 1
fi
binary=Contents/x86_64-linux/Disposition.so
if $local_build; then
    root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
    source_bundle="$root/build/plugin/bin/Disposition.vst3"
    if [[ ! -f "$source_bundle/$binary" ]]; then
        echo "No local Linux VST3 build at $source_bundle. Run 'make plugin' from the project directory first." >&2
        exit 1
    fi
    tag="(local build)"
else
    for cmd in curl jq sha256sum tar; do
        command -v "$cmd" >/dev/null || { echo "Missing required command: $cmd" >&2; exit 1; }
    done
    repo=guysoft/disposition-mvave-blackbox-pedal
    asset=$(curl -fsSL --proto '=https' --max-time 30 \
        "https://api.github.com/repos/$repo/releases?per_page=100" |
        jq -r --argjson pre "$pre" '
            first(sort_by(.published_at) | reverse | .[]
              | select(.draft == false and .prerelease == $pre)
              | .tag_name as $tag
              | .assets[]
              | select(.name == ("disposition-plugins-linux-x86_64-" + $tag + ".tar.gz"))
              | [$tag, .name, .browser_download_url, (.digest // "")] | @tsv) // empty
        ')
    if [[ -z "$asset" ]]; then
        if $pre; then
            echo "No GitHub prerelease has a Linux x86-64 plugin package." >&2
        else
            echo "No stable GitHub release has a Linux x86-64 plugin package. Try $0 --pre." >&2
        fi
        exit 1
    fi
    IFS=$'\t' read -r tag name url digest <<< "$asset"
    if [[ ! $digest =~ ^sha256:[[:xdigit:]]{64}$ ]]; then
        echo "No valid GitHub SHA-256 digest for $name; nothing installed." >&2
        exit 1
    fi
fi

dir="$HOME/.vst3"
dest="$dir/Disposition.vst3"
mkdir -p "$dir"
stage=$(mktemp -d "$dir/.disposition-install.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
if $local_build; then
    bundle="$stage/Disposition.vst3"
    cp -a -- "$source_bundle" "$bundle"
else
    echo "Downloading Disposition $tag..."
    curl -fsSL --proto '=https' --max-time 120 -o "$stage/plugin.tar.gz" "$url"
    if ! printf '%s  plugin.tar.gz\n' "${digest#sha256:}" | (cd "$stage" && sha256sum -c --status); then
        echo "Download failed SHA-256 verification; nothing installed." >&2
        exit 1
    fi
    member="${name%.tar.gz}/Disposition.vst3"
    tar -xzf "$stage/plugin.tar.gz" -C "$stage" -- "$member"
    bundle="$stage/$member"
fi
test -f "$bundle/$binary"

backup=
if [[ -e "$dest" || -L "$dest" ]]; then
    backup_root="${XDG_DATA_HOME:-$HOME/.local/share}/disposition/backups"
    mkdir -p "$backup_root"
    backup=$(mktemp -d "$backup_root/vst3.XXXXXXXX")
    mv -T -- "$dest" "$backup/Disposition.vst3"
    echo "Previous VST3 backed up to $backup/Disposition.vst3"
fi
if ! mv -T -- "$bundle" "$dest"; then
    if [[ -n "$backup" && ! -e "$dest" && ! -L "$dest" ]]; then
        mv -T -- "$backup/Disposition.vst3" "$dest"
    fi
    exit 1
fi
echo "Installed Disposition $tag to $dest. Restart REAPER or rescan VST plugins."
