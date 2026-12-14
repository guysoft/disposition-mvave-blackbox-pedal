# M-VAVE ANN BlackBox V17 firmware: build, inspect, then supervise

## Scope

Two experimental **build profiles**, not hardware-qualified builds:

- `granular` (release profile): fixed-point capture/grain/space engine plus the
  board/USB/UI support. This is the only package attached to releases.
- `passthrough` (pilot/diagnostic profile): full-rate left guitar input to both
  digital outputs, controlled by physical MASTER, with no DSP or USB audio.
  The first hardware pilot and any fault isolation must use it. CI still builds
  and determinism-checks it and keeps it in the run's build logs; it is not a
  release asset. Never silently switch profiles as a fallback.

No Disposition package has been flashed. No automatic-session arming or recovery
has been authorized. The sibling synth is left unchanged.

## Inputs

- Source/platform import already included under `vendor/platform`, with per-file
  hashes in `IMPORT.json`. BSP and engine submodules were not edited.
- JieLi Linux toolchain `jieli-linux-toolchains-20260730.1` used for local tests.
  Set `TOOLCHAIN` to the directory containing `pi32v2/` and `common/`.
- Exact official/archived V17 donor, SHA-256:
  `fa8e38dadf871c162e51b89d89a36d0117d93adca413a86516ad3f4dbaba9382`.
  Filename is immaterial; the entire checksum, product and flash map must match.
- Host C compiler, Python 3; pytest/Node for the normal host regression suite.
  No dependency or system-package installation happens automatically.

The donor includes vendor material. Locally assembled packages retain its boot
head/configuration and must not be represented as wholly original GPL binaries.
Do not publish donor-derived packages without a distribution/licence review.
Do not use a private full device dump as the public donor.

## Offline build

```sh
make test PYTHON=/path/to/existing/pytest-python
make sanitize
make firmware TOOLCHAIN=/path/to/toolchain STOCK=/path/to/pinned-V17.fwsc
make firmware TOOLCHAIN=/path/to/toolchain STOCK=/path/to/pinned-V17.fwsc MODE=granular
```

Output: `artifacts/firmware/blackbox-v17/MODE/SOURCE_PREFIX/`.
It includes `app.elf`, `app.bin`, disassembly/symbols, RAM `loader.bin`,
compressed `ota.bin`, `.fwsc`, `manifest.json`, `SHA256SUMS` and loader-test log.
The package identity is `BlackBox_960`, loader identity `ota-BlackBox_960`.
USB uses experimental test VID/PIDs `1209:0001` / `1209:0002` with names
`Disposition` / `Disposition Update`; these are not allocated release IDs.

```sh
python3 tools/validate_firmware.py /exact/output/disposition-v17-passthrough-960.fwsc
```

Validation refuses stale source, wrong profile/identity, modified imports,
component checksum disagreement and unreviewed feature flags. It does **not**
authorize installation.

Every build:

1. Verifies immutable imports and pinned stock checksum/layout.
2. Compiles the freestanding app/loader with no float runtime.
3. Checks entry address/stub, image size, RAM/pool headroom and RAM-code calls.
4. Packages from the pinned donor, preserving its first `0x4000` bytes.
5. Runs the actual imported loader core against simulated NOR: corruption,
   wrong capacity/layout refusal, transfer error, installation, preserved
   head/data and no-erase repeat installation.
6. Checks source did not change during the build and emits hashes/evidence.

Those simulated writes happen only in host memory—not USB, the pedal or a dump.

## Firmware behavior

Codec: ~44,117.6 frames/s, stereo 24-bit right justified. Guitar uses RX left.
DMA halves contain 128 stereo frames (~2.9 ms). The firmware writes separate
left/right codec slots; they differ only for the direct Stretch loop with
MISO and SPREAD enabled. Independent analog output on PHONES and other jacks
is unverified.

The target engine runs at half rate (~22,059 Hz), with a seven-tap input
half-band FIR and linearly interpolated output. Bypass/passthrough avoid this
rate reduction. The 32,768-sample capture is ~1.49 s, volatile RAM only.
Eight grains use fractional reads and a parabolic envelope; the float prototype
uses Hann windows and is not bit-identical to this target backend.

Space is a 180 ms base feedback delay plus four damped combs. Clock scales grain
rate/duration/scan/birth rate and spatial delay lengths at 50/100/200%.
Active grains are retimed too. This is a software approximation, not a changing
codec clock.

