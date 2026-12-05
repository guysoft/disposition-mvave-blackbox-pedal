/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_USB_AUDIO_H
#define DISPOSITION_USB_AUDIO_H

#include <stdint.h>

/* Inputs are signed 24-bit samples. Leave guitar gain unchanged when the
 * USB stream is silent; users can turn down the DAW send for headroom. */
static inline int32_t dp_usb_input(int32_t guitar, int32_t left, int32_t right)
{
    int32_t mix = guitar + (left + right) / 2;
    return mix > 8388607 ? 8388607 : mix < -8388608 ? -8388608 : mix;
}

#endif
