// SPDX-License-Identifier: Apache-2.0

#include "empty_box.h"

#include <stddef.h>

#include "hac_test.h"
#include "ui/gfx.h"

#define BOX_SIDE_MAX 80

// `box` with its left top corner at (x, y) of `fb`, whatever surrounds it there.
static bool is_at(const framebuffer_t *fb, const framebuffer_t *box, int32_t x, int32_t y)
{
    for (int32_t row = 0; row < box->height; ++row) {
        for (int32_t col = 0; col < box->width; ++col) {
            if (framebuffer_get_pixel(fb, x + col, y + row) !=
                framebuffer_get_pixel(box, col, row)) {
                return false;
            }
        }
    }
    return true;
}

bool has_an_empty_box(const framebuffer_t *fb, const font_t *font, uint8_t ink, uint8_t paper)
{
    static uint8_t pixels[BOX_SIDE_MAX / 2 * BOX_SIDE_MAX];
    framebuffer_t box;
    const uint16_t side = (uint16_t)(font->line_height / 2u);
    HAC_CHECK(font_glyph(font, 0x1u) == NULL);
    framebuffer_init(&box, pixels, sizeof(pixels), (uint16_t)(side - 2u), side, PIXFMT_GRAY4);
    HAC_CHECK(box.height == side);  // `pixels` has the room
    framebuffer_clear(&box, paper);
    (void)gfx_draw_text(&box, -1, side, font, "\x01", ink);
    // Its bottom's middle first, which is ink: most of a screen is not.
    const int32_t mid_x = box.width / 2;
    const int32_t foot_y = box.height - 1;
    HAC_CHECK(framebuffer_get_pixel(&box, mid_x, foot_y) == ink);
    for (int32_t y = 0; y + box.height <= fb->height; ++y) {
        for (int32_t x = 0; x + box.width <= fb->width; ++x) {
            if (framebuffer_get_pixel(fb, x + mid_x, y + foot_y) == ink && is_at(fb, &box, x, y)) {
                return true;
            }
        }
    }
    return false;
}
