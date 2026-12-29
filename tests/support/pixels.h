// SPDX-License-Identifier: Apache-2.0
//
// What a test asks of a rectangle of a frame, x1 and y1 not in it.

#ifndef HAC_TESTS_PIXELS_H
#define HAC_TESTS_PIXELS_H

#include <stdbool.h>
#include <stdint.h>

#include "frame/framebuffer.h"
#include "ui/ink.h"

static inline bool pixels_all(const framebuffer_t *fb, uint8_t gray, int32_t x0, int32_t y0,
                              int32_t x1, int32_t y1)
{
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            if (framebuffer_get_pixel(fb, x, y) != gray) {
                return false;
            }
        }
    }
    return true;
}

static inline bool pixels_clear(const framebuffer_t *fb, int32_t x0, int32_t y0, int32_t x1,
                                int32_t y1)
{
    return pixels_all(fb, INK_BACKGROUND, x0, y0, x1, y1);
}

// How many pixels the rectangle `a` of one frame and `b` of the other, as large, differ in.
static inline unsigned pixels_that_differ(const framebuffer_t *one, rect_t a,
                                          const framebuffer_t *other, rect_t b)
{
    unsigned differ = 0u;
    for (int32_t y = 0; y < a.h; ++y) {
        for (int32_t x = 0; x < a.w; ++x) {
            const uint8_t of_a = framebuffer_get_pixel(one, a.x + x, a.y + y);
            const uint8_t of_b = framebuffer_get_pixel(other, b.x + x, b.y + y);
            differ += (of_a != of_b) ? 1u : 0u;
        }
    }
    return differ;
}

#endif  // HAC_TESTS_PIXELS_H
