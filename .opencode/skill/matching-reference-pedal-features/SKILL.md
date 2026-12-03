---
name: matching-reference-pedal-features
description: Use when implementing, changing, or debugging any pedal control, mode, menu row, knob mapping, or sound in this repo; when the user asks whether the reference pedal has a feature; or when the user reports that a behavior or sound seems wrong. Also use before adding any new control.
---

# Matching reference pedal features

## Overview

Every control, mode and sound in this repo must match the reference pedal
unless the user explicitly approved a deviation in advance. Research the
reference first, then implement; never invent from memory.

## When to use

- Any new or changed control, mode, menu row, knob meaning, or sound algorithm.
- The user asks "does the reference pedal do X?" or reports a wrong sound.
- Before writing an implementation plan for any pedal feature.

## Source hierarchy (cite all three levels)

1. **Reference manual** (highest authority). Download and extract:
   ```bash
   curl -sL -o /tmp/opencode/manual.pdf "$(cat artifacts/reference/manual-url.txt)"
   pdftotext -layout /tmp/opencode/manual.pdf /tmp/opencode/manual.txt
   ```
   Quote exact sentences with page numbers for every behavior you implement.
   The URL file lives in ignored `artifacts/`; never put the reference
   product name or its URL in source, commits or repo docs — write "the
   reference pedal" and "the reference manual" (META.md rule).
2. **Manufacturer statements** (intent): product pages, interviews, support
   quotes. The wet channel and the looper channel were each designed by an
   outside collaborator, and their interviews describe the algorithms
   (grain movement, tap clusters, frequency shifting) in words the manual
   only summarizes. Fetch pages and quote exactly; state what is confirmed
   versus inferred, and for which hardware revision.
3. **Reviews and forums** (lowest, character only): useful for choosing what
   to measure, never for implementing. Journalists misuse terms — a review
   calling a wash "shimmer" does not make it a pitch-shifting shimmer.

## Compare before implementing

1. Extract the reference behavior: knob meanings per mode, the min/noon/max
   edge positions, reverse semantics, freeze behavior, defaults.
2. Read our DSP (`firmware/dsp/realtime.c`) and list every deviation
   explicitly in a table. Do not silently pick an interpretation.
3. Present the table with citations and let the user decide ambiguities
   and approve exceptions. Record approvals in PROGRESS.md.

## Evidence for sound claims

- Render matched-level A/B WAVs into ignored `artifacts/`: same source,
  same knobs, old vs new, normalized to equal active RMS before comparing
  tails. Label them synthetic/offline (RULES.md).
- Measure with offline probes built from scratch copies in `/tmp/opencode`,
  not from repo files: RMS bands, spectral decay, autocorrelation
  periodicity.
- For live user reports, capture the browser output and analyze it:
  `pactl list sink-inputs` to find the pedal tab, then
  `parec --monitor-stream=INDEX --device=<sink>.monitor --file-format=wav`
  into `artifacts/`. Keep captures ignored; they are user data.
- Never claim "matches the reference" from tests alone: distinguish
  host-tested from hardware-tested, and say what remains unverified.

## Common mistakes

| Excuse | Reality |
|---|---|
| "I remember the demo sounding like X" | Verify in the manual first; memory once invented a shimmer no source confirmed. |
| "A review called it shimmer" | Check manufacturer statements before believing review vocabulary. |
| "This convenience control improves it" | New controls need explicit user approval (META.md); an unapproved capture row was built and had to be removed. |
| "Measurements match, so it matches" | Measurements verify our own behavior only; reference-equality needs listening on hardware. |
