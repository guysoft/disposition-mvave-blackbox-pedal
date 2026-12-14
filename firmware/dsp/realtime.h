/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_REALTIME_H
#define DISPOSITION_REALTIME_H
#include <stdint.h>
#include "reverb_shift.h"

#define DR_RATE 22059u            /* codec ~44117.6 Hz / 2 */
#define DR_CODEC_RATE (2u * DR_RATE)
#define DR_SHARED_REF 16000u
#define DR_CAPACITY 32768u
#define DR_MASK (DR_CAPACITY - 1u)
#define DR_GRAINS 8u
#define DR_WAVE 128u
#define DR_PHASE_MASK 0x7fffffffu
#define DR_DELAY_MIN_MS 20
#define DR_DELAY_MAX_MS 360
#define DR_SLIP_MIN_MS 20
#define DR_SLIP_MAX_MS 360
#define DR_SLIP_MIN_PITCH (-13)
#define DR_SLIP_MAX_PITCH 12

enum { DR_SIZE, DR_DENSITY, DR_SPRAY, DR_RATE_PARAM, DR_SCAN, DR_MIX,
       DR_DELAY, DR_REVERB, DR_CLOCK, DR_PARAMETERS,
       DR_DELAY_TIME = DR_PARAMETERS, DR_DELAY_FEEDBACK, DR_SLIP_TIME, DR_SLIP_PITCH,
       DR_TAPE_LENGTH, DR_TAPE_SPEED, DR_SLICE_LENGTH, DR_LOOP_MODIFY };
enum { DR_WET_BASELINE, DR_WET_DELAY, DR_WET_SLIP, DR_WET_REVERB, DR_WET_MODES };
enum { DR_LOOP_GRAINS, DR_LOOP_TAPE, DR_LOOP_ENV, DR_LOOP_STRETCH, DR_LOOP_MODES };
enum { DR_ROUTE_INPUT, DR_ROUTE_BOTH, DR_ROUTE_LOOP, DR_ROUTES };
enum { DR_TAPE_CLOCKS = 11, DR_TAPE_CLOCK_DEFAULT = 8, DR_TAPE_SPEEDS = 8 };
extern const uint16_t dr_tape_rates[DR_TAPE_CLOCKS];
typedef struct {
    int32_t size_ms, density, spray_ms, rate_q16, scan_milli;
    int32_t mix, delay, reverb, clock_milli; /* gains Q15; clock 500/1000/2000 */
    uint32_t frozen, bypass;
    int32_t delay_ms, feedback; /* base time and feedback Q15 (32768 = unity) */
    int32_t slip_ms, slip_pitch; /* -1 is reverse unison; 0 is forward unison */
    uint32_t wet_mode;
    uint8_t loop_mode, tape_clock, tape_length, tape_speed, shared_clock, wet_off, routing;
    uint8_t slice_length;
    int8_t loop_modify;
    uint8_t overdub, miso, spread;
    uint8_t wet_frozen;
} dr_params;
typedef struct {
    uint32_t phase, age, duration, id;
    int32_t step;
} dr_grain;
typedef struct {
    int16_t memory[DR_CAPACITY], delay_line[16384], comb[4][4096];
    int16_t wet_history[DR_CAPACITY]; /* Shared among mutually exclusive Wet modes. */
    uint16_t peaks[DR_WAVE];
    dr_grain grains[DR_GRAINS];
    dr_params params;
    uint32_t write, valid, rng, serial, rejected, birth_phase, source_phase;
    uint32_t delay_write, comb_write[4], space_age;
    uint32_t wet_delay_write, delay_length, delay_next, delay_target, delay_fade, delay_filled;
    uint32_t slip_write, slip_filled, slip_next;
    uint32_t slip_start, slip_length;
    dr_grain slip_voices[2];
    int32_t comb_damp[4];
    uint32_t reverb_age, reverb_time, reverb_smear;
    int32_t reverb_low, reverb_damp[8];
    dr_reverb_shift reverb_shift;
    uint32_t reverb_hold_at, reverb_hold_start, reverb_hold_length, reverb_hold_age;
    int32_t reverb_hold_smear, reverb_hold_seam;
    int32_t wet_last, wet_transition;
    uint8_t wet_was_frozen, wet_fade;
    uint16_t tape_level, grain_level;
    uint16_t wet_level;
    uint16_t dub_level;
    int16_t dub_previous;
    uint8_t tape_rising;
    uint32_t tape_tick, tape_fresh, tape_phase, tape_span;
    uint32_t loop_cycles;
    uint32_t slice_start, slice_phase, env_envelope;
    int32_t slice_plan;
    uint32_t soft_age, soft_hop, soft_old_age, soft_head, soft_old_head;
    uint32_t stretch_mid_age, stretch_mid_overlap, stretch_mid_old_age;
    uint32_t stretch_mid_head, stretch_mid_old_head;
    uint16_t stretch_mid_level;
    uint8_t stretch_mid_started;
    int32_t tape_sum, tape_step;
    uint8_t tape_capture_clock, tape_mixed, reset_clock_input;
} dr_engine;

void dr_init(dr_engine *engine);
int dr_can_overdub(const dr_params *p);
void dr_configure(dr_engine *engine, dr_params params);
int16_t dr_process(dr_engine *engine, int16_t input);
uint32_t dr_envelope(const dr_grain *grain);
int16_t dr_sat(int32_t value);
int32_t dr_rj24(uint32_t word);
int32_t dr_gain24(int32_t sample, uint32_t gain);
uint32_t dr_master_gain(uint32_t adc);
typedef struct {
    int16_t history[7], previous, current;
    uint32_t at, phase;
    uint32_t shared_phase;
    int32_t shared_sum;
    uint16_t route_input, route_loop;
    uint8_t shared;
    uint16_t spread_level;
    uint32_t spread_phase;
} dr_audio;
typedef struct { int32_t left, right; } dr_frame;
dr_frame dr_audio_frame(dr_audio *audio, dr_engine *engine, int32_t input,
                        uint32_t gain, int granular);
int32_t dr_audio_sample(dr_audio *audio, dr_engine *engine, int32_t input,
                        uint32_t gain, int granular);
#endif
