CC ?= cc
PYTHON ?= python3
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror -pedantic
CPPFLAGS += -Ifirmware/dsp
LDLIBS += -lm
SCENE ?= stretch
MODE ?= passthrough

.PHONY: all test demo serve sanitize firmware target-demo
all: build/render

build:
	mkdir -p build

artifacts:
	mkdir -p artifacts

build/render: tools/render.c firmware/dsp/granular.c firmware/dsp/granular.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tools/render.c firmware/dsp/granular.c -o $@ $(LDLIBS)

build/test-granular: tests/test_granular.c firmware/dsp/granular.c firmware/dsp/granular.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_granular.c firmware/dsp/granular.c -o $@ $(LDLIBS)

build/test-realtime: tests/test_realtime.c firmware/dsp/realtime.c firmware/dsp/realtime.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_realtime.c firmware/dsp/realtime.c -o $@

build/test-controls-screen: tests/test_controls_screen.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/screen.h firmware/pedal/controls.h firmware/dsp/realtime.h firmware/ui/pedal_view.h firmware/ui/pedal_view.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_controls_screen.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c -o $@

build/render-target: tools/render_target.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/screen.h firmware/pedal/controls.h firmware/dsp/realtime.h firmware/ui/pedal_view.h firmware/ui/pedal_view.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tools/render_target.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c -o $@ $(LDLIBS)

test: build/test-granular build/render build/test-realtime build/test-controls-screen
	./build/test-granular
	./build/test-realtime
	./build/test-controls-screen
	$(PYTHON) -m pytest tests -q
	node --test tests/test_preview.mjs

sanitize: | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_granular.c firmware/dsp/granular.c -o build/test-sanitize $(LDLIBS)
	./build/test-sanitize
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_realtime.c firmware/dsp/realtime.c -o build/test-realtime-sanitize
	./build/test-realtime-sanitize
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_controls_screen.c firmware/dsp/realtime.c firmware/pedal/controls.c firmware/ui/screen.c firmware/ui/pedal_view.c -o build/test-controls-sanitize
	./build/test-controls-sanitize

demo: build/render | artifacts
	./build/render artifacts/demo.wav artifacts/demo.json $(SCENE) 8

serve:
	$(PYTHON) -m http.server 8765 --bind 127.0.0.1

firmware:
	$(PYTHON) tools/build_firmware.py --toolchain "$(TOOLCHAIN)" --stock "$(STOCK)" --mode "$(MODE)"

target-demo: build/render-target | artifacts
	./build/render-target artifacts/target-demo.wav artifacts/target-screen.ppm
