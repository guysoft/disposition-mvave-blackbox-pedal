# Architecture

There are two deliberately separate backends: the original float host study
and a freestanding fixed-point target implementation.

## Target application

`firmware/target/app.c` is a unity build of the immutable BSP, new board adapters,
integer DSP, portable controls and C screen renderer. No synth voices,
sequencer, Android emulator, BLE stack or settings persistence are included.
Startup holds CPU2, establishes SRAM/load sections and vectors, starts USB
before LCD/audio, reads MASTER and flash ID, then starts TIMER5/ALNK.

`firmware/dsp/realtime.c` owns 197,384 bytes on the host: capture, fixed grain
slots, delay/comb memory, incremental peaks and state. Codec-rate conversion and
24-bit-safe gain live in the same tested portable module. Target `.pool` includes
this engine and a 115,200-byte LCD framebuffer. General SRAM/pool budgets remain
72/360 KiB with 4/8 KiB enforced spare.

ALNK interrupt owns DSP and publishes bounded double-buffered UI snapshots.
Main loop copies with a publication-counter retry. Main publishes complete
control/gain mailboxes; audio reads the active slot once per block.
TIMER5 samples only the encoder and system tick. Main owns shared ADC conversions,
debounce, USB polling, OTA dispatch and LCD work. SPI DMA runs in four-row strips;
framebuffer is immutable until the full transfer completes. No full-buffer
waveform scan occurs in the audio interrupt.

View and menu row selections belong to main-loop panel state, not the audio
snapshot. Encoder steps on the menu pages never reach the knob editor. The
granular build's Wet Mode picker holds its highlighted choice in panel state.
Only confirmation sends it through the existing audio mailbox; HOME can cancel
without changing the sound. Other menu rows are read-only.

Baseline keeps its original DSP path. Delay has a separate bounded ring, fed
by live input plus feedback. A time or clock change crossfades two fixed taps
over 20 ms instead of dragging the read head. Retargets wait for an in-progress
tap fade. Entering Delay invalidates old ring samples in constant time. The
listening looper captures the active dry/echo mix; when frozen it plays its
grains alongside the live Delay. Slip shares the wet-history allocation,
using the full ring for two overlapping fixed-point snippet voices. A new
voice reads a complete recent window and latches its rate and duration.
Size and pitch changes affect future voices. The overlap crossfades snippet
seams, and mode entry invalidates history in constant time. The routing
switch and independent channel bypass are not implemented.

Tape shares the volatile capture ring with Grains. At the codec rate, a
fractional phase accumulator writes a box-averaged PCM sample at each recording
tick; frozen playback advances a separate fractional read phase over the
selected chronological region. A mode change starts a new history only while
listening. Tape does not alter the legacy half-rate wet engine or the dry bypass,
in Legacy. Shared CLOCK advances the wet engine and capture on one fractional
tick and interpolates its wet return back to codec rate. Fixed wet tap lengths
preserve histories across live clock edits. Shared Grains and Tape can switch
while listening without discarding PCM; switching to or from Legacy invalidates
the incompatible history. In Shared, a live rate edit also invalidates the
capture and resets the input accumulator, without clearing wet history.
The shared Grains capture is dry; live grains run before the wet mix. Shared
Tape, Stretch and Env capture the live dry/wet blend at the recording tick,
before codec interpolation and MASTER. Wet off and bypass record dry.
The held loop can feed Wet through the route selector, but only Listening
prints effects; Tape and Stretch overdub use clean input. Grain birth spacing and new
grain lengths use the current tick rate. Neither path adds a sample allocation.

Env plans its next slice move before the final interpolation, aiming either
through the capture or back to the slice start. Stretch interleaves two
crossfading pairs of forward read heads. MODIFY selects signed scan rates
of 1/4, 1/2, 2/3 or unity, without changing the speed within a grain.
The second pair starts midway between the primary anchors, and ramps out
at noon and full clockwise. At noon a fixed slice repeats with a short
crossfade; at maximum the primary reads align for normal playback.
LENGTH changes take effect at the next primary grain boundary.
Stretch overdub writes once per crossed PCM boundary along the louder
primary read head, not into every overlapping grain. CLOCK changes that
head's local read/write rate without moving the recorded PCM or writing
across a jump. As with the reference, a layer can land in unexpected places
when stretched. The panel's LATCH setting defaults off and clears active
overdub when disabled or when the loop is released. Ineligible transits
(Env, Legacy) pause a latched overdub instead of dropping it. The capture
footswitch only toggles the loop on quick taps: a hold released between the
tap window and the overdub threshold is ignored, so a missed overdub gesture
cannot release a held loop. LATCH currently affects Capture only; the Wet
hold function is not implemented.

The shared controls mark a held loop as protected when overdub engages.
A release tap opens a timed full-screen prompt instead of changing `frozen`.
Only an unambiguous left footswitch press confirms release and clears the
protection and latch. The DSP continues normally during the prompt. New
browser saves preserve the protection flag; older saves still load.

The stereo render still advances one mono engine per codec frame. Stretch
SPREAD adds a complementary L/R gain to the direct loop after Wet routing
and before MASTER. Its midpoint is the old mono mix before clipping. The
phase accumulator follows CLOCK and the magnitude of MODIFY without jumping
on knob edits. Wet returns stay centered: the mono effect can contain both
instrument and loop tails. If Wet replaces the direct loop, no side signal
remains. Neither capture nor overdub sees the output panner.

