/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>

void emu_init(void);
int32_t emu_sample(int32_t, uint16_t, int32_t);
int emu_tick_due(void);
void emu_snapshot(void);
const uint16_t *emu_draw(void);

int main(void)
{
    uint8_t bytes[4], pixel[2];
    emu_init();
    while (fread(bytes, 1, sizeof bytes, stdin) == sizeof bytes) {
        int32_t input = bytes[0] + (int32_t)bytes[1] * 256 - 32768;
        int32_t output = emu_sample(input * 256, bytes[2], emu_tick_due() ? (int8_t)bytes[3] : 0);
        for (unsigned i = 0; i < 4; i++) bytes[i] = (uint8_t)((uint32_t)output >> (8u * i));
        if (fwrite(bytes, 1, sizeof bytes, stdout) != sizeof bytes) return 1;
    }
    emu_snapshot();
    const uint16_t *pixels = emu_draw();
    for (unsigned i = 0; i < 240u * 240u; i++) {
        pixel[0] = (uint8_t)pixels[i];
        pixel[1] = (uint8_t)(pixels[i] >> 8);
        if (fwrite(pixel, 1, sizeof pixel, stdout) != sizeof pixel) return 1;
    }
    return ferror(stdin) || fflush(stdout) != 0;
}
