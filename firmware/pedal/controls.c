/* SPDX-License-Identifier: GPL-3.0-only */
#include "controls.h"

static int32_t dc_clamp(int32_t value, int32_t low, int32_t high)
{
    return value < low ? low : value > high ? high : value;
}

const uint8_t dc_panel_knobs[DC_PANEL_KNOBS] = {DR_DELAY, DR_MIX, DR_SIZE, DR_REVERB, DR_CLOCK, DR_SPRAY};
static const uint8_t dc_wet_modes[] = {DR_WET_REVERB, DR_WET_DELAY, DR_WET_SLIP};
static const uint8_t dc_loop_modes[] = {DR_LOOP_ENV, DR_LOOP_STRETCH, DR_LOOP_TAPE};
uint32_t dc_loop_index(uint32_t mode)
{
    return mode == DR_LOOP_ENV ? 0u : mode == DR_LOOP_STRETCH ? 1u : 2u;
}
uint32_t dc_wet_index(uint32_t mode)
{
    return mode == DR_WET_DELAY || mode == DR_WET_SLIP ? mode : 0;
}

void dc_init(dc_state *state, dr_params params)
{
    *state = (dc_state){.params = params};
}

uint32_t dc_parameter(const dr_params *p, uint32_t slot)
{
    if (p->loop_mode == DR_LOOP_TAPE) {
        if (slot == DR_SIZE) return DR_TAPE_LENGTH;
        if (slot == DR_SPRAY || slot == DR_RATE_PARAM) return DR_TAPE_SPEED;
    }
    if (p->loop_mode == DR_LOOP_ENV || p->loop_mode == DR_LOOP_STRETCH) {
        if (slot == DR_SIZE) return DR_SLICE_LENGTH;
        if (slot == DR_SPRAY || slot == DR_RATE_PARAM) return DR_LOOP_MODIFY;
    }
    if (p->wet_mode == DR_WET_DELAY) {
        if (slot == DR_DELAY) return DR_DELAY_TIME;
        if (slot == DR_REVERB) return DR_DELAY_FEEDBACK;
    }
    if (p->wet_mode == DR_WET_SLIP) {
        if (slot == DR_DELAY) return DR_SLIP_TIME;
        if (slot == DR_REVERB) return DR_SLIP_PITCH;
    }
    return slot;
}

static void dc_adjust(dc_state *s, int32_t step)
{
    dr_params *p = &s->params;
    step = dc_clamp(step, -64, 64);
    switch (dc_parameter(p, s->selected)) {
    case DR_SIZE: p->size_ms = dc_clamp(p->size_ms + step * 5, 15, 350); break;
    case DR_DENSITY: p->density = dc_clamp(p->density + step, 1, 60); break;
    case DR_SPRAY: p->spray_ms = dc_clamp(p->spray_ms + step * 10, 0, 500); break;
    case DR_RATE_PARAM: p->rate_q16 = dc_clamp(p->rate_q16 + step * 4096, -131072, 131072); break;
    case DR_SCAN: p->scan_milli = dc_clamp(p->scan_milli + step * 25, -1000, 1000); break;
    case DR_MIX: p->mix = dc_clamp(p->mix + step * 1024, 0, 32767); break;
    case DR_DELAY: p->delay = dc_clamp(p->delay + step * 1024, 0, 24576); break;
    case DR_REVERB: p->reverb = dc_clamp(p->reverb + step * 1024, 0, 24576); break;
    case DR_DELAY_TIME:
        p->delay_ms = dc_clamp(p->delay_ms + step * 10, DR_DELAY_MIN_MS, DR_DELAY_MAX_MS);
        break;
    case DR_DELAY_FEEDBACK: p->feedback = dc_clamp(p->feedback + step * 1024, 0, 32768); break;
    case DR_SLIP_TIME:
        p->slip_ms = dc_clamp(p->slip_ms + step * 10, DR_SLIP_MIN_MS, DR_SLIP_MAX_MS);
        break;
    case DR_SLIP_PITCH:
        p->slip_pitch = dc_clamp(p->slip_pitch + step, DR_SLIP_MIN_PITCH, DR_SLIP_MAX_PITCH);
        break;
    case DR_TAPE_LENGTH: p->tape_length = dc_clamp(p->tape_length + step * 5, 1, 100); break;
    case DR_TAPE_SPEED: p->tape_speed = dc_clamp(p->tape_speed + step, 0, DR_TAPE_SPEEDS - 1); break;
    case DR_SLICE_LENGTH: p->slice_length = dc_clamp(p->slice_length + step * 2, 1, 100); break;
    case DR_LOOP_MODIFY: p->loop_modify = dc_clamp(p->loop_modify + step, -16, 16); break;
    case DR_CLOCK:
        if (p->shared_clock || p->loop_mode == DR_LOOP_TAPE) {
            p->tape_clock = dc_clamp(p->tape_clock + step, 0, DR_TAPE_CLOCKS - 1);
            break;
        }
        if (step > 0) p->clock_milli = p->clock_milli == 500 ? 1000 : 2000;
        if (step < 0) p->clock_milli = p->clock_milli == 2000 ? 1000 : 500;
        break;
    default: break;
    }
}

