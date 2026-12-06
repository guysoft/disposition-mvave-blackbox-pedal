#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Fetch the pinned DPF plugin framework into ignored artifacts/.
set -eu
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
dest="$root/artifacts/dpf"
pin=4238e1c7f0351bbe488d79f0899c540543ac7583

if [ -f "$dest/.pin" ] && [ "$(cat "$dest/.pin")" = "$pin" ]; then
    echo "DPF $pin already present"
    exit 0
fi

rm -rf "$dest"
mkdir -p "$dest"
git -C "$dest" init -q
git -C "$dest" remote add origin https://github.com/DISTRHO/DPF.git
git -C "$dest" fetch -q --depth 1 origin "$pin"
git -C "$dest" checkout -q FETCH_HEAD
git -C "$dest" submodule update -q --init --recursive --depth 1
[ "$(git -C "$dest" rev-parse HEAD)" = "$pin" ] || {
    echo "DPF pin mismatch" >&2
    exit 1
}
printf '%s' "$pin" > "$dest/.pin"
echo "Fetched DPF $pin"
