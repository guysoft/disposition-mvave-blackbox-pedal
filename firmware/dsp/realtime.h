/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_REALTIME_H
#define DISPOSITION_REALTIME_H
#include <stdint.h>

#define DR_RATE 22059u            /* codec ~44117.6 Hz / 2 */
#define DR_CAPACITY 32768u
#define DR_MASK (DR_CAPACITY - 1u)
#define DR_GRAINS 8u
#define DR_WAVE 128u
#define DR_PHASE_MASK 0x7fffffffu

enum { DR_SIZE, DR_DENSITY, DR_SPRAY, DR_RATE_PARAM, DR_SCAN, DR_MIX,
       DR_DELAY, DR_REVERB, DR_CLOCK, DR_PARAMETERS };
typedef struct {
    int32_t size_ms, density, spray_ms, rate_q16, scan_milli;
    int32_t mix, delay, reverb, clock_milli; /* gains Q15; clock 500/1000/2000 */
    uint32_t frozen, bypass;
} dr_params;
typedef struct {
    uint32_t phase, age, duration, id;
    int32_t step;
} dr_grain;
typedef struct {
    int16_t memory[DR_CAPACITY], delay_line[16384], comb[4][4096];
    uint16_t peaks[DR_WAVE];
    dr_grain grains[DR_GRAINS];
    dr_params params;
    uint32_t write, valid, rng, serial, rejected, birth_phase, source_phase;
    uint32_t delay_write, comb_write[4];
    int32_t comb_damp[4];
    uint32_t prev_frozen, fade_remain;
    int16_t fade_anchor, last_out;
} dr_engine;

void dr_init(dr_engine *engine);
void dr_configure(dr_engine *engine, dr_params params);
int16_t dr_process(dr_engine *engine, int16_t input);
uint32_t dr_envelope(const dr_grain *grain);
int16_t dr_sat(int32_t value);
int32_t dr_rj24(uint32_t word);
int32_t dr_gain24(int32_t sample, uint32_t gain);
typedef struct {
    int16_t history[7], previous, current;
    uint32_t at, phase;
} dr_audio;
int32_t dr_audio_sample(dr_audio *audio, dr_engine *engine, int32_t input,
                        uint32_t gain, int granular);
#endif
