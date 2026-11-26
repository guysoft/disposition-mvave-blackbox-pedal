/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_BLACKBOX_PANEL_H
#define DISPOSITION_BLACKBOX_PANEL_H
#include "fm1_adc.h"
#include "input_logic.h"

static void db_pullups(uint32_t port, uint32_t mask)
{
    FM1_PR(port, FM1_DIR) |= mask;
    FM1_PR(port, FM1_DIE) |= mask;
    FM1_PR(port, FM1_PD) &= ~mask;
    FM1_PR(port, FM1_PU) |= mask;
}

static void db_panel_init(void)
{
    fm1_p33_write(0x94u, 0); /* Same early long-press-reset disable as synth port. */
    db_pullups(FM1_PA, 15u);
    db_pullups(FM1_PH, (1u << 6) | (1u << 8) | (1u << 9));
    db_pullups(FM1_PC, 3u);
    fm1_adc_init();
}

static uint16_t db_keys(uint16_t ladder)
{
    uint32_t a = ~FM1_PR(FM1_PA, FM1_IN);
    uint32_t h = ~FM1_PR(FM1_PH, FM1_IN);
    return (uint16_t)(((a >> 1) & 1u) | ((a & 1u) << DC_FX) |
        (((h >> 9) & 1u) << DC_AMP) | (((h >> 8) & 1u) << DC_MOD) |
        (((a >> 3) & 1u) << DC_LEFT) | (((a >> 2) & 1u) << DC_RIGHT) |
        (((h >> 6) & 1u) << DC_PUSH) | ladder);
}

/* V17 button LED shift register. Bit assignments are candidates until
 * checked on the pedal; wiring is documented in the board references. */
enum { DB_LED_FX = 1u << 1, DB_LED_CAB = 1u << 6 };

static void db_led_write(uint8_t lit)
{
    const uint32_t clk = 1u << 5, latch = 1u << 6, data = 1u << 8;
    FM1_PR(FM1_PC, FM1_OUT) &= ~(clk | latch);
    for (uint32_t i = 0; i < 8; i++) {
        if (lit & (0x80u >> i)) FM1_PR(FM1_PC, FM1_OUT) &= ~data;
        else FM1_PR(FM1_PC, FM1_OUT) |= data;
        FM1_PR(FM1_PC, FM1_OUT) |= clk;
        FM1_PR(FM1_PC, FM1_OUT) &= ~clk;
    }
    FM1_PR(FM1_PC, FM1_OUT) |= latch;
}

static void db_led_init(void)
{
    const uint32_t enable = 1u << 7;
    FM1_PR(FM1_PC, FM1_OUT) |= enable;
    FM1_PR(FM1_PC, FM1_DIR) &= ~((1u << 5) | (1u << 6) | enable | (1u << 8));
    db_led_write(0);
    FM1_PR(FM1_PC, FM1_OUT) &= ~enable;
}
#endif