static void dc_panel_move(dc_state *s, int direction)
{
    /* Knob indices are in hardware shortcut order, not traversal order. */
    static const uint8_t order[DC_PANEL_ITEMS] = {0, 3, 1, 4, 2, 5,
                                                  DC_PANEL_WET, DC_PANEL_ROUTE, DC_PANEL_LOOP};
    for (int i = 0; i < DC_PANEL_ITEMS; i++) {
        uint32_t k = order[i];
        if (s->panel_switch ? s->panel_switch != k :
            k >= DC_PANEL_KNOBS || dc_panel_knobs[k] != s->selected) continue;
        uint32_t next = order[(i + direction + DC_PANEL_ITEMS) % DC_PANEL_ITEMS];
        s->panel_switch = next >= DC_PANEL_KNOBS ? (uint8_t)next : 0;
        if (!s->panel_switch) s->selected = dc_panel_knobs[next];
        return;
    }
    s->selected = dc_panel_knobs[0];
}

void dc_set_wet_mode(dc_state *s, uint32_t mode)
{
    if (s->params.wet_mode != mode) s->params.wet_frozen = 0;
    s->params.wet_mode = mode;
}

int dc_tick(dc_state *s, uint16_t raw, int32_t encoder)
{
    uint16_t old = s->stable;
    for (uint32_t k = 0; k < DC_KEYS; k++) {
        uint16_t bit = (uint16_t)(1u << k);
        if ((raw & bit) != (s->candidate & bit)) {
            s->candidate ^= bit;
            s->debounce[k] = 0;
        } else if (s->debounce[k] < 10u && ++s->debounce[k] == 10u) {
            s->stable = (uint16_t)((s->stable & ~bit) | (raw & bit));
        }
    }
    uint16_t pressed = (uint16_t)(s->stable & ~old);
    const uint16_t left = 1u << DC_LEFT;
    if (s->confirm_ms) {
        /* Consume both the press and its eventual release. Only a fresh,
         * unambiguous LEFT press can discard the loop. */
        s->right_hold = DC_DUB_HOLD;
        s->left_hold = DC_WET_HOLD;
        s->panel_hold = 0;
        int thaw = !(s->stable & left) && !s->latch && s->params.wet_frozen;
        if (thaw) s->params.wet_frozen = 0;
        if (!pressed && !encoder) return --s->confirm_ms == 0 || thaw;
        s->confirm_ms = 0;
        if (pressed == left && s->stable == left &&
            (raw & ((1u << DC_KEYS) - 1u)) == left && !encoder) {
            s->params.frozen = s->params.overdub = 0;
            s->loop_layered = s->overdub_latched = 0;
        }
        return 1;
    }
    const uint16_t right = 1u << DC_RIGHT;
    int tapped = 0, held = 0;
    if (pressed & right) s->right_hold = 0;
    if (s->stable & right) {
        if (s->right_hold < DC_DUB_HOLD) held = ++s->right_hold == DC_DUB_HOLD;
    } else if ((old & right) && s->right_hold < DC_TAP_MAX) {
        /* Only a quick tap toggles the loop. A hold released between
         * DC_TAP_MAX and DC_DUB_HOLD is an aborted overdub gesture and
         * is ignored, so a missed overdub can never release the loop. */
        if (s->params.frozen && s->loop_layered) {
            s->confirm_ms = DC_CONFIRM_MS;
            return 1;
        }
        s->params.frozen ^= 1u;
        tapped = 1;
    }
    int wet_changed = 0;
    if (s->passthrough) {
        if (pressed & left) s->params.bypass ^= 1u;
    } else if (s->stable & left) {
        if (pressed & left) s->left_hold = 0;
        if (s->left_hold < DC_WET_HOLD && ++s->left_hold == DC_WET_HOLD &&
            !s->params.wet_off && !s->params.bypass && s->params.wet_mode != DR_WET_BASELINE) {
            s->params.wet_frozen = s->latch ? !s->params.wet_frozen : 1u;
            wet_changed = 1;
        }
    } else if (old & left) {
        if (s->left_hold < DC_TAP_MAX) {
            s->params.wet_off ^= 1u;
            s->params.wet_frozen = 0;
            wet_changed = 1;
        } else if (!s->latch && s->params.wet_frozen) {
            s->params.wet_frozen = 0;
            wet_changed = 1;
        }
    }
    int eligible = !s->passthrough && dr_can_overdub(&s->params);
    /* Overdub stays latched until the footswitch is held again; only
     * turning LATCH off or releasing the loop clears it. Ineligible
     * transits (Env, Legacy) pause it instead of dropping the latch. */
    if (!s->latch || !s->params.frozen) s->overdub_latched = 0;
    else if (held) s->overdub_latched ^= 1u;
    uint8_t dub = eligible && (s->latch ? s->overdub_latched :
                  (s->stable & right) ? s->right_hold == DC_DUB_HOLD : (raw & DC_VIRTUAL_DUB) != 0);
    int changed = wet_changed || tapped || dub != s->params.overdub;
    s->params.overdub = dub;
    if (dub) s->loop_layered = 1;
    if (pressed & (1u << DC_HOME)) {
        s->panel_hold = 0;
        if (s->wet_picker || s->route_picker || s->loop_picker) {
            s->wet_picker = s->loop_picker = 0;
            s->route_picker = 0;
            return 1;
        }
        s->panel_switch = 0;
        uint8_t previous = s->view;
        s->view = (uint8_t)((s->view + 1u) % DC_VIEWS);
        if (previous >= DC_SWITCHES_VIEW || s->view >= DC_SWITCHES_VIEW) return 1;
    }
    if (s->view == DC_DIPS_VIEW) {
        if (s->passthrough) return pressed != 0 || changed;
        if (pressed & (1u << DC_PUSH)) {
            switch (s->dip_row) {
            case DC_DIP_LATCH:
                s->latch ^= 1u;
                s->overdub_latched = s->params.overdub = 0;
                s->params.wet_frozen = 0;
                break;
            case DC_DIP_MISO: s->params.miso ^= 1u; break;
            case DC_DIP_SPREAD: s->params.spread ^= 1u; break;
            }
        } else if (encoder && !(s->stable & ((1u << DC_HOME) | (1u << DC_PUSH)))) {
            int32_t row = dc_clamp(s->dip_row + dc_clamp(encoder, -DC_DIP_ROWS, DC_DIP_ROWS),
                                   0, DC_DIP_ROWS - 1);
            if (row != s->dip_row) {
                s->dip_row = (uint8_t)row;
                return 1;
            }
        }
        return pressed != 0 || changed;
    }
    if (s->view == DC_SWITCHES_VIEW) {
        uint8_t *row = &s->switch_row;
        int32_t last = DC_SWITCH_ROWS - 1;
        if (pressed & (1u << DC_PUSH)) {
            if (s->wet_picker) {
                dc_set_wet_mode(s, s->params.shared_clock ? dc_wet_modes[s->wet_choice] : s->wet_choice);
                s->wet_picker = 0;
            } else if (s->route_picker) {
                s->params.routing = s->route_choice;
                s->route_picker = 0;
            } else if (s->loop_picker) {
                if (s->params.shared_clock) s->params.loop_mode = dc_loop_modes[s->loop_choice];
                else if (!s->params.frozen) s->params.loop_mode = s->loop_choice;
                s->loop_picker = 0;
            } else if (*row == DC_WET_ROW && !s->passthrough) {
                s->wet_choice = (uint8_t)dc_wet_index(s->params.wet_mode);
                s->wet_picker = 1;
            } else if (*row == DC_ROUTE_ROW && !s->passthrough &&
                       s->params.shared_clock && s->params.loop_mode != DR_LOOP_GRAINS) {
                s->route_choice = s->params.routing;
                s->route_picker = 1;
            } else if (*row == DC_LOOP_ROW && !s->passthrough &&
                       (s->params.shared_clock || !s->params.frozen)) {
                s->loop_choice = s->params.shared_clock ? dc_loop_index(s->params.loop_mode) : s->params.loop_mode;
                s->loop_picker = 1;
            }
            return 1;
        }
        if (encoder && !(s->stable & ((1u << DC_HOME) | (1u << DC_PUSH)))) {
            uint8_t *cursor = s->wet_picker ? &s->wet_choice : s->loop_picker ? &s->loop_choice :
                              s->route_picker ? &s->route_choice : row;
            int32_t limit = s->wet_picker ? 2 : s->loop_picker ? (s->params.shared_clock ? 2 : 1) :
                            s->route_picker ? DR_ROUTES - 1 : last;
            uint8_t next = (uint8_t)dc_clamp(*cursor + dc_clamp(encoder, -limit, limit), 0, limit);
            if (next == *cursor) return pressed != 0 || changed;
            *cursor = next;
            return 1;
        }
        /* Menu steps must not reach dc_adjust. */
        return pressed != 0 || changed;
    }
    if (s->view == DC_ADVANCED_VIEW && s->params.shared_clock &&
        s->params.loop_mode != DR_LOOP_GRAINS) {
        for (uint32_t k = DC_FX; k <= DC_CAB; k++)
            if (pressed & (1u << k)) s->selected = dc_panel_knobs[k - DC_FX];
        if (pressed & (1u << DC_PUSH)) {
            uint32_t i = 0;
            while (i < DC_PANEL_KNOBS && dc_panel_knobs[i] != s->selected) i++;
            s->selected = dc_panel_knobs[i < DC_PANEL_KNOBS ? (i + 1u) % DC_PANEL_KNOBS : 0];
        }
    } else if (s->view == DC_PEDAL_VIEW) {
        for (uint32_t k = DC_FX; k <= DC_CAB; k++) {
            if (pressed & (1u << k)) {
                s->selected = dc_panel_knobs[k - DC_FX];
                s->panel_switch = 0;
                s->panel_hold = 0;
            }
        }
        const uint16_t push = 1u << DC_PUSH;
        if (pressed & push) s->panel_hold = 1;
        if (s->stable & push) {
            if (s->panel_hold && s->panel_hold < DC_PANEL_HOLD &&
                ++s->panel_hold == DC_PANEL_HOLD) dc_panel_move(s, -1);
            return 1;
        }
        if (old & push) {
            uint32_t held = s->panel_hold;
            s->panel_hold = 0;
            if (held && held < DC_PANEL_HOLD) dc_panel_move(s, 1);
            return 1;
        }
        if (raw & push) return pressed != 0 || changed;
        if (s->panel_switch) {
            uint32_t cursor = s->panel_switch;
            encoder = dc_clamp(encoder, -DC_PANEL_ITEMS, DC_PANEL_ITEMS);
            if (!s->passthrough && encoder) {
                if (cursor == DC_PANEL_WET) {
                    uint32_t choice = (uint32_t)dc_clamp((int32_t)dc_wet_index(s->params.wet_mode) + encoder, 0, 2);
                    dc_set_wet_mode(s, s->params.shared_clock ? dc_wet_modes[choice] : choice);
                } else if (cursor == DC_PANEL_ROUTE && s->params.shared_clock && s->params.loop_mode != DR_LOOP_GRAINS) {
                    s->params.routing = (uint8_t)dc_clamp(s->params.routing + encoder, 0, DR_ROUTES - 1);
                } else if (cursor == DC_PANEL_LOOP) {
                    if (s->params.shared_clock) {
                        int32_t choice = dc_clamp((int32_t)dc_loop_index(s->params.loop_mode) + encoder, 0, 2);
                        s->params.loop_mode = dc_loop_modes[choice];
                    } else if (!s->params.frozen) {
                        s->params.loop_mode = (uint8_t)dc_clamp(s->params.loop_mode + encoder, 0, 1);
                    }
                }
            }
            return pressed != 0 || encoder != 0 || changed;
        }
    } else {
        static const uint8_t select[6] = {DR_SIZE, DR_DENSITY, DR_SPRAY, DR_DELAY, DR_REVERB, DR_MIX};
        for (uint32_t k = DC_FX; k <= DC_CAB; k++)
            if (pressed & (1u << k)) s->selected = select[k - DC_FX];
        if (pressed & (1u << DC_PUSH)) s->selected = (uint8_t)((s->selected + 1u) % DR_PARAMETERS);
    }
    if (encoder) dc_adjust(s, encoder);
    return pressed != 0 || encoder != 0 || changed;
}

