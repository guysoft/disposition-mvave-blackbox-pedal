# Disposition development

Read README.md, PROGRESS.md, META.md, RULES.md and docs/HARDWARE.md first.
This is its own repository and a separate firmware, not a synth modification.

Keep the DSP portable and its telemetry independent of rendering. Visuals must
describe actual engine state; explain any aggregation or approximation.
Never block audio for the screen, transport, persistence or allocation.

No device writes without a separately authorized supervised pilot and the
documented backup/identity/layout gates. Never automatically recover, restore
stock, change partitions or replace calibration. Keep private data in ignored
artifacts/. Do not copy BSP/engine submodules in place.

Keep source-inspected, host-tested, simulated and hardware-tested claims distinct.
Do not infer audio correctness from USB identity or a screen capture.
No system/dependency installs or upgrades without permission. Python dependencies
use uv, and new Python behavior needs pytest tests.
