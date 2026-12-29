// SPDX-License-Identifier: Apache-2.0
//
// A picture in one ink (ui/home_icons.h has them all), and how the screens draw one.

#ifndef HAC_CORE_UI_ICON_H
#define HAC_CORE_UI_ICON_H

#include <stdint.h>

#include "frame/framebuffer.h"

#ifdef __cplusplus
extern "C" {
#endif

// As gfx_blit_glyph1bpp() takes it: MSB first, each row padded to a byte. A clear bit leaves what
// is under it.
typedef struct {
    uint8_t width;
    uint8_t height;
    const uint8_t *bits;
} icon_t;

// From `x` on, about the height `middle`, in a level of ui/ink.h. An empty icon draws nothing.
void icon_draw(framebuffer_t *fb, int32_t x, int32_t middle, const icon_t *icon, uint8_t gray);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_ICON_H
