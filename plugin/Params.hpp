/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_PARAMS_H
#define DISPOSITION_PARAMS_H
#include <stdint.h>
extern "C" {
#include "firmware/dsp/realtime.h"
}

enum ParamIndex {
    P_SIZE_MS, P_DENSITY, P_SPRAY_MS, P_RATE, P_SCAN, P_MIX, P_DELAY, P_REVERB,
    P_CLOCK_MS, P_FROZEN, P_BYPASS, P_DELAY_MS, P_FEEDBACK, P_SLIP_MS, P_SLIP_PITCH,
    P_WET_MODE, P_LOOP_MODE, P_TAPE_CLOCK, P_TAPE_LENGTH, P_TAPE_SPEED,
    P_SHARED_CLOCK, P_WET_OFF, P_ROUTING, P_SLICE_LENGTH, P_LOOP_MODIFY,
    P_OVERDUB, P_MISO, P_SPREAD, P_WET_FREEZE, P_COUNT
};

struct ParamSpec {
    const char* name;
    const char* symbol;
    float def, min, max;
    bool integer;
};

/* Defaults match the browser and pedal granular startup (shared clock,
 * Reverb wet mode, Tape loop mode) with the remaining engine defaults. */
inline ParamSpec paramSpec(uint32_t index)
{
    static const ParamSpec specs[P_COUNT] = {
        {"Size", "size_ms", 160, 15, 350, true},
        {"Density", "density", 35, 1, 60, true},
        {"Spray", "spray_ms", 50, 0, 500, true},
        {"Rate", "rate", 65536, -131072, 131072, true},
        {"Scan", "scan", 80, -1000, 1000, true},
        {"Mix", "mix", 20000, 0, 32767, true},
        {"Echo", "delay", 8000, 0, 24576, true},
        {"Verb", "reverb", 9000, 0, 24576, true},
        {"Clock", "clock_ms", 1000, 500, 2000, false},
        {"Freeze", "frozen", 0, 0, 1, true},
        {"Bypass", "bypass", 0, 0, 1, true},
        {"Echo Time", "delay_ms", 180, DR_DELAY_MIN_MS, DR_DELAY_MAX_MS, true},
        {"Feedback", "feedback", 18000, 0, 32768, true},
        {"Slip Time", "slip_ms", 80, DR_SLIP_MIN_MS, DR_SLIP_MAX_MS, true},
        {"Slip Pitch", "slip_pitch", 7, DR_SLIP_MIN_PITCH, DR_SLIP_MAX_PITCH, true},
        {"Wet Mode", "wet_mode", DR_WET_REVERB, 0, DR_WET_MODES - 1, true},
        {"Loop Mode", "loop_mode", DR_LOOP_TAPE, 0, DR_LOOP_MODES - 1, true},
        {"Tape Clock", "tape_clock", DR_TAPE_CLOCK_DEFAULT, 0, DR_TAPE_CLOCKS - 1, true},
        {"Tape Length", "tape_length", 100, 1, 100, true},
        {"Tape Speed", "tape_speed", 5, 0, DR_TAPE_SPEEDS - 1, true},
        {"Shared Clock", "shared_clock", 1, 0, 1, true},
        {"Wet Off", "wet_off", 0, 0, 1, true},
        {"Routing", "routing", DR_ROUTE_INPUT, 0, DR_ROUTES - 1, true},
        {"Slice Length", "slice_length", 12, 1, 100, true},
        {"Modify", "loop_modify", 0, -16, 16, true},
        {"Overdub", "overdub", 0, 0, 1, true},
        {"MISO", "miso", 0, 0, 1, true},
        {"Spread", "spread", 0, 0, 1, true},
        {"Wet Freeze", "wet_frozen", 0, 0, 1, true},
    };
    return specs[index < P_COUNT ? index : 0];
}

