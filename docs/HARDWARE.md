# Hardware gates

M-VAVE ANN BlackBox V17 update packages now compile and pass offline package/loader checks.
No Disposition image has been installed or hardware-qualified.
No connected hardware was accessed, and no host device-writing command is
included. Building a package is not authorization to flash it.

## Reuse baseline

**Hardware-tested 2026-11-20:** the passthrough package installed and booted on
the surveyed unit. Runtime diagnostics advanced for 10 s with fault=0, late=0,
LCD timeouts=0 and DMA blocks ~346/s. Physical display and analog audio remain
unconfirmed. Both installs overwrote the stock OTA staging range
(`0xE0000..0xE5000`, inside the stock USR/sound-bank); the original bytes survive only in the private backups and
have not been restored.

The sibling blackbox-fm1 project surveyed this unit as stock BlackBox_017/V17,
measured 1 MiB NOR and an application base of 0x4000, and preserved two identical
full-flash backups privately. Do not copy those backups into this repository.
V20/V23 are not interchangeable profiles.

Its latest notes report hardware-tested BLE control and Android companion
operation on the 312f103 candidate. They also retain earlier failures, including
an initial silent USB capture before follow-up successful captures and
user-confirmed sound. Preserve that history. The notes include uncommitted
documentation updates; the source commit alone does not contain all that evidence.
Automatic iteration/recovery remains disarmed.

The reference synth audio adapter is TX-only. Juice-Box documents full duplex
with ADC RX on PA8, guitar on left, 24-bit right-justified words and a
software-tracked DMA half. That is source/reference evidence, not proof of this
new implementation on our unit. Disposition implements a new board-local RX/TX
adapter from that mapping, with software-tracked halves, RX completion sentinels
and fail-muted handling of phase/deadline faults.

## M-VAVE ANN BlackBox V17 battery estimate

PC9 (SAR ADC channel 8) senses half the pack voltage. The Performance
indicator uses a nominal 3.3 V ADC reference and a voltage-based estimate
from the BlackBox board reference. Accuracy remains unverified on this unit;
compare the PC9-derived voltage against a calibrated meter before relying on
the estimate. A cyan plug in the battery outline means an enumerated, active
USB host is connected. It does not confirm charging and does not detect a
standalone charger. The browser has no pedal power telemetry.

## First target pilot

Before any device write:

1. Review the exact baseline, board wiring, clock/codec configuration and licences.
2. Verify full backup manifests, surveyed identity, JEDEC and installed boot base.
3. Keep boot head, per-unit keys/calibration and factory/user data policies explicit.
4. Enforce RAM/pool/flash headroom, target builds, host tests and package checks.
5. Get a separately authorized supervised pilot with safe physical output levels.

The default package is a full-rate **passthrough pilot**. Physical MASTER is
sampled before codec start; failed pot reads mute output. Maximum gain is 0.5.
The granular package is a separate artifact/mode, not an automatic fallback.
Both advertise `BlackBox_960`, so the compiled source hash AND mode must be
checked—identity alone cannot distinguish them.

Start with guitar passthrough, not the full effects engine. Measure analog
latency, gain, clipping/noise and input/output continuity under UI/USB/BLE work.
USB capture and physical analog-output recordings are different evidence.

Reuse existing updater safety rather than inventing a broad raw-flash tool.
OTA staging itself overwrites a stock-bank range in the synth layout; disabled
settings persistence does not mean no stock-data changes.
No partition changes or factory/calibration writes as part of normal iteration.
Recovery/stock restoration requires separate authorization and qualification.
Stop on a failed health/audio check; no automatic retry or recovery.

Neither firmware offers an automatic ROM/stock recovery. A CPU exception marks
retained state, reboots once and suppresses audio on subsequent boots of the
same build, leaving the application USB service available if startup succeeds.
This is not proof of recovery from arbitrary hangs or power loss. A changed
source fingerprint clears that retained marker; no factory data is rewritten.
