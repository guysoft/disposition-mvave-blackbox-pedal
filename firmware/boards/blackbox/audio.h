/* SPDX-License-Identifier: GPL-3.0-only */
/* Full-duplex adapter derived from the Blackbox mapping in Juice-Box
 * (Joao Viana, GPL-3.0) and blackbox-fm1's TX adapter. Not hardware-tested here. */
#ifndef DISPOSITION_BLACKBOX_AUDIO_H
#define DISPOSITION_BLACKBOX_AUDIO_H
#include "fm1_gpio.h"
#define DA16(off) (*(volatile uint16_t *)(0x12e00u + (off)))
#define DA8(off) (*(volatile uint8_t *)(0x12e00u + (off)))
#define DA32(off) (*(volatile uint32_t *)(0x12e00u + (off)))
#define DA_FRAMES 128u
#define DA_WORDS (DA_FRAMES * 2u)
#define DA_SENTINEL 0x5a5a5a5au

static void da_output_pin(uint32_t pin, int on)
{
    uint32_t bit = 1u << pin;
    FM1_PR(FM1_PA, FM1_DIE) |= bit;
    if (on) FM1_PR(FM1_PA, FM1_OUT) |= bit;
    else FM1_PR(FM1_PA, FM1_OUT) &= ~bit;
    FM1_PR(FM1_PA, FM1_DIR) &= ~bit;
}

static void da_stop(void)
{
    DA16(0) &= (uint16_t)~0x800u;
    da_output_pin(9, 0);
}

static void da_start(int32_t *out, int32_t *in, void (*isr)(void))
{
    da_output_pin(9, 0);
    fm1_delay_ms(5);
    DA16(0) = DA16(4) = 0;
    DA8(8) = DA8(12) = 0;
    *(volatile uint32_t *)0x51030u = (*(volatile uint32_t *)0x51030u & ~0xc0u) | 0x40u;
    DA8(12) = 0x83u;
    for (uint32_t pin = 4; pin <= 7; pin++) da_output_pin(pin, 1);
    FM1_PR(FM1_PA, FM1_DIR) |= 1u << 8;
    FM1_PR(FM1_PA, FM1_DIE) |= 1u << 8;
    FM1_PR(FM1_PA, FM1_PD) &= ~(1u << 8);
    FM1_PR(FM1_PA, FM1_PU) |= 1u << 8;
    DA16(0) = 0x180u;
    DA16(0x20) = DA_WORDS;
    *(volatile uint32_t *)0x10014u &= 0xfffff0ffu;
    DA32(0x10) = (uint32_t)(uintptr_t)out;
    DA32(0x14) = (uint32_t)(uintptr_t)in;
    DA16(4) = 0xd5u; /* CH0 TX + CH1 RX, 24-bit right justified */
    DA8(8) = 0x0fu;
    fm1_irq_attach(FM1_IRQ_ALNK0, isr, 3);
    DA16(0) |= 0x800u;
    /* Service DMA from its first half, even while the codec settles. Caller has
     * initialized all shared state and TIMER5 before entering this function. */
    fm1_irq_enable_all();
    fm1_delay_ms(5);
    if (DA16(0) & 0x800u) da_output_pin(9, 1);
}
#endif
