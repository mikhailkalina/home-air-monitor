// SPDX-License-Identifier: Apache-2.0
//
// Drawing primitives over a framebuffer_t. Every primitive clips silently
// against the buffer's bounds: drawing off the edge, or with a negative
// length, is a no-op for the clipped part rather than undefined behaviour.
//
// `value` is a raw pixel value in the framebuffer's own format (0-15 for
// PIXFMT_GRAY4, 0/nonzero for PIXFMT_MONO1); gfx.c does not know about grey
// levels or colour, only the caller does.

#ifndef HAC_CORE_UI_GFX_H
#define HAC_CORE_UI_GFX_H

#include <stddef.h>
#include <stdint.h>

#include "frame/framebuffer.h"
#include "ui/fonts/font.h"
#include "ui/image.h"

#ifdef __cplusplus
extern "C" {
#endif

// A negative `length` draws to the left of / above (x, y) rather than to the
// right of / below it, so callers never need to pre-compute a start point.
void gfx_hline(framebuffer_t *fb, int32_t x, int32_t y, int32_t length, uint8_t value);
void gfx_vline(framebuffer_t *fb, int32_t x, int32_t y, int32_t length, uint8_t value);

// An outline: the four edges of the w x h rectangle with (x, y) as its
// top-left corner. w <= 0 or h <= 0 draws nothing.
void gfx_rect(framebuffer_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t value);

// Every pixel of the w x h rectangle with (x, y) as its top-left corner.
// w <= 0 or h <= 0 draws nothing.
void gfx_fill_rect(framebuffer_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t value);

// The same with its corners rounded to quarter circles of `radius`, or of half its shorter
// side where that is less.
void gfx_fill_round_rect(framebuffer_t *fb, int32_t x, int32_t y, int32_t w, int32_t h,
                         int32_t radius, uint8_t value);

// `box` as gfx_fill_round_rect() has it, in outline: a line `line_px` thick of the value `line`
// along the inside of its edge, and `inside` within that.
void gfx_round_box(framebuffer_t *fb, const rect_t *box, int32_t radius, int32_t line_px,
                   uint8_t line, uint8_t inside);

// Draws a 1bpp bitmap (MSB-first, each of the `height` rows padded to a
// whole byte) with its top-left corner at (x, y). A set bit is painted with
// `value`; a clear bit is left untouched, so glyphs composite over whatever
// is already on the buffer.
void gfx_blit_glyph1bpp(framebuffer_t *fb, int32_t x, int32_t y, const uint8_t *bits, uint8_t width,
                        uint8_t height, uint8_t value);

// Under each set bit of such a bitmap, a pixel of the value `a` becomes `b` and one of `b`
// becomes `a`; any other is left. What is drawn in one of them over the other so stays to
// be read, half inside the bitmap and half outside.
void gfx_swap_1bpp(framebuffer_t *fb, int32_t x, int32_t y, const uint8_t *bits, uint8_t width,
                   uint8_t height, uint8_t a, uint8_t b);

// Copies every pixel of `img` with its top-left corner at (x, y), clipped to
// the buffer. Opaque: there is no transparent level, so the whole rectangle
// is replaced. A GRAY4 picture placed at an even x copies whole bytes per
// row; anywhere else it goes pixel by pixel, with the same result.
//
// `img` must be in the buffer's own format. Anything else draws nothing:
// turning sixteen greys into one bit means choosing a threshold or a dither,
// which is the caller's decision, not a primitive's.
void gfx_blit_image(framebuffer_t *fb, int32_t x, int32_t y, const image_t *img);

// Draws `text`, which is UTF-8, with (x, y) as the left end of its baseline. A character
// that the font lacks is an empty box, half a line high and wide: a text is never short of
// one in silence. Returns the x coordinate one pixel past the last glyph advance, so callers
// can chain further drawing after the text.
int32_t gfx_draw_text(framebuffer_t *fb, int32_t x, int32_t y, const font_t *font, const char *text,
                      uint8_t value);

// The width in pixels gfx_draw_text() would advance the cursor by; does not
// touch `fb`. Used to centre text, or to place something after it.
int32_t gfx_measure_text(const font_t *font, const char *text);

// How far right of the starting x the text's ink reaches: the rightmost
// column any glyph paints, plus one; 0 for text with no ink. It differs from
// gfx_measure_text() by the last glyphs' side bearings -- a "K" paints a
// pixel past its own advance -- and is what to right-align text by, so its
// ink, not its advance, ends at the edge.
int32_t gfx_measure_text_ink(const font_t *font, const char *text);

// Where a text's ink begins, right of the starting x, and how wide it is: what to place it by
// where its first letter is to stand under something, or it in the middle of it.
typedef struct {
    int32_t left;
    int32_t width;
} gfx_ink_t;

gfx_ink_t gfx_text_ink(const font_t *font, const char *text);

// The longest beginning of `text` whose ink is no wider than `max_px`, whole characters, into
// `dst`, terminated; shorter if `cap` is.
void gfx_fit_text(char *dst, size_t cap, const font_t *font, const char *text, int32_t max_px);

// Draws `text` on the baseline `y` with its ink in the middle of the buffer's width.
void gfx_draw_text_centred(framebuffer_t *fb, int32_t y, const font_t *font, const char *text,
                           uint8_t value);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_GFX_H
