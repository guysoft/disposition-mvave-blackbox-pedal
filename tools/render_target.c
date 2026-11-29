/* SPDX-License-Identifier: GPL-3.0-only */
/* Host listening/screen fixture using the exact fixed-point target DSP and UI. */
#include "../firmware/ui/pedal_view.h"
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static dr_engine engine;
static uint16_t pixels[240u * 240u];
static void little(FILE *file, uint32_t value, uint32_t bytes)
{
    for (uint32_t i = 0; i < bytes; i++) fputc((int)((value >> (i * 8u)) & 255u), file);
}

int main(int argc, char **argv)
{
    dc_state panel = {.selected = DR_CLOCK};
    uint32_t wet = DR_WET_BASELINE;
    int tape_preview = 0;
    if (argc == 4) {
        if (!strcmp(argv[3], "pedal")) panel.view = DC_PEDAL_VIEW;
        if (!strcmp(argv[3], "tape-panel") || !strcmp(argv[3], "tape-pulse") ||
            !strcmp(argv[3], "route-focus")) {
            panel.view = DC_PEDAL_VIEW;
            tape_preview = !strcmp(argv[3], "tape-pulse") ? 2 : 1;
            if (!strcmp(argv[3], "route-focus")) panel.panel_switch = DC_PANEL_ROUTE;
        }
        if (!strcmp(argv[3], "switches")) panel.view = DC_SWITCHES_VIEW;
        if (!strcmp(argv[3], "dips")) panel.view = DC_DIPS_VIEW;
        if (!strcmp(argv[3], "delay")) {
            panel.view = DC_PEDAL_VIEW;
            panel.selected = DR_DELAY;
            wet = DR_WET_DELAY;
        }
        if (!strcmp(argv[3], "slip") || !strcmp(argv[3], "slip-reverse")) {
            panel.view = DC_PEDAL_VIEW;
            panel.selected = DR_REVERB;
            wet = DR_WET_SLIP;
        }
    }
    if (argc != 3 && (argc != 4 || panel.view == DC_ADVANCED_VIEW)) {
        fprintf(stderr, "usage: %s audio.wav screen.ppm [pedal|tape-panel|tape-pulse|route-focus|switches|dips|delay|slip|slip-reverse]\n", argv[0]);
        return 2;
    }
    FILE *wav = fopen(argv[1], "wb");
    if (!wav) { perror(argv[1]); return 1; }
    FILE *ppm = fopen(argv[2], "wb");
    if (!ppm) { perror(argv[2]); fclose(wav); return 1; }
    const uint32_t frames = 4u * DR_RATE * 2u;
    fwrite("RIFF", 1, 4, wav); little(wav, 36u + frames * 2u, 4);
    fwrite("WAVEfmt ", 1, 8, wav); little(wav, 16, 4);
    little(wav, 1, 2); little(wav, 1, 2); little(wav, DR_RATE * 2u, 4);
    little(wav, DR_RATE * 4u, 4); little(wav, 2, 2); little(wav, 16, 2);
    fwrite("data", 1, 4, wav); little(wav, frames * 2u, 4);
    dr_init(&engine);
    if (tape_preview) {
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.loop_mode = DR_LOOP_TAPE;
        p.tape_clock = 5; /* 12K, noon */
        p.tape_speed = 4; /* half-speed forward, noon */
        p.wet_mode = DR_WET_DELAY;
        if (panel.panel_switch == DC_PANEL_ROUTE) p.routing = DR_ROUTE_BOTH;
        dr_configure(&engine, p);
    }
    if (wet != DR_WET_BASELINE) {
        dr_params p = engine.params;
        p.wet_mode = wet;
        if (wet == DR_WET_SLIP && !strcmp(argv[3], "slip-reverse")) {
            p.slip_ms = 240;
            p.slip_pitch = -1;
        }
        dr_configure(&engine, p);
    }
    dr_audio path = {0};
    for (uint32_t i = 0; i < frames; i++) {
        if (i == 2u * DR_RATE * 2u) {
            dr_params p = engine.params; p.frozen = 1; p.clock_milli = 500;
            dr_configure(&engine, p);
        }
        double time = (double)i / (DR_RATE * 2u);
        double age = fmod(time, 0.25);
        double note = (i / (DR_RATE / 2u)) % 2u ? 164.8138 : 110;
        int32_t input = i < 4u * DR_RATE ?
            (int32_t)(2000000 * sin(age * note * 6.28318530718) * exp(-age * 10)) : 0;
        int32_t out = dr_audio_sample(&path, &engine, input, 16384, 1);
        little(wav, (uint16_t)(int16_t)(out / 256), 2);
    }
    ds_view view = {0};
    ds_snapshot(&view, &engine);
    if (tape_preview) view.battery = 88; /* Simulated 87% for the panel fixtures. */
    if (tape_preview == 2) view.loop_pulse = 1; /* illustrate the transient LED frame */
    panel.params = engine.params;
    pv_draw_panel(pixels, &view, &panel, 0);
    fputs("P6\n240 240\n255\n", ppm);
    for (uint32_t i = 0; i < 240u * 240u; i++) {
        uint16_t color = (uint16_t)((pixels[i] << 8) | (pixels[i] >> 8));
        fputc((color >> 11) * 255 / 31, ppm);
        fputc(((color >> 5) & 63) * 255 / 63, ppm);
        fputc((color & 31) * 255 / 31, ppm);
    }
    int failed = ferror(wav) || ferror(ppm);
    if (fclose(wav)) failed = 1;
    if (fclose(ppm)) failed = 1;
    printf("Target DSP/UI host render; %u rejected births; no hardware measurement.\n", engine.rejected);
    return failed ? 1 : 0;
}