const char *dc_name(uint32_t parameter)
{
    static const char *const names[] = {"SIZE", "DENSITY", "SPRAY", "RATE", "SCAN",
                                        "MIX", "DELAY", "REVERB", "CLOCK", "TIME", "FEEDBACK",
                                        "TIME", "PITCH", "LENGTH", "SPEED", "LENGTH", "MODIFY"};
    return parameter < sizeof(names) / sizeof(names[0]) ? names[parameter] : "?";
}

const char *dc_help(const dr_params *params, uint32_t parameter)
{
    if (parameter == DR_MIX && params->wet_mode == DR_WET_REVERB)
        return "NOON: DRY AND WET AT UNITY";
    if (parameter == DR_MIX && params->loop_mode != DR_LOOP_GRAINS)
        return "CLEAN INPUT VS LOOP AND WET";
    if (params->wet_mode == DR_WET_REVERB) {
        if (parameter == DR_DELAY) return "REVERB SIZE AND DECAY";
        if (parameter == DR_REVERB) return "TAPS TO WASH / HAZE NEAR MAX";
    }
    if (parameter == DR_CLOCK && params->shared_clock)
        return params->frozen ? "RETIME CAPTURE AND WET FX" : "NEW RATE STARTS NEW CAPTURE";
    if (parameter == DR_SLICE_LENGTH) return "FRACTION OF CAPTURE PER SLICE";
    if (parameter == DR_LOOP_MODIFY)
        return params->loop_mode == DR_LOOP_ENV ? "INPUT SENSITIVITY" : "SCAN / NOON REPEATS SLICE";
    static const char *const help[] = {
        "LENGTH OF EACH FRAGMENT", "NEW FRAGMENTS PER SECOND",
        "SCATTER SOURCE POSITIONS", "GRAIN SPEED AND PITCH",
        "MOVE THROUGH THE MEMORY", "LIVE INPUT VS GRAINS",
        "AMOUNT OF SPACED ECHOES", "AMOUNT OF AMBIENT TAIL",
        "SHIFT GRAINS AND SPACE", "ECHO SPACING AT CURRENT CLOCK", "AMOUNT FED BACK INTO DELAY",
        "SNIPPET LENGTH AT THIS CLOCK", "SEMITONES AND DIRECTION",
        "FRACTION OF CAPTURE TO LOOP", "DIRECTION AND TAPE SPEED",
    };
    return parameter < sizeof(help) / sizeof(help[0]) ? help[parameter] : "";
}

