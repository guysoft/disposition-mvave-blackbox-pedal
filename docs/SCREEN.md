# Grain constellation screen

## Information hierarchy

1. Capture state: LISTENING/FROZEN, explicit text rather than color alone.
2. Source waveform, write marker, source-origin marker and spray region.
3. Actual grain positions/direction and envelope-driven brightness.
4. Selected parameter, units and a plain-language explanation.
5. Footswitch labels and effect state once physical controls are implemented.

The host screen uses a horizontal ribbon so source time remains easy to read.
An orbital/circular layout remains a later styling option, not a second data
model. Do not add an unrelated random particle system.

Current colors: mint grains, violet source/spray, amber recording marker.
Grain stroke length is a bounded duration cue, not a second waveform.
Very short grains can occur entirely between telemetry snapshots; the preview
does not manufacture them. Future high-density rendering can use a documented
aggregate activity field, without reducing actual audio voice count.

## Control help

SIZE: how long each fragment plays.
DENSITY: how often a new grain starts.
SPRAY: scatter grain starts around the source position.
RATE: grain playback speed changes pitch and direction.
SCAN: move the source position through the captured sound.
MIX: balance live input and grains.

Keep scan, grain rate and eventual shared Clock distinct. The first renderer
does not implement the shared wet-engine Clock, delay or reverb.

Selecting a control emphasizes its relevant visual. Current spray selection
brightens its region; other parameter-specific emphasis can be added later.
The host buttons are an explanation selector, not a real-time DSP controller.

## Performance and access

Start at 20 Hz snapshots. Cap draw work, avoid audio-thread buffer scans, and
measure on target before committing to a frame rate. Host canvas work does
not establish LCD/SPI cost. Keep small-screen text short and high contrast.
Reduced-motion preference lowers preview updates to roughly 5 Hz.
Browser buttons are keyboard accessible; dynamic numeric audio time is not
announced continuously to screen readers.

## Preview tests

Test empty capture, filling buffer, frozen playback, reverse, sparse/dense
activity, wrapped spray, long labels and missing render files. Keep recorded
screenshots under artifacts/; avoid committing generated audio or huge fixtures.
The current host tests cover model behavior; browser screenshots are additional
visual evidence, not target display validation.

## Native firmware renderer

`firmware/ui/screen.c` implements the same visual vocabulary directly in C:
real grain read positions, coarse envelope brightness, physical capture-memory
peaks, source/spray, clipping/voice-limit warnings and control help. It uses a
small original bitmap font and RGB565 wire-order pixels, with no web runtime.
`make target-demo` renders the actual target DSP to a WAV and the actual C screen
to `artifacts/target-screen.ppm`. This is host-rendered pixel evidence, not a
physical LCD capture. The waveform is an incremental per-256-sample peak
overview; its currently overwritten bin is approximate.

HOME cycles Advanced → Pedal → Switches → DIPs. The Switches page lists the
front switch positions; the DIPs page shows the Control and Customize banks.
Turn PARA to move the highlight up/down and press it to select. On the
granular build, selecting Wet Mode opens a picker with Baseline, Delay and Slip.
Turn to highlight a mode, then press to apply it. HOME cancels the picker
without applying; otherwise it cycles pages. Read-only rows do not open a picker.
The pedal starts on Performance. Tap PARA to move down each column
(Wet, Shared, Loop), then across Wet Mode, Route, and Loop Mode.
Hold PARA for about 450 ms to move back one control. Turning sets the
focused control; the focused knob is yellow. In a picker, turn and press to apply or
press HOME to cancel. Routing is also editable from Switches. MASTER is
physical only. The DIPs page is an unimplemented placeholder.

Performance shows a battery icon and estimated percentage between the two
header labels. Amber means below 15%; cyan fill means an active USB host,
not confirmed charging. A missing or invalid reading shows `--%`. The
browser shows a labeled simulated reading rather than the host battery.

The cyan Wet LED shows wet enable. The red Loop LED pulses on capture
wraps and stays lit while held, with an extra on-screen halo pulse on Tape
repeats. Held Grains has no repeat boundary. Granular V17 mirrors the two
LEDs' on/off state to candidate FX and CAB button bits regardless of screen
selection. The bit mapping is not hardware-confirmed.
The LCD can combine several short cycles into one pulse; it isn't a beat clock.
The left footswitch toggles only the wet return; the right still controls
capture/freeze. Presets remain Live;
there are no saved slots or save gestures. Unsupported functions are marked
unavailable instead of showing a fake on/off position.

Render either menu offline with the same C renderer:

```sh
make target-demo
./build/render-target artifacts/target-demo.wav artifacts/target-switches.ppm switches
./build/render-target artifacts/target-demo.wav artifacts/target-dips.ppm dips
./build/render-target artifacts/target-delay.wav artifacts/target-delay.ppm delay
./build/render-target artifacts/target-slip.wav artifacts/target-slip.ppm slip
./build/render-target artifacts/target-slip-reverse.wav artifacts/target-slip-reverse.ppm slip-reverse
```

Target frames are scheduled every 120 ms or slower, sent in four-row DMA strips.
This lower initial animation rate favors deterministic audio/USB servicing.
Measure CPU/SPI performance before increasing it or adding decorative effects.

Optional browser smoke test (no third-party browser-driver packages):

```sh
# In separate terminals, with the demo/server already running:
chromium-browser --headless --disable-gpu --no-first-run \
  --remote-debugging-port=9228 --user-data-dir="$PWD/artifacts/browser-profile" \
  http://127.0.0.1:8765
node tools/browser-smoke.mjs
```

Use a disposable browser profile, not a personal browser debug port. This checks
loading, parameter selection, audio seeking, muted playback-clock advancement
and desktop/mobile layout. Screenshots go to artifacts/. It does not establish
audible quality or physical LCD operation. Close that debug browser afterward.
