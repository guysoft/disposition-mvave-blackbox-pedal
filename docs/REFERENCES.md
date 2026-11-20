# Source and design references

Inspected 2026-11-19. External repositories can change; pin any selected import
before copying code.

## Platform

- Local sibling: `../mvave`, upstream URL
  https://github.com/guysoft/blackbox-fm1
- Inspected source HEAD: `312f1035504a96ba6a36ab042f917e7c558de763`.
- That tree had modified README.md, PROGRESS.md, META.md and
  docs/BLACKBOX-DEVELOPMENT.md. Left untouched. Latest evidence was read from the
  working-tree PROGRESS.md, not assumed to exist at the commit.
- Immutable source import now lives under `vendor/platform`; `IMPORT.json`
  records both revisions and every exported file checksum.
- Companion: https://github.com/guysoft/blackbox-companion-app
- Juice-Box: https://github.com/JPMViana/juicebox-nam-player
  (GPL-3.0), pinned local reference `16edaee1cdcccb8a13b80cea579354ec219f6b3e`,
  especially docs/06-stock-firmware-analysis.md and the audio_start mapping.
  The new full-duplex adapter derives from its published register/pin sequence.

## Sound and visualization

- Lucid waveform and grain visualization:
  https://manual.minimal.audio/lucid-manual/granular-view/waveform-display
- Robert Henke Granulator:
  https://www.roberthenke.com/technology/granulator.html
- Clouds granular DSP:
  https://github.com/pichenettes/eurorack/tree/master/clouds
  The inspected granular_processor.h carries an MIT licence. Any selected
  dependencies need their own licence/provenance review.

The DSP and visual design are original. No proprietary granular code/artwork was
copied. Platform loader/BSP/package/LCD sources are imported with notices; the
target loader wrapper and linker map are attributed derivatives. Links are research references, not
claims of their algorithms, sound equivalence or hardware support.
