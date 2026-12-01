#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

if [[ ${1:-} == --help && $# == 1 ]]; then
    printf 'Usage: %s\nBuild, test and deploy the browser pedal to https://disposition.kitch.win/.\n' "$0"
    exit 0
fi
if (( $# )); then
    printf 'Usage: %s [--help]\n' "$0" >&2
    exit 2
fi

cd "$(dirname -- "${BASH_SOURCE[0]}")"
host=golem5
root=/home/pi/docker/disposition
url=https://disposition.kitch.win
files=(pedal.wasm worklet.js app.js style.css source.tar.gz index.html)

python=${PYTHON:-}
if [[ -z $python ]]; then
    for candidate in .venv/bin/python ../mvave/.venv/bin/python python3; do
        if "$candidate" -m pytest --version >/dev/null 2>&1; then
            python=$candidate
            break
        fi
    done
fi
if [[ -z $python ]] || ! "$python" -m pytest --version >/dev/null 2>&1; then
    printf 'pytest is unavailable. Run uv sync --group dev or set PYTHON to an interpreter with pytest.\n' >&2
    exit 1
fi

make test PYTHON="$python"
for file in "${files[@]}"; do
    test -s "build/emulator/$file"
done

stage=$(ssh -o BatchMode=yes "$host" "mktemp -d '$root/browser-release.XXXXXX'")
[[ $stage =~ ^/home/pi/docker/disposition/browser-release\.[[:alnum:]]{6}$ ]]
assets=()
for file in "${files[@]}"; do
    assets+=("build/emulator/$file")
done
scp -q -o BatchMode=yes "${assets[@]}" "$host:$stage/"

ssh -o BatchMode=yes "$host" bash -s -- "$root/site" "$stage" "${files[@]}" <<'REMOTE'
set -euo pipefail
site=$1
stage=$2
shift 2
mkdir "$stage/previous"
for file in "$@"; do
    test -s "$stage/$file"
    cp -p "$site/$file" "$stage/previous/"
    chmod 644 "$stage/$file"
done
printf 'Previous bundle: %s/previous\n' "$stage"
for file in "$@"; do
    mv "$stage/$file" "$site/$file"
done
REMOTE

for file in "${files[@]}"; do
    if ! curl -fsS --max-time 20 "$url/$file" | cmp - "build/emulator/$file"; then
        printf 'Verification failed for %s. Previous bundle: %s:%s/previous\n' "$file" "$host" "$stage" >&2
        exit 1
    fi
done
printf 'Deployed and verified %s/\n' "$url"