The V17 granular application uses the platform's UAC1 duplex rings. TIMER5
services USB at 2 kHz; the codec ISR takes a resampled playback block, folds
it to mono, and adds it to guitar with 24-bit saturation before DSP. It taps
the final interleaved post-MASTER TX block for USB recording. The OTA path
masks TIMER5 before handing USB polling back to the main loop.

Audio channel events are acknowledged before rendering and paired. Software
half tracking uses RX sentinels/cadence checks and stops on ambiguity instead
of trying arbitrary half flips. Render deadline/phase and LCD transfer faults
mute audio while main-loop diagnostics remain available if the app is healthy.

The imported loader core checks installed boot base, flash ID/capacity, package
CRCs/key/layout before erase, then sector readback. Runtime flash writes are
restricted to OTA staging. Startup does not perform persistence scans, plaintext
XIP-window setup, automatic cleanup writes or calibration operations.

`tools/build_firmware.py` verifies imported hashes, compiles/packages, enforces
linker budgets and runs the real loader-core NOR simulation. Source-keyed outputs
avoid confusing successive builds. `validate_firmware.py` independently refuses
stale source/package mismatches. Neither program opens a device.

See docs/FIRMWARE.md for controls, diagnostic wire fields, limitations and gates.

## Original float/browser study

`firmware/dsp/granular.c` owns a two-second int16 mono recording ring at 22.05 kHz,
16 fixed grain slots, a deterministic PRNG and bounded parameters. Grains use
linear sample interpolation and Hann envelopes. Grain rate and source scan
are separate: scan chooses where future grains originate, rate controls
each grain's pitch/direction. Existing grains retain their duration/rate when
parameters change; mix/scan and future births use current parameters.

The source position is normalized to the valid physical buffer. Waveform
coordinates are physical buffer coordinates, not a chronological scrolling
timeline; the write marker identifies the seam once the ring wraps.
Freeze stops recording, not grain playback or source scanning.
Output uses fixed wet headroom and final clipping, not a transparent limiter.
Aliasing at extreme rates, long-grain boundary artifacts and real-time parameter
smoothing remain audio-quality work. No anti-alias resampler is implemented.

`tools/render.c` supplies a deterministic synthetic source, freezes after two
seconds and writes mono PCM16 WAV plus 20 Hz JSON snapshots. Waveform reduction
is offline; do not transplant its full-buffer scan into the audio interrupt.
Grain envelope/read position refer to the next output frame at snapshot time.

`preview/model.mjs` selects timestamped snapshots and projects known grain
positions/envelopes between snapshots. It does not invent unseen births.
`preview/app.js` draws the 240×240 screen using HTML audio currentTime.
Short grains may be omitted at this telemetry rate. Trails approximate recent
motion and are clipped at the waveform edge. Marker paths, stroke length and
envelope brightness explain the engine but are not a sample-accurate scope.

The target implements a nonblocking snapshot boundary separately; its CPU/LCD
cost is still unmeasured. Future USB/BLE parameter control must drive pedal state,
never a second audio emulator.

## Playable browser pedal

`emulator/pedal.c` wraps the same fixed-point DSP, `dc_tick` controls and
RGB565 renderer used by the target. `worklet.js` runs the engine at the
nominal codec rate and linearly resamples to/from the browser audio rate.
It sends a small UI snapshot about every 120 ms; the main thread renders
it using a second Wasm instance so canvas work cannot block audio.
`make test-emulator` compares native and Wasm audio and framebuffer bytes
before resampling and tests both 44.1 kHz and 48 kHz worklet paths.
## Reverb

TIME scales the fractional tap and tank lengths. An interpolated Q14 table
sets each tank line's feedback from its nominal length and a target RT60 at
16 kHz. The target is a design curve, not a measured decay time: damping,
modulation, and the shifted branch change the actual decay. CLOCK still
scales the whole response in real time.
MODIFY blurs the weighted taps with small delay modulation, raises the
short reflections, and brings up an eight-line Hadamard tank fed partly
by the same taps. At the top of the control, one feedback line mixes in
a quiet shifted copy using a fixed-point quadrature pair. Its oscillator
runs on the wet tick, so CLOCK also changes the offset. This is not an
octave pitch shifter, and no proprietary algorithm is assumed.

## Wet Freeze

Wet Freeze is independent of the micro-looper's capture flag. Delay
recirculates the current echo at exact unity without accepting input.
Slip keeps the last launched source window and starts overlapping heads on
that same window at the current pitch and direction. Reverb uses the
otherwise idle Wet history to hold one TIME-scaled window of its actual
return, including a tail after the input has gone silent. Three allpass
stages write the smeared sound back into the hold; there is no unmodified
copy under the smear. The same history array is reused across modes; no
additional PCM allocation or copy on the freeze edge. Reverb and Slip
window sizes stay fixed while held, but the shared CLOCK still affects
playback. These window choices and smear topology are approximations.

## Browser deployment

The front panel uses the firmware LCD unchanged (240 × 240, displayed up to
480 × 480). PARA rotation sends encoder steps; PARA Click and the two
footswitches send button edges to the same debouncer as the device. FX and CAB
read the firmware LED mask from the display snapshot.

Run `./deploy.sh` to test the current checkout and publish the browser pedal
to `disposition.kitch.win`. It checks `.venv`, the sibling `mvave/.venv`,
then system Python for pytest. Set `PYTHON` to override.
The script backs up the previous web bundle on golem5 and verifies the live
files against the build. It leaves `/installer/` and pedal firmware untouched.