In the granular build's Switches page, highlight Wet Mode and press PARA.
Turn to choose Baseline, Delay or Slip, then press again to apply. HOME cancels.
Delay has no reverb.
TIME sets echo spacing (20–360 ms at 100% Clock; the readout includes clock
scaling). MODIFY sets feedback: 0% gives one echo, 100% repeats at unity
subject to saturation when more input is added. Time and Clock edits crossfade
fixed taps. Delay settings are volatile; startup always uses Baseline.
The current capture buffer is not reset by a mode change. While listening with
Delay active, it records the dry/echo mix; when frozen, grains play alongside
Delay.

Slip continuously captures live input and plays overlapping snippets.
TIME sets the source window (20–360 ms at 100% Clock); the display includes
clock scaling. MODIFY steps from reverse +12 semitones down to reverse unison,
then forward unison up to forward +12 semitones. Clock changes snippet length,
not pitch. The initial Slip setting is 80 ms, forward +7 semitones. Short
snippets suit pitch effects; longer reverse snippets give more audible phrases.
The looper records the dry/Slip mix while listening, and Slip keeps sampling
live input even when the separate grain buffer is frozen.
Independent wet bypass, routing and standalone Reverb remain unavailable.

In **Switches → Loop Mode**, choose Tape while listening; choose Grains to
return to the original engine. Loop mode changes
are locked while frozen. Tape CLOCK uses 2k/3k/4k/6k/8k/12k/16k/24k/32k/48k/64k
labels, with actual recording rates of 1–32 kHz. Full windows range from
32.77 s to 1.02 s at the extremes. Pedal **REV** selects CLOCK, **MOD** selects
LENGTH, and **CAB** selects forward/reverse SPEED (½×, 1×, 2×, or 4×).
Turn PARA to edit. The right footswitch holds or releases the capture.

While listening in Shared mode, changing CLOCK starts a fresh capture at the
new rate. The display shows REFILLING and the target full window. If you
freeze early, only the audio recorded since the change is available. The
frozen playback clock reinterprets stored samples without rewriting them or
moving the cursor.
Advanced displays the clock ratio relative to capture, independently of the
Tape SPEED multiplier.

**Shared CLOCK** is the granular build's default. The same eleven positions
control both loop engines and the wet engine. Grains and Tape share the same
recent capture. Grains records dry and plays while listening as well as while frozen.
New grains use the displayed size and density in real time at every rate;
grains already playing change speed with CLOCK. Turning CLOCK while frozen
changes playback without rewriting the captured audio.
The wet engine runs on the same stepped clock: turning it during an echo,
Slip phrase or Baseline tail retimes the sound already in flight. At 32K the
wet times match their nominal values; lower settings stretch them. Delay
TIME still crossfades fixed taps. The dry output path stays at codec rate.

Choose **Switches → Clock Mode → Legacy** to restore the previous behavior:
Grains uses percentage steps and a fixed 1.49 s window; Tape retains its
eleven recording steps, dry capture, and separate wet timing. Legacy Tape
still lets older samples age out after a rate change. Switching clock
modes starts a fresh capture and is locked while frozen. These settings are
volatile. Smooth, Half, Sync and overdub are still unavailable.

High density/size may exhaust eight slots: new births are skipped, counted and
shown as GRAIN LIMIT. There is no dynamic allocation or unbounded voice growth.
Interpolation/pitch aliases, parameter/clock transitions, reverb coloration,
clicks, noise and audible quality require further measurement/refinement.

Physical controls:

| Control | Action |
| --- | --- |
| Left footswitch | Quick tap: Wet return on/off without stopping the loop. Held ~0.5 s: freeze the active Reverb, Delay or Slip; release to thaw, or hold again with LATCH on (granular build). |
| Right footswitch | Quick tap: toggle freeze/listening (asks before releasing a layered loop). Held ~0.5 s: overdub onto a held Tape or Stretch loop — momentary, or one hold on / one hold off with the LATCH DIP. A hold released between the two gestures changes nothing. |
| HOME | Cycle Advanced → Pedal → Switches → DIPs → Advanced |
| FX / AMP / MOD | Advanced: Size / Density / Spray. Pedal: Echo (Time in Delay/Slip) / Mix / Size |
| DLY / REV / CAB | Advanced: Delay / Reverb / Mix; in Delay or Slip the first two become Time / Feedback or Time / Pitch. Pedal: Verb (Modify in Delay/Slip) / Clock / Spray |
| PARA turn | Adjust selected parameter in Advanced or Pedal; move the highlight in menus and the picker |
| PARA push | Cycle parameters in Advanced or Pedal; open the Wet Mode picker or apply its highlighted choice |
| MASTER | Physical output gain, maximum -6 dB |