static void dc_number(char out[24], int32_t value, const char *unit)
{
    char digits[12];
    uint32_t n = 0, at = 0, u = (uint32_t)(value < 0 ? -value : value);
    do { digits[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    if (value < 0) out[at++] = '-';
    while (n) out[at++] = digits[--n];
    for (uint32_t k = 0; unit[k] && at < 23u; k++) out[at++] = unit[k];
    out[at] = 0;
}

void dc_value(char out[24], const dr_params *p, uint32_t parameter)
{
    switch (parameter) {
    case DR_SIZE: dc_number(out, p->size_ms, " MS"); break;
    case DR_DENSITY: dc_number(out, p->density, " /S"); break;
    case DR_SPRAY: dc_number(out, p->spray_ms, " MS"); break;
    case DR_RATE_PARAM: dc_number(out, p->rate_q16 * 100 / 65536, "%"); break;
    case DR_SCAN: dc_number(out, p->scan_milli / 10, "%"); break;
    case DR_MIX:
        dc_number(out, (p->mix * 100 + (p->wet_mode == DR_WET_REVERB ? 16383 : 0)) / 32767, "%");
        break;
    case DR_DELAY: dc_number(out, p->delay * 100 / (p->wet_mode == DR_WET_REVERB ? 24576 : 32767), "%"); break;
    case DR_REVERB: dc_number(out, p->reverb * 100 / (p->wet_mode == DR_WET_REVERB ? 24576 : 32767), "%"); break;
    case DR_CLOCK:
        if (p->shared_clock || p->loop_mode == DR_LOOP_TAPE)
            dc_number(out, dr_tape_rates[p->tape_clock] / 500, "K CLK");
        else dc_number(out, p->clock_milli / 10, "%");
        break;
    case DR_TAPE_LENGTH: dc_number(out, p->tape_length, "%"); break;
    case DR_SLICE_LENGTH: dc_number(out, p->slice_length, "%"); break;
    case DR_LOOP_MODIFY:
        dc_number(out, p->loop_mode == DR_LOOP_ENV ? (p->loop_modify + 16) * 100 / 32 :
                  p->loop_modify * 100 / 16, "%");
        break;
    case DR_TAPE_SPEED: {
        static const char *const speeds[] = {"4X REV", "2X REV", "1X REV", ".5X REV",
                                              ".5X FWD", "1X FWD", "2X FWD", "4X FWD"};
        const char *text = speeds[p->tape_speed];
        while ((*out++ = *text++)) {}
        break;
    }
    case DR_DELAY_TIME: dc_number(out, p->shared_clock ?
        p->delay_ms * (int32_t)DR_SHARED_REF / dr_tape_rates[p->tape_clock] :
        p->delay_ms * 1000 / p->clock_milli, " MS"); break;
    case DR_DELAY_FEEDBACK: dc_number(out, p->feedback * 100 / 32768, "%"); break;
    case DR_SLIP_TIME: dc_number(out, p->shared_clock ?
        p->slip_ms * (int32_t)DR_SHARED_REF / dr_tape_rates[p->tape_clock] :
        p->slip_ms * 1000 / p->clock_milli, " MS"); break;
    case DR_SLIP_PITCH:
        if (p->slip_pitch < 0) dc_number(out, -p->slip_pitch - 1, " ST REV");
        else dc_number(out, p->slip_pitch, " ST FWD");
        break;
    default: out[0] = 0; break;
    }
}

void dc_tape_window(char out[24], uint32_t samples, uint32_t clock)
{
    uint32_t rate = dr_tape_rates[clock];
    uint32_t cs = (samples * 100u + rate / 2u) / rate;
    uint32_t whole = cs / 100u;
    if (whole >= 10u) *out++ = (char)('0' + whole / 10u);
    *out++ = (char)('0' + whole % 10u);
    *out++ = '.';
    *out++ = (char)('0' + cs / 10u % 10u);
    *out++ = (char)('0' + cs % 10u);
    *out++ = 'S';
    *out = 0;
}

void dc_tape_ratio(char out[24], uint32_t clock, uint32_t captured)
{
    dc_number(out, (int32_t)(dr_tape_rates[clock] * 100u / dr_tape_rates[captured]), "% CLK");
}
