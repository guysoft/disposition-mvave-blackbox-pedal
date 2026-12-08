# Development rules

- Keep original code GPL-3.0-only; retain upstream notices for imported code.
- Never import proprietary pedal firmware, artwork or unlicensed UI assets.
- Pin platform source and review its licences before importing it.
- Keep vendor/platform immutable; import from pinned Git objects only, verify all
  imported hashes on build, and put new hardware/application code outside it.
- Preserve the separate synth repository and its user changes.
- DSP has caller-owned bounded storage; no allocation, locks, display or I/O calls.
- Test portable DSP on host before adapting target audio paths.
- Run `make test` after every feature or behavior change and before deployment.
  This includes the browser reverb artifact regression. Add a focused regression
  for new audio behavior or an artifact fix, and report any checks you cannot run.
- For changes to desktop knob gestures or their parameter mappings, run
  `REAPER_TEST_KNOBS=1 bash tools/screenshot_reaper_vst.sh` against the built
  Linux VST3 (set `REAPER_BIN` if needed). This checks real editor gestures
  against REAPER's parameter values in a separate session; `make test` covers
  shared audio behavior separately.
- Identify float reference DSP separately from target-optimized processing.
- Always label synthetic/offline audio and approximated visualization.
- New Python behavior uses pytest tests; dependencies use uv.
- Keep backup/device data and generated audio/telemetry in ignored artifacts/.
- No hardware operation by default. Follow docs/HARDWARE.md for any pilot.
- Product naming: outward-facing text (release titles and notes, README, installer,
  docs headings) always names the hardware on first mention as **M-VAVE ANN
  BlackBox V17**. "V17" alone is internal shorthand: keep it in filenames, code,
  manifests and later mentions in the same document, never in a release title or
  a first heading a reader sees.