inline dr_params defaultParams()
{
    dr_params p = {};
    for (uint32_t i = 0; i < P_COUNT; i++) {
        const ParamSpec s = paramSpec(i);
        switch (i) {
        case P_SIZE_MS: p.size_ms = (int32_t)s.def; break;
        case P_DENSITY: p.density = (int32_t)s.def; break;
        case P_SPRAY_MS: p.spray_ms = (int32_t)s.def; break;
        case P_RATE: p.rate_q16 = (int32_t)s.def; break;
        case P_SCAN: p.scan_milli = (int32_t)s.def; break;
        case P_MIX: p.mix = (int32_t)s.def; break;
        case P_DELAY: p.delay = (int32_t)s.def; break;
        case P_REVERB: p.reverb = (int32_t)s.def; break;
        case P_CLOCK_MS: p.clock_milli = (int32_t)s.def; break;
        case P_FROZEN: p.frozen = (uint32_t)s.def; break;
        case P_BYPASS: p.bypass = (uint32_t)s.def; break;
        case P_DELAY_MS: p.delay_ms = (int32_t)s.def; break;
        case P_FEEDBACK: p.feedback = (int32_t)s.def; break;
        case P_SLIP_MS: p.slip_ms = (int32_t)s.def; break;
        case P_SLIP_PITCH: p.slip_pitch = (int32_t)s.def; break;
        case P_WET_MODE: p.wet_mode = (uint32_t)s.def; break;
        case P_LOOP_MODE: p.loop_mode = (uint8_t)s.def; break;
        case P_TAPE_CLOCK: p.tape_clock = (uint8_t)s.def; break;
        case P_TAPE_LENGTH: p.tape_length = (uint8_t)s.def; break;
        case P_TAPE_SPEED: p.tape_speed = (uint8_t)s.def; break;
        case P_SHARED_CLOCK: p.shared_clock = (uint8_t)s.def; break;
        case P_WET_OFF: p.wet_off = (uint8_t)s.def; break;
        case P_ROUTING: p.routing = (uint8_t)s.def; break;
        case P_SLICE_LENGTH: p.slice_length = (uint8_t)s.def; break;
        case P_LOOP_MODIFY: p.loop_modify = (int8_t)s.def; break;
        case P_OVERDUB: p.overdub = (uint8_t)s.def; break;
        case P_MISO: p.miso = (uint8_t)s.def; break;
        case P_SPREAD: p.spread = (uint8_t)s.def; break;
        case P_WET_FREEZE: p.wet_frozen = (uint8_t)s.def; break;
        default: break;
        }
    }
    return p;
}

inline int paramIndexForDr(uint32_t drParam)
{
    switch (drParam) {
    case DR_SIZE: return P_SIZE_MS;
    case DR_DENSITY: return P_DENSITY;
    case DR_SPRAY: return P_SPRAY_MS;
    case DR_RATE_PARAM: return P_RATE;
    case DR_SCAN: return P_SCAN;
    case DR_MIX: return P_MIX;
    case DR_DELAY: return P_DELAY;
    case DR_REVERB: return P_REVERB;
    case DR_CLOCK: return P_CLOCK_MS;
    case DR_DELAY_TIME: return P_DELAY_MS;
    case DR_DELAY_FEEDBACK: return P_FEEDBACK;
    case DR_SLIP_TIME: return P_SLIP_MS;
    case DR_SLIP_PITCH: return P_SLIP_PITCH;
    case DR_TAPE_LENGTH: return P_TAPE_LENGTH;
    case DR_TAPE_SPEED: return P_TAPE_SPEED;
    case DR_SLICE_LENGTH: return P_SLICE_LENGTH;
    case DR_LOOP_MODIFY: return P_LOOP_MODIFY;
    default: return 0;
    }
}

