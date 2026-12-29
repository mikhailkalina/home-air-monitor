// SPDX-License-Identifier: Apache-2.0

#include "ui/icon.h"

#include "ui/gfx.h"
#include "ui/ink.h"

void icon_draw(framebuffer_t *fb, int32_t x, int32_t middle, const icon_t *icon, uint8_t gray)
{
    gfx_blit_glyph1bpp(fb, x, middle - (int32_t)icon->height / 2, icon->bits, icon->width,
                       icon->height, ink_in(fb, gray));
}