DLY/REV/CAB share one ADC ladder: simultaneous presses are not supported.
The **DIP Switches** page carries **LATCH** (both hold actions toggle on and off
instead of being momentary; default off). Wet bypass and changing Wet mode
end a freeze. A press longer than a tap but shorter than a hold does nothing.
With LATCH on, overdub stays engaged until the next hold, a quick tap that
releases the loop, or turning LATCH off; switching through Env or Legacy merely
pauses it. Bypass is digital, not analog dry-through/true bypass.

**Release confirmation:** After overdub has been engaged on a held loop,
tapping Capture opens a full-screen warning without interrupting playback or
changing the overdub state. The left footswitch (**YES**) releases the loop
and resumes listening without toggling Wet. The right footswitch (**NO**),
other panel inputs, or a three-second timeout keep the loop. A plain capture
still releases directly.

The LCD renderer uses actual grain state, an incremental peak overview and
context help. Full frames are scheduled no faster than every 120 ms; four-row
DMA strips allow main-loop USB work between transfers. Audio interrupts do not
wait for screen rendering. This is an implementation boundary, not measured
target performance.

## Runtime diagnostics

USB MIDI M-UPGRADE framing; pure host codec in `tools/runtime_protocol.py`:

- `0x60`: eight LE u32s: protocol+mode, fault, blocks, late count, maximum audio
  block microseconds, LCD timeouts, retained boots, flash-ID-supported flag.
- `0x62`: 32 raw source SHA-256 bytes.
- `0x64`: input/output peak magnitudes, valid capture samples, rejected births,
  write index, selected parameter, MASTER gain Q15, freeze/bypass bits.
- `0x68` SCREEN (added 2026-11-22): body `[op]` for op 0 freeze / op 2 release,
  body `[1, index_lo, index_hi]` for op 1. Freeze/release replies carry
  `[frozen, 240, 240, 16]`; a read returns 16 RGB565 pixels, little-endian, or a
  `0x69` reply with a reason byte when the read is refused. Freezing stops
  redrawing so a multi-reply read is one consistent frame; the lease expires
  after 10 s without a request. `tools/screen_dump.py` assembles the 3,600
  chunks into a PPM in about 5 s. Nothing is written, and the image is the
  render buffer — not a readback of the physical LCD.

Requests contain no body apart from the screen op/index above. This codec
allowlists only these read-only commands.
It does not open a port or expose OTA/ROM/write messages. Synth remote-panel
HELLO/Android parameter control is **not** implemented here.

Firmware still supports the existing M-UPGRADE update protocol, and the explicit
stock ROM soft key. Do not send either during a read-only session.

Faults: 1 retained CPU exception; 2 repeated DMA channel event; 3 missed block
cadence; 4 unfinished RX half; 5 render exceeded deadline/new half arrived;
6 intentionally stopped for update; 7 LCD DMA timeout. Stop on unexpected faults.
No automatic resync, retry, fallback firmware, partition change or stock restore.

## First supervised pilot gate

Do not paste an unqualified updater command from another project.
The synth supervisor's FM-1 remote HELLO is not Disposition's health protocol.
`tools/pilot.py` adapts the pinned transport: old synth source/layout/health,
exact loader identity/port, then Disposition source/mode/runtime diagnostics.
It does not use the upstream installer's substring matching or resume path.

Before a separately authorized install:

1. Verify existing private full-backup manifests and recovery limitations.
2. Read-only identity/layout/flash-ID evidence must still match the surveyed V17.
3. Rebuild/test/validate exact passthrough artifact; record its SHA-256.
4. Bind unambiguous application and loader MIDI ports; close competing editors
   and release the phone's connection as appropriate.
5. User present, stable USB/power and low safe physical output level.
6. Use the reviewed pilot tool's identity/diagnostic gate for this app; no
   substring port selection or skipped source/mode validation.
7. After reconnect: verify source+mode, stable boots/counters, no new late events,
   physically confirm LCD, and measure guitar-to-analog-output operation.

Analog capture requires an external interface wired to the physical output.
Source/identity and peak counters cannot substitute for that recording.
Only after passthrough passes can a separately scoped granular pilot proceed.
Automatic iteration remains disarmed until recovery and monitoring are qualified.

### Pilot tooling

No arguments opens no device. `ports` enumerates only. `preflight` validates the
current passthrough package, both private original dumps and layout evidence,
then queries the exact old MIDI port using stateless diagnostics. It does not
claim the phone's panel lease, send an upgrade command or write flash.

```sh
python3 tools/pilot.py ports
python3 tools/pilot.py preflight \
  --package /exact/current/passthrough.fwsc \
  --backup-dir /private/original-backup-directory \
  --run-dir artifacts/runs/UNIQUE-readonly-preflight \
  --application-port 'Felucca:Felucca MIDI 1'
```

