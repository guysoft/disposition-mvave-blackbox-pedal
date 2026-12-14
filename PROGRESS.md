# Progress

## Wet Freeze

- Reference manual pp. 10–11, 22–26 and 45: tap bypasses; hold freezes
  momentarily or latches. Delay becomes a looping echo, Slip a repeating
  slice playable with MODIFY, and Reverb a pattern or pad whose smear cannot
  be undone. Freeze behavior targets the newer hardware revision.
- Shared controls drive the firmware and browser; the desktop editor uses
  the same gesture. Delay closes its input and holds unity feedback; Slip
  pins the source window; Reverb recirculates a TIME-scaled span of its
  Wet return and writes diffusion back into it. No new PCM buffer.
- First-pass choices pending direct reference comparison: Wet bypass and
  mode changes clear Freeze; held Slip and Reverb windows do not resize
  under TIME; Delay keeps its existing TIME transitions. Wet remains mono.
- Host tests cover periodicity, rejection of new input, Slip reverse
  repitching and permanent Reverb smear. The browser verifies that a real
  Wet hold sustains without stopping the micro-looper, then thaws on
  release. Matched-level synthetic WAVs are in `artifacts/wet-freeze/`.
  No reference A/B or device flash.

## Desktop plugins (VST3 / CLAP / LV2)

- The Linux VST3 editor now loads and selects DPF's bundled NanoVG font;
  knob captions follow the current effect mapping. Verified with the
  [isolated REAPER screenshot skill](.opencode/skill/capturing-reaper-vst/SKILL.md).
- Desktop plugin v0.6.0 uses the
  [pedal Performance palette](docs/images/desktop-pedal-palette-mock.svg)
  at 720×640, fixes accumulated mouse-drag steps, and makes the Clock
  pointer follow the stepped clock when active. No firmware changes.
- State indication moved off the momentary footswitches onto a header LED
  cluster: LOOP (held loop), DUB (overdub) and WET (wet return), with the
  selected knob ringed in focus yellow and pressed buttons drawn inset
  instead of lit. Verified by sampling the isolated REAPER capture: the
  WET LED lit cyan and LOOP/DUB dark while listening.
- The pedal engine now builds as DPF plugins for Linux, Windows and macOS from
  the same realtime.c/controls.c sources. A NanoVG panel drives the shared
  control state (knobs, mode selectors, DIPs, capture/overdub footswitches and
  the layered-loop alert); the DSP maps the host parameters onto dr_params and
  resamples the fixed engine like the browser worklet.
- CI builds Linux (VST3/CLAP/LV2), Windows x64 (MinGW/MSYS2) and macOS universal
  and attaches the archives to tagged releases. The Linux VST3 passed pluginval
  1.0.4 at strictness 5 (44.1/48 kHz, editor, state and automation tests) on
  this host. Windows and macOS builds are CI-tested only; no DAW auditioned
  them yet. Nothing was flashed.

## Releases ship the product profile only

- The GitHub release pipeline still builds and determinism-checks both V17
  profiles, but only the granular package, its manifest/checksums/loader
  log, the corresponding source and notes are attached. The passthrough
  pilot/diagnostic image stays in the workflow run's build logs (and is
  available through `make firmware MODE=passthrough`) so the first-flash
  and fault-isolation gate is preserved without a second download.
- Host suite and sanitizers pass; the release assembly and deterministic
  rebuilds are verified locally and in CI.

## Full-screen confirmation for layered loops

- User-approved deviation from the reference manual's immediate return to
  recording and replacement (p. 31, “Replace”). After overdub has engaged,
  a release tap opens a full-screen warning with large YES on the left and
  NO on the right. The loop keeps playing. Only the left footswitch confirms;
  the right footswitch or a three-second timeout keeps the loop.
- Shared controls and renderer cover both emulator and firmware. New browser
  saves retain release protection. Host and browser regressions, sanitizers,
  and the offline granular V17 build/loader checks passed. Nothing deployed
  or flashed. Wet freeze is unchanged.

## Overdub hold gestures and LATCH stickiness

- Diagnosis of the latch-overdub report: playback and overdub do
  coexist in the DSP (`dr_tape_play` reads and `dr_tape_dub` writes the
  same ring in one call; host renders confirmed layering on a held
  loop), but the gesture layer punished every missed overdub hold.
  Releasing Capture between the tap and the 450 ms overdub threshold
  toggled freeze and released the held loop, so a slightly short
  overdub attempt stopped playback instead; a footswitch flicker had
  the same effect, and the latch cleared silently on any ineligible
  tick, including a transient pass through Env.
