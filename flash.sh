#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: ./flash.sh [--check] [PACKAGE.fwsc]

Update an already-running Disposition on the surveyed BlackBox V17.
Without PACKAGE, use the offline granular build for the current sources.
--check validates the package and reads the pedal identity without flashing.
PYTHON, BACKUP_DIR and APPLICATION_PORT can override the local defaults.
EOF
}

check=0
if [[ ${1:-} == --help || ${1:-} == -h ]]; then usage; exit 0; fi
if [[ ${1:-} == --check ]]; then check=1; shift; fi
if (( $# > 1 )) || [[ ${1:-} == -* ]]; then usage >&2; exit 2; fi

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
python=${PYTHON:-python3}
if [[ -z ${PYTHON:-} && -x "$root/../mvave/.venv/bin/python" ]]; then
    python="$root/../mvave/.venv/bin/python"
fi
backup=${BACKUP_DIR:-"$root/../mvave/artifacts/backups/full-flash-v17-20261118-attempt1"}
port=${APPLICATION_PORT:-"Disposition:Disposition MIDI 1"}
package=${1:-}
if [[ -z $package ]]; then
    source=$(PYTHONPATH="$root/tools" "$python" -c 'from build_firmware import source_fingerprint; print(source_fingerprint()[:16])')
    package="$root/artifacts/firmware/blackbox-v17/granular/$source/disposition-v17-granular-960.fwsc"
fi
if [[ ! -f $package ]]; then
    printf 'No package at %s\nBuild a granular package first (see docs/FIRMWARE.md), or pass its path.\n' "$package" >&2
    exit 2
fi
report=$("$python" "$root/tools/validate_firmware.py" "$package")
fields=$("$python" -c '
import json, sys
r = json.load(sys.stdin)
if r["mode"] != "granular":
    sys.exit("This wrapper only installs granular updates over Disposition.")
print(r["source_sha256"], r["package_sha256"])
' <<< "$report")
read -r source sha <<< "$fields"
run="$root/artifacts/runs/self-flash-$(date +%Y%m%d-%H%M%S)-$$"
common=(--package "$package" --backup-dir "$backup" --application-port "$port" --install-kind granular)
pilot="$root/tools/pilot.py"
"$python" "$pilot" preflight "${common[@]}" --run-dir "$run-check"
before=$("$python" -c '
import json, sys
with open(sys.argv[1]) as journal:
    for line in journal:
        event = json.loads(line)
        if event["event"] == "read_only_preflight_pass":
            print(event["source_sha256"])
            break
    else:
        sys.exit("No verified installed source in the preflight journal.")
' "$run-check/events.jsonl")
printf 'Installed source: %s\nPackage source:   %s\nPackage SHA-256:  %s\nPreflight log:    %s\n' \
    "$before" "$source" "$sha" "$run-check"
if (( check )); then exit 0; fi
if [[ $source == "$before" ]]; then
    printf 'This build is already installed. Nothing written.\n'
    exit 0
fi
if [[ ! -t 0 ]]; then printf 'Flash requires an interactive terminal.\n' >&2; exit 2; fi
printf '\nStay at the pedal. Turn MASTER down, mute/disconnect amp or headphones,\n'
printf 'keep power and USB stable, disconnect phone Bluetooth, and close editors and MIDI tools.\n'
read -r -p 'Press y then Enter to confirm all of the above and install this exact package: ' answer
if [[ $answer != [yY] ]]; then printf 'Cancelled. Nothing written.\n'; exit 1; fi
printf 'Install log: %s\n' "$run"
exec "$python" "$pilot" install "${common[@]}" --run-dir "$run" \
    --expected-before-source "$before" --confirm-package-sha256 "$sha" \
    --supervised --master-down --stable-power --editors-closed --phone-disconnected
