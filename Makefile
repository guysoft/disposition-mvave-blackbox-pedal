CC ?= cc
PYTHON ?= python3
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror -pedantic
CPPFLAGS += -Ifirmware/dsp
LDLIBS += -lm
SCENE ?= stretch
TOOLCHAIN ?= artifacts/toolchain/jieli-linux-toolchains-20260730.1
STOCK ?= artifacts/downloads/BlackBox-wayback-20250705.fwsc
VERSION ?= 0.1.0-dev
UV := artifacts/toolchain/uv-x86_64-unknown-linux-gnu/uv
MODE ?= passthrough
WASM_CC ?= clang
EMU_SOURCES = emulator/pedal.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c
EMU_HEADERS = $(wildcard firmware/dsp/*.h firmware/pedal/*.h firmware/ui/*.h)
EMU_ASSETS = emulator/index.html emulator/style.css emulator/app.js emulator/worklet.js
EMU_EXPORTS = emu_rate emu_state_size emu_state emu_view emu_init emu_sample emu_tick_due emu_snapshot emu_draw
EMU_EXPORTS += emu_loop emu_loop_capacity emu_loop_save emu_loop_restore emu_hold
EMU_EXPORTS += emu_dub_status emu_confirm
EMU_EXPORTS += emu_leds emu_sample_right
comma := ,

.PHONY: all setup test demo serve sanitize firmware release plugin target-demo emulator test-emulator
all: build/render

build:
	mkdir -p build

artifacts:
	mkdir -p artifacts

build/render: tools/render.c firmware/dsp/granular.c firmware/dsp/granular.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tools/render.c firmware/dsp/granular.c -o $@ $(LDLIBS)

build/test-granular: tests/test_granular.c firmware/dsp/granular.c firmware/dsp/granular.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_granular.c firmware/dsp/granular.c -o $@ $(LDLIBS)

build/test-realtime: tests/test_realtime.c firmware/dsp/realtime.c $(EMU_HEADERS) firmware/target/usb_audio.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_realtime.c firmware/dsp/realtime.c -o $@ $(LDLIBS)

build/test-controls-screen: tests/test_controls_screen.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c $(EMU_HEADERS) firmware/boards/blackbox/battery.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_controls_screen.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c -o $@

build/render-target: tools/render_target.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c $(EMU_HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tools/render_target.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c -o $@ $(LDLIBS)

test: build/test-granular build/render build/test-realtime build/test-controls-screen test-emulator
	./build/test-granular
	./build/test-realtime
	./build/test-controls-screen
	$(PYTHON) -m pytest tests -q
	node --test tests/test_preview.mjs tests/test_installer.mjs

sanitize: | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_granular.c firmware/dsp/granular.c -o build/test-sanitize $(LDLIBS)
	./build/test-sanitize
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_realtime.c firmware/dsp/realtime.c -o build/test-realtime-sanitize $(LDLIBS)
	./build/test-realtime-sanitize
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_controls_screen.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c -o build/test-controls-sanitize
	./build/test-controls-sanitize

demo: build/render | artifacts
	./build/render artifacts/demo.wav artifacts/demo.json $(SCENE) 8

serve:
	$(PYTHON) -m http.server 8765 --bind 127.0.0.1

setup:
	python3 tools/bootstrap.py --fetch
	$(UV) sync --frozen
firmware:
	$(PYTHON) tools/build_firmware.py --toolchain "$(TOOLCHAIN)" --stock "$(STOCK)" --mode "$(MODE)" --version "$(VERSION)"
plugin:
	sh tools/fetch_dpf.sh
	cmake -S plugin -B build/plugin -DDPF_PATH="$(CURDIR)/artifacts/dpf" -DCMAKE_BUILD_TYPE=Release
	cmake --build build/plugin -j
release:
	$(PYTHON) tools/release.py --version "$(VERSION)" --output artifacts/release
plugin-release:
	$(PYTHON) tools/package_plugin.py --platform linux --version "$(VERSION)" --build-dir build/plugin --output artifacts/plugin

target-demo: build/render-target | artifacts
	./build/render-target artifacts/target-demo.wav artifacts/target-screen.ppm

build/emulator/pedal.wasm: $(EMU_SOURCES) $(EMU_HEADERS) Makefile | build
	mkdir -p build/emulator
	$(WASM_CC) --target=wasm32 -ffreestanding -fno-builtin -nostdlib $(CFLAGS) \
		-Wl,--no-entry -Wl,--export-memory -Wl,--strip-all $(addprefix -Wl$(comma)--export=,$(EMU_EXPORTS)) \
		$(EMU_SOURCES) -o $@

emulator: build/emulator/pedal.wasm $(EMU_ASSETS)
	cp $(EMU_ASSETS) build/emulator/
	tar -czf build/emulator/source.tar.gz LICENSE Makefile emulator/ $(EMU_SOURCES:emulator/pedal.c=) $(EMU_HEADERS) firmware/ui/OFL-InterTight.txt tests/emulator_native.c tests/test_emulator.mjs

build/emulator-native: tests/emulator_native.c $(EMU_SOURCES) $(EMU_HEADERS) | build
	$(CC) $(CFLAGS) tests/emulator_native.c $(EMU_SOURCES) -o $@

test-emulator: emulator build/emulator-native
	node --test tests/test_emulator.mjs
