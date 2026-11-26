# Disposition

A standalone ambient micro-looper for the **M-VAVE ANN BlackBox**.
Independent project; not affiliated with M-VAVE or Felucca.

The goal: catch a moment of guitar, stretch/reverse it, and dissolve it into
space—with a screen that explains what the sound is doing.

## Status

**Experimental V17 firmware now builds into `.fwsc` update packages.**
Both a guitar-passthrough pilot and a granular-pedal build are available locally.
The actual target uses fixed-point DSP, full-duplex guitar audio, physical
controls and an original 240×240 grain display.

**Not hardware-tested. Do not install without the supervised pilot gate.**
Target compilation, memory checks and simulated loader installation do not prove
boot, codec input, physical LCD, sound quality, latency or CPU headroom.
There is no automatic flashing loop. The single-use supervised pilot tool is
separately gated; Bluetooth and persistence are off.

Granular build: ~1.49-second mono capture, eight grain slots, freeze, signed
playback rate, scan/spray, delay, compact comb reverb and a shared ½/1/2×
software Clock. This is an early implementation.
Bypass/passthrough keep the full-rate digital input; effects run at half rate.
All output respects physical MASTER with a -6 dB maximum ceiling.

HOME cycles Advanced → Pedal → Switches → DIPs. In the menus, turn PARA
to move the highlight and press to select. On the granular build, press
PARA on Wet Mode to open the picker. Turn to choose **Baseline** (the
default sound), **Delay**, or **Slip**, then press to apply. HOME cancels the
picker. In the Pedal view, FX selects **TIME** and DLY selects **MODIFY**.
In Delay they set echo spacing and feedback. In Slip they set snippet length
and forward/reverse pitch. **Loop Mode** selects Grains or Tape. **Clock Mode**
defaults to Shared: the same 2K–64K CLOCK changes capture length, loop playback,
and wet timing. Choose Legacy while listening for the previous timing behavior.
In Shared Tape, **Routing** selects Input, Both, or Loop. Presets are Live only.

The original float host prototype and browser study remain useful references.
They use a different buffer/window/voice budget than the target build.

## Build firmware (offline only)

Uses the existing JieLi Linux toolchain and **exact official V17 donor**.
No SDK/dependency download, device connection or installation is performed.

```sh
make firmware TOOLCHAIN=/path/to/jieli-toolchain STOCK=/path/to/BlackBox_017.fwsc
make firmware TOOLCHAIN=/path/to/jieli-toolchain STOCK=/path/to/BlackBox_017.fwsc MODE=granular
python3 tools/validate_firmware.py artifacts/firmware/blackbox-v17/granular/SOURCE_PREFIX/disposition-v17-granular-960.fwsc
```

Build prints the exact source-keyed package directory, manifest, checksums,
memory budget and loader-test results. Start hardware qualification with
**passthrough**, not the granular package. See [firmware build and pilot
procedure](docs/FIRMWARE.md) and [hardware gates](docs/HARDWARE.md).

```sh
make target-demo  # exact target DSP -> WAV; exact C screen -> PPM, under artifacts/
```

## Try it

### Playable browser pedal

Open [disposition.kitch.win](https://disposition.kitch.win), or build and
serve it locally with Clang, `wasm-ld`, and Python:

```sh
make test-emulator
python3 -m http.server 8766 --bind 127.0.0.1 --directory build/emulator
```

On `http://127.0.0.1:8766`, press **Start audio** and pick a built-in tone
or **Live input** for a browser-visible mic/interface. Live monitoring
starts muted; use headphones. Audio is processed locally, not uploaded.
The UI and DSP run the firmware C code; this is not a hardware test.

### Prerecorded visualization

Requirements: an existing C11 compiler (`cc`), Make, Python 3 (static server),
pytest for renderer tests, Node.js for UI-model tests, and a modern browser.
Nothing is installed automatically. Python development dependencies are declared
in `pyproject.toml` for explicit setup with uv.

For a fresh Python environment, explicitly run `uv sync --group dev`, then use
`make test PYTHON=.venv/bin/python`. Alternatively select an existing pytest
environment with the `PYTHON` override.

```sh
make test
make demo                         # stretch; artifacts/demo.wav + demo.json
make serve                        # http://127.0.0.1:8765
```

Open the URL and press **Play audio + grains**. For other real DSP renders:

```sh
make demo SCENE=reverse
make demo SCENE=sparse
```

Reload the page after rendering. On-screen parameter selection explains the
current render; **it does not change the audio**. The first two seconds show
live recording; the remaining audio explores the frozen buffer.
The waveform is a compact peak overview, not a sample-accurate oscilloscope.
Set `PYTHON=/path/to/python` for an existing environment containing pytest.

## Project map

- `firmware/dsp/`: fixed-point target engine and float host reference.
- `firmware/target/`: standalone application, linker layout and RAM update loader.
- `firmware/boards/blackbox/`: new full-duplex board/panel adapters.
- `firmware/pedal/`, `firmware/ui/`: portable controls and C grain visualization.
- `vendor/platform/`: immutable, checksummed BSP/package/loader source and licences.
- `tools/build_firmware.py`, `tools/validate_firmware.py`: offline target tooling.
- `tools/runtime_protocol.py`: read-only diagnostic codec, no device access.
- `tools/pilot.py`: read-only preflight and explicitly confirmed, passthrough-only
  supervised installation; exact ports, no resume/recovery.
- `tools/render.c`: offline audio/telemetry renderer using that engine.
- `preview/`: original canvas visualization, audio-clock synchronized.
- `emulator/`: playable WebAssembly pedal, with test tones and live input.
- `tests/`: engine and renderer regression checks.
- `docs/`: design, provenance and hardware gates.
- `INTERNALS.md`, `RULES.md`, `PRODUCT.md`, `META.md`: architecture and conventions.

## Next milestones

1. Separately authorize and supervise the V17 passthrough pilot.
2. Measure actual ADC/DAC operation, levels, noise and latency.
3. Qualify the granular build under worst-case audio/display/USB work.
4. Refine smoothing, alias control, spatial sound and performance gestures.
5. Integrate the synth project's proven Bluetooth control into this application.

See [screen design](docs/SCREEN.md), [hardware gates](docs/HARDWARE.md) and
[source references](docs/REFERENCES.md). Original code is GPL-3.0-only;
see `LICENSE` and `CREDITS.md`.
