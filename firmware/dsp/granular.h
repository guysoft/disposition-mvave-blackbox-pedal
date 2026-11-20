/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_GRANULAR_H
#define DISPOSITION_GRANULAR_H

#include <stdint.h>

#define DP_SAMPLE_RATE 22050u
#define DP_BUFFER_FRAMES (2u * DP_SAMPLE_RATE)
#define DP_MAX_GRAINS 16u
#define DP_WAVE_BINS 96u

typedef struct {
    float position;       /* normalized source position */
    float spray_ms;
    float size_ms;
    float density;        /* grain births/second */
    float rate;           /* signed sample playback ratio */
    float scan;           /* source frames advanced per output frame */
    float mix;
} dp_params;

typedef struct {
    uint32_t id, age, duration;
    float position, rate;
    int active;
} dp_grain;

typedef struct {
    int16_t buffer[DP_BUFFER_FRAMES];
    dp_grain grains[DP_MAX_GRAINS];
    dp_params params;
    uint32_t write, valid, next_id, dropped, rng;
    double next_birth;
    int frozen;
} dp_engine;

/* All storage is caller-owned. No allocation, I/O, callbacks or UI calls.
 * Single audio-owner API; the eventual firmware must publish coherent snapshots
 * across ISR/UI boundaries rather than sharing this structure unsynchronized. */
void dp_init(dp_engine *engine);
void dp_set_params(dp_engine *engine, dp_params params);
void dp_freeze(dp_engine *engine, int frozen);
float dp_process(dp_engine *engine, float input);
float dp_grain_envelope(const dp_grain *grain);
void dp_waveform(const dp_engine *engine, float peaks[DP_WAVE_BINS]);

#endif