inline float paramFromDr(const dr_params& p, uint32_t index)
{
    switch (index) {
    case P_SIZE_MS: return (float)p.size_ms;
    case P_DENSITY: return (float)p.density;
    case P_SPRAY_MS: return (float)p.spray_ms;
    case P_RATE: return (float)p.rate_q16;
    case P_SCAN: return (float)p.scan_milli;
    case P_MIX: return (float)p.mix;
    case P_DELAY: return (float)p.delay;
    case P_REVERB: return (float)p.reverb;
    case P_CLOCK_MS: return (float)p.clock_milli;
    case P_FROZEN: return (float)p.frozen;
    case P_BYPASS: return (float)p.bypass;
    case P_DELAY_MS: return (float)p.delay_ms;
    case P_FEEDBACK: return (float)p.feedback;
    case P_SLIP_MS: return (float)p.slip_ms;
    case P_SLIP_PITCH: return (float)p.slip_pitch;
    case P_WET_MODE: return (float)p.wet_mode;
    case P_LOOP_MODE: return (float)p.loop_mode;
    case P_TAPE_CLOCK: return (float)p.tape_clock;
    case P_TAPE_LENGTH: return (float)p.tape_length;
    case P_TAPE_SPEED: return (float)p.tape_speed;
    case P_SHARED_CLOCK: return (float)p.shared_clock;
    case P_WET_OFF: return (float)p.wet_off;
    case P_ROUTING: return (float)p.routing;
    case P_SLICE_LENGTH: return (float)p.slice_length;
    case P_LOOP_MODIFY: return (float)p.loop_modify;
    case P_OVERDUB: return (float)p.overdub;
    case P_MISO: return (float)p.miso;
    case P_SPREAD: return (float)p.spread;
    case P_WET_FREEZE: return (float)p.wet_frozen;
    default: return 0.0f;
    }
}

inline void paramToDr(dr_params& p, uint32_t index, float v)
{
    const ParamSpec s = paramSpec(index);
    if (v < s.min) v = s.min;
    if (v > s.max) v = s.max;
    if (s.integer) v = (float)(int32_t)(v + (v < 0 ? -0.5f : 0.5f));
    switch (index) {
    case P_SIZE_MS: p.size_ms = (int32_t)v; break;
    case P_DENSITY: p.density = (int32_t)v; break;
    case P_SPRAY_MS: p.spray_ms = (int32_t)v; break;
    case P_RATE: p.rate_q16 = (int32_t)v; break;
    case P_SCAN: p.scan_milli = (int32_t)v; break;
    case P_MIX: p.mix = (int32_t)v; break;
    case P_DELAY: p.delay = (int32_t)v; break;
    case P_REVERB: p.reverb = (int32_t)v; break;
    case P_CLOCK_MS: p.clock_milli = (int32_t)v; break;
    case P_FROZEN: p.frozen = v >= 0.5f ? 1 : 0; break;
    case P_BYPASS: p.bypass = v >= 0.5f ? 1 : 0; break;
    case P_DELAY_MS: p.delay_ms = (int32_t)v; break;
    case P_FEEDBACK: p.feedback = (int32_t)v; break;
    case P_SLIP_MS: p.slip_ms = (int32_t)v; break;
    case P_SLIP_PITCH: p.slip_pitch = (int32_t)v; break;
    case P_WET_MODE: p.wet_mode = (uint32_t)v; break;
    case P_LOOP_MODE: p.loop_mode = (uint8_t)v; break;
    case P_TAPE_CLOCK: p.tape_clock = (uint8_t)v; break;
    case P_TAPE_LENGTH: p.tape_length = (uint8_t)v; break;
    case P_TAPE_SPEED: p.tape_speed = (uint8_t)v; break;
    case P_SHARED_CLOCK: p.shared_clock = v >= 0.5f ? 1 : 0; break;
    case P_WET_OFF: p.wet_off = v >= 0.5f ? 1 : 0; break;
    case P_ROUTING: p.routing = (uint8_t)v; break;
    case P_SLICE_LENGTH: p.slice_length = (uint8_t)v; break;
    case P_LOOP_MODIFY: p.loop_modify = (int8_t)v; break;
    case P_OVERDUB: p.overdub = v >= 0.5f ? 1 : 0; break;
    case P_MISO: p.miso = v >= 0.5f ? 1 : 0; break;
    case P_SPREAD: p.spread = v >= 0.5f ? 1 : 0; break;
    case P_WET_FREEZE: p.wet_frozen = v >= 0.5f ? 1 : 0; break;
    default: break;
    }
}

#endif
