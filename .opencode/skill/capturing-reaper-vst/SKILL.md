---
name: capturing-reaper-vst
description: Use when a Linux VST3 editor change needs an in-DAW screenshot, especially for missing labels, layout regressions, or verifying a local build rather than the installed release.
---

# Capture the Disposition VST3 in REAPER

Use native Linux REAPER with a fresh project, a private plugin search path, and
an Xvfb display. Do not reinstall the build into `~/.vst3`, rescan the user's
running DAW, or capture their desktop.

From the repo root, run `make plugin` if the Linux x86-64 bundle is not
already built. Then capture it:

```sh
REAPER_BIN="$HOME/.local/opt/REAPER/reaper" \
REAPER_LICENSE="$HOME/.config/REAPER/reaper-license.rk" \
  bash tools/screenshot_reaper_vst.sh build/plugin/bin/Disposition.vst3
```

`REAPER_BIN` can be any native REAPER executable; omit it if `reaper` is on
`PATH`. Set `REAPER_LICENSE` to an existing license file if the evaluation
dialog blocks the editor. The helper only links it for the test run; it does
not copy it into the artifacts. The helper needs `xvfb-run` (Xvfb and xauth), Openbox, `xdotool`, ImageMagick
(`import`), and PipeWire JACK (`pw-jack`). If a dependency is missing, report
it before installing anything.

- Read the PNG path printed by the helper and inspect the image. Look for the
  host's `VST3: Disposition` window title, readable knob captions and values,
  and readable mode and footswitch labels. A PNG file alone does not pass.
- The helper checks `/proc` to verify that REAPER loaded the requested bundle.
  Do not substitute a release binary or a browser, firmware, or design mock.
- The screenshot verifies editor rendering only. Playback and interaction
  require separate checks. The virtual desktop is isolated; `pw-jack` still
  uses the session audio server. The capture does not start playback.
- If the editor does not appear, inspect `reaper.log` and `desktop.png` in the
  printed `artifacts/plugin/reaper-*` directory. First-run dialogs and an
  unscannable binary are different failures.
