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
#endif
