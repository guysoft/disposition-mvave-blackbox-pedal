#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
bundle=$(realpath -e -- "${1:-$root/build/plugin/bin/Disposition.vst3}")
binary="$bundle/Contents/x86_64-linux/Disposition.so"
test -f "$binary" || { echo "Not a Linux x86-64 Disposition bundle: $bundle" >&2; exit 1; }
reaper=$(command -v "${REAPER_BIN:-reaper}") || { echo "Set REAPER_BIN to native REAPER." >&2; exit 1; }
for cmd in xvfb-run openbox xdotool import pw-jack; do
    command -v "$cmd" >/dev/null || { echo "Missing $cmd" >&2; exit 1; }
done

mkdir -p "$root/artifacts/plugin"
run=$(mktemp -d "$root/artifacts/plugin/reaper-XXXXXXXX")
if [[ -n ${REAPER_LICENSE:-} ]]; then
    ln -s "$(realpath -e -- "$REAPER_LICENSE")" "$run/reaper-license.rk"
    trap 'unlink "$run/reaper-license.rk"' EXIT
fi
mkdir "$run/vst3" "$run/home"
cp -aL "$bundle" "$run/vst3/Disposition.vst3"
staged="$run/vst3/Disposition.vst3/Contents/x86_64-linux/Disposition.so"
cmp "$binary" "$staged"
printf '[REAPER]\nvstpath=%s/vst3\nlinux_audio_mode=0\nverchk=0\n' "$run" > "$run/reaper.ini"
printf 'Capture directory: %s\n' "$run" >&2

xvfb-run -a -s '-screen 0 1280x800x24' bash -s -- \
    "$reaper" "$run" "$root/tools/show_reaper_vst.lua" "$staged" <<'CAPTURE'
set -euo pipefail
export HOME="$2/home" XDG_CONFIG_HOME="$2/home/.config"
if [[ ${REAPER_TEST_KNOBS:-0} == 1 ]]; then
    export DISPOSITION_KNOB_PROBE="$2/knob-values.txt"
fi
openbox > "$2/openbox.log" 2>&1 &
wm=$!
LIBGL_ALWAYS_SOFTWARE=1 pw-jack "$1" -newinst -cfgfile "$2/reaper.ini" -new "$3" > "$2/reaper.log" 2>&1 &
pid=$!
trap 'kill "$pid" "$wm" 2>/dev/null || true; wait "$pid" "$wm" 2>/dev/null || true' EXIT

test_knobs() {
    local window=$1 knob x y expected
    # The floater's child editor starts below REAPER's FX toolbar.
    # CLOCK: drag left, LENGTH: drag down, MODIFY: scroll down.
    xdotool mousemove --window "$window" 360 279 mousedown 1 \
        mousemove_relative --sync -- -9 0 sleep 0.2 mouseup 1 sleep 0.2
    xdotool mousemove --window "$window" 570 155 mousedown 1 \
        mousemove_relative --sync -- 0 9 sleep 0.2 mouseup 1 sleep 0.2
    xdotool mousemove --window "$window" 570 279 click 5 sleep 0.2
    # The remaining knobs: Reverb's two controls and MIX.
    for knob in '150 155' '360 155' '150 279'; do
        read -r x y <<< "$knob"
        xdotool mousemove --window "$window" "$x" "$y" click 5 sleep 0.2
    done
    # CAPTURE: quick tap; aborted hold; then momentary overdub on a held loop.
    xdotool mousemove --window "$window" 530 584 \
        mousedown 1 sleep 0.08 mouseup 1 sleep 0.3 \
        mousedown 1 sleep 0.3 mouseup 1 sleep 0.3 \
        mousedown 1 sleep 0.85 mouseup 1 sleep 0.3
    expected=$'Tape Clock 0.700000\nTape Length 0.949495\nTape Speed 0.571429\nEcho 0.283854\nMix 0.579119\nVerb 0.324544\nFreeze 1.000000\nOverdub 1.000000\nOverdub 0.000000'
    if ! diff -u <(printf '%s\n' "$expected") "$DISPOSITION_KNOB_PROBE"; then
        echo "Disposition knob events did not reach the expected REAPER parameters" >&2
        exit 1
    fi
    echo "REAPER received all six editor knob changes and the expected Capture/Overdub transitions" >&2
}

for ((i = 0; i < 25; i++)); do
    window=$(xdotool search --onlyvisible --name '^VST3: Disposition' 2>/dev/null | head -n 1 || true)
    if [[ -n "$window" ]] && grep -Fq -- " $4" "/proc/$pid/maps"; then
        xdotool windowraise "$window"
        sleep 0.5 # allow the embedded OpenGL editor to paint
        import -frame -window "$window" "$2/disposition-vst3.png"
        if [[ ${REAPER_TEST_KNOBS:-0} == 1 ]]; then
            test_knobs "$window"
        fi
        printf '%s\n' "$2/disposition-vst3.png"
        exit 0
    fi
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
done
import -window root "$2/desktop.png"
echo "Editor not found or the mapped VST3 did not match $4" >&2
exit 1
CAPTURE
