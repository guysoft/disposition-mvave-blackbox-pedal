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
openbox > "$2/openbox.log" 2>&1 &
wm=$!
LIBGL_ALWAYS_SOFTWARE=1 pw-jack "$1" -newinst -cfgfile "$2/reaper.ini" -new "$3" > "$2/reaper.log" 2>&1 &
pid=$!
trap 'kill "$pid" "$wm" 2>/dev/null || true; wait "$pid" "$wm" 2>/dev/null || true' EXIT

for ((i = 0; i < 25; i++)); do
    window=$(xdotool search --onlyvisible --name '^VST3: Disposition' 2>/dev/null | head -n 1 || true)
    if [[ -n "$window" ]] && grep -Fq -- " $4" "/proc/$pid/maps"; then
        xdotool windowraise "$window"
        sleep 0.5 # allow the embedded OpenGL editor to paint
        import -frame -window "$window" "$2/disposition-vst3.png"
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
