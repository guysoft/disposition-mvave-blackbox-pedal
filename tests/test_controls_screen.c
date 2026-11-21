/* SPDX-License-Identifier: GPL-3.0-only */
#include "../firmware/ui/screen.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static dr_engine engine;
static uint16_t guarded[240u * 240u + 2u];
static void press(dc_state *state, uint32_t key)
{
    for (uint32_t i = 0; i < 11; i++) dc_tick(state, (uint16_t)(1u << key), 0);
    for (uint32_t i = 0; i < 11; i++) dc_tick(state, 0, 0);
}
int main(void)
{
    dr_init(&engine);
    dc_state state;
    dc_init(&state, engine.params);
    press(&state, DC_RIGHT);
    assert(state.params.frozen && !state.params.bypass);
    press(&state, DC_LEFT);
    assert(state.params.frozen && state.params.bypass);
    press(&state, DC_HOME);
    assert(state.view == 1);
    press(&state, DC_LEFT);
    assert(!state.params.bypass);
    press(&state, DC_HOME);
    assert(state.view == 0);
    press(&state, DC_DLY); assert(state.selected == DR_DELAY);
    press(&state, DC_REV); assert(state.selected == DR_REVERB);
    press(&state, DC_FX); assert(state.selected == DR_SIZE);
    dc_tick(&state, 0, 99999); assert(state.params.size_ms == 350);
    dc_tick(&state, 0, -99999); assert(state.params.size_ms == 30);
    for (uint32_t k = 0; k < DR_PARAMETERS; k++) press(&state, DC_PUSH);
    assert(state.selected == DR_SIZE);
    char text[24];
    dc_value(text, &state.params, DR_SIZE); assert(!strcmp(text, "30 MS"));
    dc_value(text, &state.params, DR_RATE_PARAM); assert(!strcmp(text, "100%"));
    /* A bouncing footswitch must not produce a freeze toggle. */
    for (uint32_t i = 0; i < 20; i++) dc_tick(&state, (uint16_t)((i % 2u) << DC_RIGHT), 0);
    assert(state.params.frozen);
    ds_view view = {0};
    guarded[0] = guarded[240u * 240u + 1u] = 0xface;
    for (uint32_t i = 0; i < DR_CAPACITY; i++) dr_process(&engine, (int16_t)(i * 19u));
    ds_snapshot(&view, &engine);
    for (uint32_t k = 0; k < DR_PARAMETERS; k++) {
        ds_draw(guarded + 1, &view, k, 0);
        assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
    }
    view.fault = 7; view.input_peak = 0x7fffff;
    ds_draw(guarded + 1, &view, DR_CLOCK, 1);
    assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
    puts("Controls/UI: debounce, mapping, toggles, bounded editing, help, pixel guards PASS");
    return 0;
}