`install` requires all explicit safety flags, the exact package SHA-256 and
expected installed synth source. Only set them after actual user confirmation:
user present, physical MASTER down, amp/headphones safely muted, stable power/
USB, phone BLE disconnected, editors and other MIDI/flashing tools closed.
The passthrough pilot has **no BLE**, USB audio or synth; phone control will
not continue through this pilot.

```sh
python3 tools/pilot.py install \
  --package /exact/current/passthrough.fwsc \
  --backup-dir /private/original-backup-directory \
  --run-dir artifacts/runs/UNIQUE-supervised-pilot \
  --application-port 'Felucca:Felucca MIDI 1' \
  --expected-before-source EXACT_INSTALLED_SYNTH_SOURCE_SHA256 \
  --confirm-package-sha256 EXACT_VALIDATED_PACKAGE_SHA256 \
  --supervised --master-down --stable-power --editors-closed --phone-disconnected
```

The expected new names `Disposition Update:Disposition Update MIDI 1` and
`Disposition:Disposition MIDI 1` derive from the descriptors/ALSA convention;
they are not hardware-qualified yet. Unexpected names stop the pilot rather
than being guessed. A reused evidence directory is refused. The journal records
every phase and STOP; no automatic retry, resume, recovery or switch to granular.
Phase completion from the wrong stage is never acknowledged. Transfers have
request and total-time budgets.

After installation the tool verifies source/mode, ten seconds of progressing
DMA with stable boot/fault/deadline/LCD counters, supported flash, and near-zero
MASTER gain. It reports physical LCD/audio as awaiting confirmation/unmeasured.
It does not turn up the volume, play notes, declare analog audio passed or arm a
subsequent installation.

### Self-service Disposition update

On the surveyed V17 already running Disposition, use `./flash.sh --check`
for read-only preflight and `./flash.sh` for a supervised granular update.
Use `./build_and_flash.sh` to build the current granular package first, then
run the same supervised update. It defaults to the pinned toolchain and V17
donor in the sibling `mvave` checkout; set `TOOLCHAIN` and `STOCK` to override.
Use `--build-only` for offline validation or `--check` to also run read-only
pedal preflight. Flashing still requires interactive confirmation.
The default package must already be built for the current sources. Pass
an explicit `.fwsc` path to select another validated granular build; keep
its build directory and manifest intact. The script displays both source
fingerprints, requires entering `y` (or `Y`) at the pedal, and uses the same
backup, identity, and runtime gates as `tools/pilot.py`. It does not
retry or recover a failed install.

### USB audio (granular build)

Select **Disposition** as the DAW's input and output device. The firmware
advertises class-compliant 44.1 kHz, 16-bit stereo in both directions, alongside
USB MIDI. Playback is averaged to mono and added to the guitar input before
the looper and effects. Start with a quiet DAW send to leave room for guitar.
The recording stream is the post-MASTER stereo signal, including Stretch
SPREAD. MASTER at zero records silence.

Turn off input monitoring on the DAW return track if its output would go back
to Disposition. For the first hardware test, send a short phrase at low level,
capture it on the pedal, stop the DAW send, and check that the loop continues
in the recording. Then verify stereo SPREAD and listen for dropouts while
operating the panel. Linux enumeration and a short muted duplex test passed
on the pedal; the non-silent signal path still needs checking. Passthrough
and the update loader remain MIDI-only.

### Browser firmware checker (read-only)

Run `make serve`, then open <http://localhost:8765/installer/> in desktop
Chrome or Edge. Connect a pedal already running Disposition with a USB data
cable. **Check connected pedal** queries runtime status, MASTER level, and the
source hash over Web MIDI, and compares the installed build to the pinned release.
The local `.fwsc` picker shows the container's product marker
and SHA-256; only an exact known digest is recognized. This is not a board,
backup, or flash-compatibility check.

The static `installer/` directory can be hosted independently over HTTPS,
including on GitHub Pages. Publish only those reviewed files and the license,
not the private repository, firmware build outputs, or backup data. The
checker has no update or recovery path and uploads no files.

### Routing in Shared Tape

Select **Switches → Routing**. With Tape held and the wet side on, **Input**
feeds the wet effect from guitar and keeps Tape direct; **Both** feeds guitar
and Tape into the effect; **Loop** feeds only Tape so the live guitar stays
clean. Both and Loop replace the direct Tape return for every wet mode,
including Reverb.
Turning wet off brings back direct Tape without releasing the capture.
While listening in Tape, Stretch, or Env, the capture records the live dry/wet
blend before MASTER, regardless of the selected route. Turn Wet off for a dry
capture. To catch a held loop's reverb trails, route it through Reverb, release
Capture, then engage it again. Tape overdubs still record only clean input.
Routing is unavailable in Grains and Legacy.
