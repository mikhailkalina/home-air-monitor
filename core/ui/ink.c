// SPDX-License-Identifier: Apache-2.0

#include "ui/ink.h"

uint8_t ink_in(const framebuffer_t *fb, uint8_t gray)
{
    if (fb->format == PIXFMT_MONO1) {
        return (uint8_t)((gray == INK_BACKGROUND) ? 0u : 1u);
    }
    return gray;
}