- Capture now toggles only on quick taps (new `DC_TAP_MAX = 200` in
  controls.h). A hold released between the tap window and the overdub
  threshold is ignored: the loop keeps playing and overdub keeps its
  state. With LATCH on, overdub stays latched until the next hold, a
  tap that releases the loop, or turning LATCH off; moving through Env
  or Legacy pauses it instead of dropping the latch (the reference
  manual p. 45: it "will remain engaged until the footswitch is held
  again"). README, FIRMWARE, INTERNALS and the browser help paragraph
  describe the gesture.
- Host tests pin the dead zone, overdub-while-held, latch survival
  through Env and back, and the hold from listening changing nothing.
  The browser test drives the aborted hold and the Env transit through
  the real Switches picker. Sanitizers and the preview/installer node
  suites pass. The pytest suite could not run in this environment
  (no uv/pytest available; no Python test covers the controls).
- Host-tested and browser-simulated only. Not deployed and not
  flashed. The live browser bundle also still predates Stretch overdub
  and LATCH entirely; redeploying remains a separate step.

## V17 duplex USB audio

- Restored USB recording on granular firmware, now taking the actual
  stereo output. Added USB playback to the looper/effects input; guitar
  remains active and the stereo playback signal is averaged to mono.
- Host tests verify input mixing, clipping, and capture/playback with the
  USB send removed. Host/browser suite and sanitizers pass. Granular and
  passthrough packages pass offline loader checks. Linked descriptors
  contain MIDI and both 44.1 kHz stereo PCM16 audio endpoints only in the
  granular application.
- Supervised V17 install of build `0a305faf3d42558c` passed. Boot observation
  reported no faults, late audio blocks or LCD timeouts. Linux enumerated
  both streams and passed a short simultaneous 44.1 kHz stereo PCM16 test
  with MASTER down. A subsequent quiet 997 Hz left-only USB send came back
  on both recording channels as expected for the mono input path, with no
  ALSA stream warnings. Held-loop playback, SPREAD separation, and sustained
  streaming under load still need testing.
- The pedal reports `Disposition` as its USB product name, and ALSA uses it.
  PipeWire on the test host prefers the USB database name for test ID
  `1209:0001` (`pid.codes Test PID`). A registered project PID is the next
  step for distribution; displayed names are ultimately host-controlled.

## Mono-in/stereo-out Stretch

- The reference manual (p. 44) defines MISO as “Mono In, Stereo Out.”
  SPREAD in Stretch (p. 38) “Introduces slow, smooth panning from side to side.”
  The manual ties its speed to MODIFY and CLOCK; the exact sweep and rate
  curve here are an approximation.
- Enable both DIP switches (off by default) to pan a held direct Stretch
  loop. The browser and the V17 codec receive separate L/R samples.
  Wet remains mono: with Wet on and routing set to BOTH or LOOP, the
  centered Wet return replaces the direct loop. Use Wet off or INPUT routing
  for audible panning. Stereo input and other modes' SPREAD are out of scope.
- Host and worklet tests verify both directions, CLOCK/MODIFY rate changes,
  centered output with either DIP off, and unchanged mono capture/overdub.
  Sanitizers and offline V17 granular build/loader checks pass. Level-matched
  synthetic stereo auditions are in `artifacts/stretch-stereo/`.
- Nothing deployed or flashed. Physical PHONES/other jack separation and
  real-time performance on the pedal are unverified.

## Stretch overdub and LATCH

- Shared Tape and Stretch accept clean-input overdubs on a held loop,
  following the reference manual pp. 30–31. Stretch writes along one
  primary grain, rather than duplicating input across all overlapping reads.
- DIP Switches → LATCH (p. 45) starts and stops overdub on successive holds
  of Capture. Default is off. This release did not yet apply LATCH to Wet.
  MISO/SPREAD and physical stereo testing are separate.
- Host/browser tests exercise layering after a clock change, identical
  capture PCM with Wet on and off, and the browser hold gesture across a
  clock change. Sanitizers and the offline V17 granular build pass.
  Not deployed or flashed.

## Stretch scan and overlap audition

- Replaced the old 16× crawl immediately off noon with usable 4×, 2×,
  and 1.5× stretch bands before unity. These ratios are based on the
  reference MIDI manual, not a claim about the original pedal's knob curve.
  No controls added. Noon hold and full-forward normal playback remain.
- At the same scan speed and LENGTH, interleaving a second grain pair
  reduced short-timescale level fluctuation by 3–35% across 12 offline
  cases (two sources, three lengths, two speeds). A four-note fixture
  remained recognizable in order at 2× and 4×. Level-matched WAVs are in
  `artifacts/stretch-redo/`; no physical-reference audio comparison yet.
- The browser release removes Slice/Soft and Capture WET/DRY and adds
  a short Stretch guide. Deployment passed the host suite and verified
  the live bundle byte-for-byte. No pedal was flashed.

## One Stretch mode

- The reference manual (pp. 34–35) specifies slice size on LENGTH and
  progression on MODIFY: freeze the current slice at noon and play without
  stretching at maximum. We kept the overlapping granular engine as the
  single Stretch mode and removed the extra Slice/Soft selectors on both
  panels. Negative MODIFY moves grain starts backward while the grains
  themselves read forward. This is a behavioral approximation; the
  reference's internal grain windows and exact knob curve are unverified.
- Host tests cover the fixed slice at noon, backward anchor movement,
  forward reads, preservation of the captured PCM, and sample-identical
  forward Tape playback at maximum, including live LENGTH changes.

## Capture row removed — manual conformance

- The CAPTURE WET/DRY Switches row added earlier does not exist on the
  reference pedal: the looper always records wet effects while listening,
  and the reference's only dry-capture method is engaging the wet bypass.
  A new META rule now requires manual-verified approval for controls the
  reference does not have, so the row, the dry-capture parameter and their
  tests are reverted in full.
- Dry capture keeps working the reference way: tap Wet off before
  capturing, tap it back on for the held wash. The trail-catcher workflow
  and the printed-tail tests are unchanged. The prior Capture entry below
  stays as a record of what briefly shipped.

## Capture WET / DRY choice

- Diagnosis: the airy background wash reported on held plucked loops was the
  loop's own recording, not the reverb DSP. Listening prints the wet tail
  into every new capture, and with MIX cranked the printed dry gain falls to
  zero, so the loop degrades into pure reverb wash and re-feeds it on every
  pass. Component isolation on the reverb (shift, tap warp, tank modulation
  off) changed the between-notes bed by under 0.5 dB; the bed persisted.
- New **Switches → Capture** row: WET keeps the trail-printing behavior;
  DRY records the clean input at the recording tick while the monitored
  output keeps the effects. Default remains WET. The row press-toggles like
  Stretch Sound; passthrough stays read-only.
- `test_capture_choice` pins DRY recording exactly matching a Wet-off
  capture and the default still printing the tail; the controls test pins
  the row toggle. Full host/browser tests pass.

## Reverb TIME decay calibration

- TIME still changes size and decay together, but each tank delay now has
  length-compensated feedback. The low and middle settings recirculate less
  energy; maximum TIME still has a long tail. MODIFY and routing are unchanged.
- In matched-active-RMS synthetic A/B renders of sparse, sustained and dense
  sources, direct and routed from a dry held Tape loop, the second second
  after excitation ended was about 19–40 dB quieter at 75% TIME and 3–4 dB
  quieter at maximum. At 30%, the sustained and dense tails fell to the
  render floor in that window. WAV pairs are in `artifacts/reverb-decay-ab/`.
- The broadband decay regression fails against the previous DSP and passes
  with this change. Host/browser tests and the offline V17 granular build
  pass. Installed on the surveyed V17 in one supervised update. Both transfer
  phases completed and readback matched source `4c3ab4a0f5ad171a…`. The
  startup check passed with no faults, late blocks, or LCD timeouts; max
  audio block was 892 µs with MASTER down. Analog listening and worst-case
  DSP timing are still unverified. Evidence:
  `artifacts/runs/reverb-decay-install-20261202-175631-1648616/`.
- Browser deploy — 2026-12-03: the decay calibration and the new Capture
  WET/DRY choice are live on <https://disposition.kitch.win/>. deploy.sh ran
  the full host suite, published to golem5 and verified every live file
  byte-identical to the build; the previous bundle is backed up on golem5
  under `browser-release.QxXEJJ/previous`. No device operation was performed
  by the deploy.

## Browser audition sources

- The web app adds three synthetic inputs: the arpeggiated voicing from the
  reverb A/B demo, a swelling pad, and a percussion hit. Each leaves a quiet
  gap to hear the effect decay. The explicit Silence source feeds zero
  without muting held loops or effect tails. These are browser audition
  inputs only; physical pedal inputs and DSP controls are unchanged.
- Full host and browser-engine tests passed. The web bundle, including the
  redesigned reverb, was deployed and verified against the local build.

## Reverb frequency-shift haze — stage 3

- The top quarter of MODIFY fades a small upward frequency shift into one
  tank feedback branch: +3 Hz at the 16 kHz engine rate, following CLOCK.
  This is a fixed Hz offset, not an octave voice. TIME retains its
  spacing/decay mapping.
- The host shifter test verifies 400 Hz becomes 403 Hz, with the 397 Hz
  image and 400 Hz carrier each at least 29 dB below the wanted tone.
  Integration tests cover the high-MODIFY gate and mode reset. Full
  host/browser tests and the offline V17 build pass; no hardware timing
  or listening comparison has been performed.

## Reverb tap cloud — stages 1+2

- TIME still changes repeat spacing and decay together. MODIFY starts with
  discrete repeats, then progressively adds tap motion, short reflections and
  a brighter diffuse tail fed from the same repeat cluster. The longest
  repeats remain audible at full MODIFY.
- Host tests cover the dry-free route, earlier bloom, density, decay and the
  browser pluck. This is an original mono implementation, not a reference
  pedal algorithm match.

## Browser deploy — 2026-12-01

- The three fixes above are live on <https://disposition.kitch.win/>: deploy.sh
  rebuilt the Wasm pedal from this source, ran the full host suite, published
  to golem5 and verified every live file byte-identical to the build. The
  previous bundle is backed up on golem5 under
  `browser-release.n1MFWV/previous`. The installer page and pedal firmware
  were not touched; no device operation was performed. Awaiting user testing
  in the browser; analog and hardware behavior remain unverified.
- Offline firmware packages also build and validate from this source
  `47c1f38e0492c2b0…` with the pinned JieLi toolchain and the checksum-matched
  stock donor: granular app 39,232 bytes (slot 646,720), general SRAM 10,464
  used / 63,264 free, buffer pool 312,584 used / 56,056 free, both V17
  packages and the loader NOR simulation pass. Package
  `ace4eff4d805ac12…a1b95127e` staged under
  `artifacts/firmware/blackbox-v17/granular/47c1f38e0492c2b0/`. Not flashed;
  automatic flashing remains disqualified without a supervised pilot.

## Slice seams in Stretch and Env — fixed

- Every slice period faded both slice edges to silence, even when the next
  window continued exactly where the last one ended or repeated the same
  slice. On a 250 ms slice that punched the output to zero about four times a
  second: the Stretch "no effect" and frozen-slice positions and every Env
  chop all stuttered; only Soft stretch was clean.
- The window's next move is now planned one sample early, so the final
  interpolation of a period aims where playback really continues: straight
  through the capture when the window advances (seamless at MODIFY maximum
  and on Env advances), back at the slice start when it repeats (seamless
  frozen slices). Real jumps — the stretched positions between — crossfade
  the continuation that would have played into the new position over up to
  48 samples instead of fading to silence.
- Measured on a held constant loop with 250 ms slices: zero deep amplitude
  dips across MODIFY +16, 0, +1, -16 and Env, where the previous build showed
  nine. The engine latches the jump flag per boundary; new `test_slice_seams`
  pins the level band and the flag, and the previous fade fails it. Full host
  suite and ASan/UBSan pass. Offline measurement only; not flashed, no
  hardware operation.

## Routed loops are fully wet in Reverb — fixed

- Reverb kept an unprocessed copy of a loop routed through it (at 77% with the
  default MIX, unity at noon), unlike Delay and Slip which replace the loop
  with their wet return. The dry copy masked the TIME and MODIFY knobs: on a
  held routed loop they only reshuffled a quiet layer at 0.3-0.45 of the loop
  level.
- Routed loops are now replaced by the wet return like the other wet modes;
  un-routed loops, and Wet off, play the dry copy back at the wet gain. With
  the level fix, full TIME/MODIFY sweeps now change a routed held loop by
  1.8-2.4 of its total RMS (was 0.6-0.8), and the wash carries 0.40-0.75 of
  the loop level across the knob grid.
- `test_reverb_unity_mix` now pins the replaced loop, the dry return on Wet
  off and the loop resurfacing through the taps; the old assertions pinned
  the masked dry copy and were replaced. Full host suite passes. Offline
  measurement only; not flashed, no hardware operation.

## Reverb return level — fixed

- The reverb return was normalized for coherent peaks (/10 taps, /5 tank sum)
  instead of perceived loudness, leaving the wash at roughly a third of its
  feed. Engaging Reverb dropped a held signal by about 1.5 dB at the default
  MIX and up to 9 dB with MIX at maximum, where only the quiet wash remains.
- The four weighted taps now normalize to /8 and the eight tank pickups to /3,
  measured on decaying-note phrases: the wash keeps 0.59-0.98 of the input
  RMS across the TIME range (was 0.35-0.59) and the multi-tap bank 0.62-0.64
  (was 0.50-0.51). A sustained 0.8 FS tone at the extreme corner still stays
  under the saturation ceiling; a 0.97 FS sine held there clips lightly.
- New `test_reverb_level` regression pins the loudness band on both knob
  extremes with a decaying-note phrase, plus the runaway and peak bounds; the
  previous scaling fails it. `tests/test_realtime.c` now links libm for the
  phrase generator. Full host suite passes. Offline measurement only; not
  flashed, no hardware operation.

## Wet-printed capture, browser panel and installer checks — landed

- One uncommitted work set from a previous session, host-tested as a whole
  before landing: shared Tape, Stretch and Env listening now records the live
  dry/wet blend at the recording tick; Wet off and bypass still record dry.
  The held loop can feed Wet through the route selector, but only Listening
  prints effects and Tape overdub keeps writing clean input.
- Host tests pin the printed tail on all routes, route-independent capture,
  overdub never writing the effect back, and the reverb-mode loop gains.
- The browser panel follows the physical layout: a draggable PARA dial with
  click/hold, panel shortcuts, footswitch buttons lit from the firmware LED
  mask, and a rotating MASTER knob. The installer checker compares a connected
  pedal with the pinned release. `deploy.sh` builds, tests, publishes and
  verifies the bundle on golem5.
- Host-tested only: the C suites, 60 pytest cases and the Node tests pass on
  this exact tree. Not flashed; no hardware operation was performed.

## Screen readback diagnostic — installed and hardware-read on V17

- Added read-only diagnostic `0x68` SCREEN: freeze, read 16 RGB565 pixels at a
  time, release. It copies the same 240x240 `framebuffer` the LCD is blitted
  from; freezing skips redraws so a 3,600-reply read is one consistent frame,
  and the lease expires by itself after 10 s. No flash, settings, sample or OTA
  command is involved.
- Host codec extended in `tools/runtime_protocol.py` (typed requests and
  decoders, refusals as `0x69`), new `tools/screen_dump.py` writer, and
  scripted-peer tests in `tests/test_runtime_protocol.py` plus
  `tests/test_screen_dump.py`. 60 host tests, the C suites and the preview test
  pass; the offline package and loader validators passed for the new source.
- Supervised install verified source `b294aadc4ccfce50…`, mode granular,
  boots 6→7, fault=0, late=0, LCD timeouts=0, max block 482 µs. Two captures
  after the update completed in 5.2 s each and the pedal stayed fault-free;
  the two frames differ slightly because the meter is live.
- The image is the render buffer, not a photographed LCD: contrast, backlight
  and panel ageing are still unmeasured. Evidence:
  `artifacts/runs/screen-readback-install-20261122-231822/`.

## Shared CLOCK capture correction — installed on V17

- Shared Grains plays while listening again. Both shared loop modes capture
  dry input. Changing CLOCK while listening starts a fresh capture; changing
  it while frozen retimes the existing audio without rewriting PCM.
- Host tests covered all 11 rates, live grain output and timing, frozen
  retiming, fresh capture and an echo in flight. Sanitizers and both offline
  V17 validators passed. Legacy fixture WAVs were byte-identical.
- The supervised update verified source `32f9a90921a97ccf…` and passed the
  10-second startup check with no faults, late blocks or LCD timeouts.
  Maximum block time was 476 µs. Physical listening and top-rate stress
  tests remain outstanding. Evidence:
  `artifacts/runs/clock-refill-install-20261122-212612/`.

## Shared CLOCK — installed on V17

- Shared is the granular boot default. Its eleven steps drive Grains, Tape,
  the Baseline wet path, Delay, and Slip. Both loop modes share captured PCM;
  Legacy restores the previous timing behavior. The dry bypass is unchanged.
- Host tests cover all eleven clocks and an echo already in flight when
  CLOCK changes. ASan/UBSan and both V17 offline validators passed at source
  `bdcb9b3860faf314…`. Legacy Baseline, Delay, and Slip fixture WAVs match the
  previous build byte for byte.
- The supervised update from Tape `8cdacaf56f3d4ace…` completed both phases
  and read back the expected Shared CLOCK source. The 10-second health
  check at startup showed zero faults, late blocks and LCD timeouts;
  maximum audio block was 332 µs. Evidence:
  `artifacts/runs/shared-clock-install-20261122-143236/`.
- Audible behavior and hardware timing at the top CLOCK setting still need
  to be checked.

## Tape CLOCK — installed on V17

- Added Tape under Loop Mode with eleven capture rates and up to 32.77 s
  of dry mono history. Changing CLOCK while frozen retimes the existing
  capture. The independent Tape speed sets direction and ½×–4× playback.
- Host fixtures verified all eleven write rates, 440 Hz → 220 Hz at half
  clock with the same capture bytes and double the period, return to the
  original rate, reverse, and mixed-rate refill. Tests and sanitizers passed;
  existing Grains/Baseline, Delay and Slip renders remained byte-identical.
- Both V17 packages passed offline validation at source `8cdacaf56f3d4ace…`.
  The first install attempt stopped before sending an update command because
  ALSA could not open the MIDI port. A read-only check confirmed Slip
  `f931830a…` was still running. A fresh, user-authorized attempt completed
  both phases and read back the expected Tape CLOCK source.
- The 10-second health check passed with zero faults, late blocks, or LCD
  timeouts, and a maximum audio block of 570 µs. MASTER stayed at zero.
  Evidence: `artifacts/runs/tape-clock-install-20261122-140108/`. Physical
  Tape control and audio behavior have not yet been verified.
- The existing wet effects do not follow Tape CLOCK yet; wet capture,
  overdub, Smooth, Half and Sync are deferred.

## Slip mode — offline validated

- Added a selectable Slip wet mode. TIME sets the sampling window; MODIFY
  selects forward or reverse playback in semitone steps. Baseline and Delay
  renders remain byte-identical to the previous build.
- Host tests covered actual sample direction and rate, the snippet overlap,
  ring wrap and mode isolation. Sanitizers and both V17 packages passed at
  source `f931830a1ddc57ee…`. Slip has not been flashed or hardware-tested.
- Synthetic demos: `artifacts/target-slip.wav` and
  `artifacts/target-slip-reverse.wav`.

## Turn-to-move menu navigation — installed on V17

- PARA now moves up/down through Switches and DIPs; pressing it opens
  the Wet Mode picker on the granular build. Turn to highlight Baseline or
  Delay and press again to apply. HOME cancels without changing the sound.
- Host tests, sanitizers and both V17 offline builds passed at source
  `79c98c5b3607fc40…`.
- One supervised flash completed both phases and read back the expected source.
  The 10-second runtime check had zero faults, late blocks, or LCD timeouts;
  maximum audio block was 559 µs. MASTER remained at zero. Evidence:
  `artifacts/runs/picker-install-20261122-054628/`.
- User confirmed the picker and Delay work on the pedal. They found the
  basic delay sound unexciting. Analog audio was not measured.

## Delay mode — offline validated

- Wet Mode now selects Baseline or Delay on the granular build. Delay has its
  own feedback ring, TIME sets echo spacing, and MODIFY sets feedback.
  Reverb, Slip, routing, independent wet bypass and the other menu rows
  remain unavailable. Baseline is still the boot default.
- Impulse tests verified echo spacing at all Clock settings, feedback from
  single echo to unity, fixed-tap transitions, capture and bypass. Host tests
  and ASan/UBSan passed; the Baseline fixture WAV was byte-identical to the
  prior build's fixture. See `artifacts/target-delay.wav` for synthetic audio.
- Both V17 packages passed offline validation at source `8a0648f2aaaabb27…`.
  This build was not flashed or hardware-tested.

## Switches and DIPs — supervised V17 update

- One supervised update from `746024b3…` to `1f568d185fe6b094…` completed
  both transfer phases. Readback matched the new source. The updater's
  previously unreachable second phase was fixed and tested with a simulated
  MIDI peer before installation.
- The 10-second runtime check passed with advancing audio blocks, zero
  faults, late blocks and LCD timeouts, and a maximum audio block of 554 µs.
  MASTER remained at zero. Evidence: `artifacts/runs/menu-install-20261121-230057/`.
- User confirmed the four-page HOME cycle and PARA menu behavior on the pedal.
  Bypass and freeze appeared to work in a quick check; analog audio was not
  measured. No retry, recovery or automatic flashing was performed.

## Switches and DIPs — offline only

- HOME now visits four pages. Switches and DIPs remember their highlighted rows
  until reboot; all options are read-only and presets are Live only. The audio
  engine, bypass and capture/freeze gestures are unchanged.
- The tagged `v0.2.0-pedal-ui` source fingerprint (`ae7c26e6…`) does not match
  the previously flashed HOME-fix artifact (`746024b3…`). The artifact's
  package SHA-256 was rechecked (`bef5aafb…`). The tagged target still has the
  `0x66` handler, but the host codec lacks that command. Do not infer artifact
  equivalence or diagnostic support from the tag annotation.
- `v0.1.0-audio-baseline` and its exact saved rollback package are unchanged.
  No device operation was performed for this menu.
- Host tests and ASan/UBSan passed. The synthetic target WAV is byte-identical
  to the WAV rendered from the audio baseline tag. Both V17 variants built
  and validated offline under source `1be3c4902d895f77…`; the new image has not
  been hardware-tested.

## 2026-11-20: supervised passthrough pilot — INSTALLED

Scope: one supervised passthrough install on the surveyed V17 unit, authorized
by the user ("ok go" + explicit safety confirmation). No granular image, no
automatic loop, no recovery or restore was run.

- Phone BLE had to be stopped first: the panel-claim HELLO returned rc=5 while
  a Bluetooth session owned the panel; USB flash path was never at fault.
  User disconnected; stateless BLE_STATE then showed connected=0, rx frozen.
- Pre-write gate passed: installed synth `1f6bf0ca48…74a303f`, layout
  `0x4000..0xA3000`, boots=10/late=13/lcd_timeouts=0 stable, flash `0xEB6014`,
  both original dumps rehashed to `24aaca6c…93e350`, package
  `63ae73e962ac…649203a` validated for passthrough.
- Transfer: 19 checksum requests, then 2,579 app-write requests through
  `ota-BlackBox_960`; every request answered inside the validated package, both
  completion phases matched exactly. No retry was needed or allowed.
- **Hardware-tested**: new application boots; USB identity `BlackBox_960` on the
  predicted exact port `Disposition:Disposition MIDI 1`; compiled source
  `9c34f08849…debd0f0` read back and matched; mode `passthrough`.
- **Hardware-tested runtime** (read-only diagnostics, 10 s continuous):
  boots stable at 1, fault=0, late=0, lcd_timeouts=0, max audio block 39 µs,
  DMA blocks advancing ~346/s (matches 128-frame halves), flash ID supported.
- **Hardware-tested signal-path indicators**: input_peak 1336 counts with no
  instrument, output_peak 0 at master_gain 0. The pot is read and honored; the
  codec RX path is delivering data. These are counters, not an audio recording.
- USB exposure matches intent: the ALSA card appears but has **no PCM devices**
  (no UAC in this build); only the MIDI port exists.
- Evidence: `artifacts/runs/disposition-passthrough-pilot-20261120/`
  (`events.jsonl`, `result.json`, `usb-identity.json`, package + manifest).
- **Not yet established**: physical LCD content, audible guitar passthrough,
  analog levels/noise/latency, sustained CPU margin under load, recovery,
  restoring the synth, and anything about the granular build.
- Automatic flashing remains disarmed. Next step is physical confirmation and a
  measured analog loop before any granular pilot.

## 2026-11-20: fade & cloud iteration — INSTALLED

- Current granular `2c6cb0c9…cbcf382f`, package `0b270836…a9b9800`, boots 4,
  `max_us 542`, fault/late 0. Fade length 30→80 ms on freeze toggle,
  defaults 100 ms/25/100 ms/150 scan → 160 ms/35/50 ms/80 scan, mix 61%,
  delay/reverb up. Pilot bug left device in loader; manual loader completion
  succeeded and rebooted cleanly. Polling remains passthrough-first free.
## 2026-11-20: granular pilot — INSTALLED

Scope: second supervised install, verified passthrough `9c34f088…` -> granular `2d10a2b4…`
on the surveyed V17 unit. One granular firmware now runs; this is the pedal.

- Verified before-state: passthrough, fault=0/late=0/lcd=0, source `9c34f088…debd0f0`.
- Transfer: 2,579 app-write requests via `ota-BlackBox_960`, preserved head.
- **Hardware-tested granular runtime** (10 s post-install): mode granular, fault=0,
  late=0, lcd_timeouts=0, `max_us=433` (well under 2902 µs), boots stable at 2,
  DMA blocks ~345/s, capture full (32,768 samples ≈ 1.49 s). Input peak 111k with
  idle/ambient signal, MASTER=0 as expected.
- Identity `BlackBox_960` on `Disposition:Disposition MIDI 1`, source
  `2d10a2b48…2a225a3a` read back. Package `09282ff5…3827d6` staged via `0xE0000`.
- Evidence: `artifacts/runs/disposition-granular-pilot-20261120/`
  (events, result, package, manifest). Analog character, latency and screen
  content remain **not hardware-tested**; next is the violin test.
- Automatic flashing remains disarmed; the next iteration loop will reuse this
  verified USB path once the granular audio is audibly qualified.

## 2026-11-20: supervised pilot preparation

- User said "ok go" after the supervised passthrough-pilot proposal.
  Started with read-only evidence; no upgrade/ROM/write command sent.
- Connected legacy app `BlackBox_950`, exact `Felucca:Felucca MIDI 1` USB port.
  Stateless health: boots=10, cumulative late=13 unchanged, LCD timeouts=0,
  advancing audio, supported flash and live JEDEC `0xEB6014`.
  Initial evidence: `artifacts/runs/disposition-readonly-20261120/survey.json`.
  Phone's remote-panel lease was not claimed.
- Both original 1 MiB dumps rehashed to the known identical SHA-256; preserved
  V17 boot-base evidence checked. Private backups remain in the sibling repo.
- Added immutable imports of the same pinned host MIDI transport/remote codec
  (66 source/licence files total). `pilot.py` binds exact port pairs, compares
  installed source/layout/health, transfers once through the expected loader,
  then validates Disposition source/mode and ten seconds of runtime progress.
- No substring matching, resumed-loader install, stock restore, factory writes,
  automatic retry, granular install or automatic-session arming exposed.
  Explicit real-world safety confirmations and exact package hash are required.
- Scripted MIDI-peer tests cover transfer/health, stateless preflight, source
  mismatch, wrong phase, ambiguous port, disconnects and post-install failure.
  These are host simulation, not physical installation evidence.
- User confirmed all supervised conditions. Read-only preflight passed and was
  journaled (`artifacts/runs/disposition-passthrough-preflight-20261120/`).
- **STOP before any write:** the panel-claim HELLO needed to read the installed
  source/layout returned rc=5, which the synth firmware uses for "a session is
  owned by the other transport". Laptop Bluetooth shows Blackbox not connected,
  so the phone is still attached/heartbeating over BLE despite the confirmation.
  Evidence: same run directory, `hello-rejected.json`. No upgrade/ROM command,
  flash write, retry or bypass followed; automatic flashing remains disarmed.
- The install gate (hello -> source/layout/health -> upgrade) therefore refused
  before transferring anything. This is the intended fail-closed behavior.
- Next: physically stop the phone's BLE control (close the companion app and
  disable the phone's Bluetooth, or power the phone off), re-confirm, then retry
  the single supervised passthrough pilot into a fresh run directory.

## 2026-11-20: V17 target firmware implementation

- User requested continued work toward flashable firmware, not installation.
  No device was opened, no firmware flashed, no dependencies installed/upgraded.
- Imported 64 immutable source/licence files from synth commit
  `312f1035504a96ba6a36ab042f917e7c558de763` and BSP
  `5942e68b89ab9ccd23f2c541d712ca38fe635f11`; all imports checksummed.
  The source repositories and their working-tree changes were left untouched.
- New full-duplex V17 board adapter derives from the pinned Juice-Box audio
  mapping. Software half pairing/sentinels, cadence/deadline failure mute,
  physical MASTER ceiling, ADC/encoder/button handling implemented.
- New portable fixed-point backend: ~1.49 s RAM capture, eight bounded grains,
  freeze/reverse/scan/spray, fractional reads, parabolic envelopes, simple
  feedback delay/damped-comb reverb and 50/100/200% shared software Clock.
  Host conversion/gain path is the same one compiled into the application.
- Original native 240x240 renderer with actual grain positions, source/spray,
  peak overview, parameter help and clipping/grain-limit/fault warnings.
  Coherent audio snapshots and four-row LCD DMA strips separate audio/UI work.
- Standalone entry/linker layout, USB identity/read-only diagnostics, restricted
  OTA staging and attributed RAM-loader wrapper. No synth engines/sequencer,
  BLE, user storage, automatic recovery or target updater CLI imported.
- Both passthrough and granular `.fwsc` formats compiled successfully during
  development. Actual imported loader core passed simulated NOR corruption,
  wrong-layout/capacity rejection, transfer error, installation, preserved
  boot head/data and no-erase repeat installation on generated packages.
- Added current-source/component/package validator and read-only status/source/
  levels protocol codec. Source-keyed output directories prevent confusion
  between successive source builds.
- Final host checks: 30 pytest cases, the float engine checks, fixed-point DSP/
  codec path checks, controls/pixel-guard checks and four Node UI-model tests
  pass. All three C suites pass ASan/UBSan.
- Actual target-DSP WAV and C-renderer PPM/PNG saved under artifacts/. Synthetic
  input only; zero rejected births in the default four-second target demo.
- Final source SHA-256:
  `16b842c77500d374068d7a182e6633f562ec0ed6c0ff774d02d38959e67d350e`.
- Passthrough artifact:
  `artifacts/firmware/blackbox-v17/passthrough/16b842c77500d374/disposition-v17-passthrough-960.fwsc`,
  SHA-256 `6c39ba319f2dfc9ea30a207acf1716f978d52965d8c0bbf114433ced2278bf3b`.
- Granular artifact:
  `artifacts/firmware/blackbox-v17/granular/16b842c77500d374/disposition-v17-granular-960.fwsc`,
  SHA-256 `4f358764e17d780e967b2ced7c662cdd5996b96352f1064a1d0361a19864bd5e`.
- Both independent current-source validators pass. Granular package rebuilt
  independently with byte-identical SHA-256. Disposable artifact-copy negative
  checks reject package corruption, altered loader, stale source and missing
  checksums; evidence in `artifacts/validation-negative/results.json`.
- Granular app 19,608 bytes; general SRAM 10,168 used / 63,560 spare; buffer pool
  246,796 used / 121,844 spare. RAM loader 8,728 bytes, staged form 7,387 bytes.
  These are compile/link budgets, **not CPU/audio headroom measurements**.
- CPU timing, codec input, physical display, analog sound, latency, first
  installation and recovery remain **not hardware-tested**. Supervised updater
  health-gate adaptation and passthrough pilot are next. No automatic session,
  commit, remote publication or device write.

## 2026-11-19: independent host prototype

- Created a dedicated local Git repository, separate from the synth.
- Recorded the latest synth source revision and working-tree evidence without
  changing that project or copying private data.
- Original bounded C grain engine: rolling capture, freeze, source scan, spray,
  forward/reverse fractional playback, Hann windows and fixed voice slots.
- Offline synthetic plucked-source WAV renderer with timestamped real grain data.
- 240×240 canvas preview, synchronized to rendered audio, with contextual help.
- No target firmware, device access, Bluetooth import, delay/reverb or shared
  Clock yet. Browser selectors explain the render, not live parameter changes.
- Host-tested: five C engine checks, 11 pytest renderer cases and four Node
  UI-model tests pass. C engine also passes ASan/UBSan. Caller-owned engine
  storage is 88,648 bytes on this host; this is not total target RAM usage.
- Default eight-second render reports zero rejected grain births. Saturation
  tests deliberately exceed the fixed grain slots and verify bounded behavior.
- Browser-tested in existing headless Chromium: desktop/mobile layouts, control
  selection, audio loading, timeline seeking and muted playback-clock progress.
  Screenshots saved privately in artifacts/. An initial smoke test caught WAV
  seeking snapping to zero on the
  Python static server (no Range support); loading the WAV as a blob fixed it.
- Playback smoke requires a simulated user gesture, just like the visible Play
  button; the initial no-gesture harness attempt was rejected by Chromium's
  autoplay policy. No audible/analog sound quality is claimed from this check.
- Used the existing sibling Python environment for pytest; no dependencies or
  system packages installed/upgraded. Standalone users need their own pytest
  environment (PYTHON override) or explicit uv development setup.
- Preview server bound only to 127.0.0.1:8765 for local review. No public remote,
  Git commit or release created. Synth working-tree status is unchanged.
