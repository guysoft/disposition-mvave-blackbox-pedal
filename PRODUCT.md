# Disposition product requirements

- Separate, standalone Blackbox firmware for granular capture and spatial effects.
- Always-listening micro-capture, forward/reverse and tape-speed playback,
  granular stretch, spatial delay/reverb and shared musical Clock.
- First target is the surveyed M-VAVE ANN BlackBox V17 hardware. Mono input is acceptable initially.
- Playable from physical controls without a phone or computer.
- Screen teaches the sound: source waveform, recording state, grain origin,
  read direction, grain envelopes, source spray and meaningful parameter values.
- Contextual help explains the selected control without leaving performance view.
- Atmosphere comes from actual engine state; decorative motion stays secondary.
- Two footswitches: Capture and Space proposed; exact bypass/hold gestures
  require a user decision and a physical-control coverage test.
- Retain the physical MASTER ceiling. No analog dry-through/true-bypass claim.
- MISO + SPREAD pan direct Stretch playback in the browser and V17 codec
  stream. Guitar input, recording and Wet returns remain mono. Analog L/R
  output on the pedal still requires a hardware check.
- V17 granular supports a USB DAW send into the mono DSP and a stereo
  post-MASTER return. Linux enumeration and a short muted duplex test passed;
  non-silent streaming remains to be verified. The browser uses Web Audio
  rather than a USB endpoint.
- No requirement for sample persistence, amp modelling or synth sequencing.
- Host prototype selectors explain a prerecorded render; live parameter editing
  in that preview is not implemented.
- First target implementation: ~1.49 s mono, eight fixed-point grains, simple
  delay/damped-comb reverb and shared software 50/100/200% Clock.
- In the granular build the left footswitch taps to bypass Wet and holds to
  freeze the selected effect. The right footswitch remains independent.
  LATCH makes both hold actions tap-free: one hold starts, another ends.
- Rate-converted effect bandwidth and simple spatial algorithms are explicit
  first-build compromises.
- HOME cycles Advanced, Pedal, Switches and DIPs. The granular build can select
  Delay or Slip on the Wet Mode row or return to Baseline. Remaining menu rows are
  read-only; presets are Live only.
- In menus, turn PARA to move the highlight and press to select. In the Wet
  Mode picker, turn to choose, press to apply, or press HOME to cancel.
- The Loop Mode picker offers Grains and Tape while listening. The default
  Shared CLOCK sets the capture window, playback speed and wet effect timing.
  Clock Mode → Legacy preserves the previous separate timing behavior.
