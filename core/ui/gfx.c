// SPDX-License-Identifier: Apache-2.0

#include "ui/gfx.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "text/utf8.h"

// The pixels of whole GRAY4 bytes at once and the rest one by one: a screen of cards is two
// fills of nearly the whole frame.
void gfx_hline(framebuffer_t *fb, int32_t x, int32_t y, int32_t length, uint8_t value)
{
    if (length < 0) {
        x += length + 1;
        length = -length;
    }
    int32_t from = (x > 0) ? x : 0;
    const int32_t to = (x + length < (int32_t)fb->width) ? x + length : (int32_t)fb->width;
    if (fb->format == PIXFMT_GRAY4 && y >= 0 && y < (int32_t)fb->height) {
        if (from < to && from % 2 != 0) {
            framebuffer_set_pixel(fb, from++, y, value);
        }
        const int32_t bytes = (to - from) / 2;
        if (bytes > 0) {
            memset(fb->pixels + (size_t)y * fb->stride + from / 2, (value & 0x0F) * 0x11,
                   (size_t)bytes);
            const rect_t filled = {(uint16_t)from, (uint16_t)y, (uint16_t)(2 * bytes), 1u};
            framebuffer_mark_dirty(fb, &filled);
            from += 2 * bytes;
        }
    }
    for (; from < to; ++from) {
        framebuffer_set_pixel(fb, from, y, value);
    }
}

void gfx_vline(framebuffer_t *fb, int32_t x, int32_t y, int32_t length, uint8_t value)
{
    if (length < 0) {
        y += length + 1;
        length = -length;
    }
    for (int32_t i = 0; i < length; ++i) {
        framebuffer_set_pixel(fb, x, y + i, value);
    }
}

void gfx_rect(framebuffer_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t value)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    gfx_hline(fb, x, y, w, value);
    gfx_hline(fb, x, y + h - 1, w, value);
    gfx_vline(fb, x, y, h, value);
    gfx_vline(fb, x + w - 1, y, h, value);
}

void gfx_fill_rect(framebuffer_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t value)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    for (int32_t row = 0; row < h; ++row) {
        gfx_hline(fb, x, y + row, w, value);
    }
}

// How many pixels the corner takes off either end of the `row`-th row from the edge. In half
// pixels, so that the pixels' middles, which are asked, are whole numbers.
static int32_t corner_inset(int32_t radius, int32_t row)
{
    const int32_t down = 2 * (radius - row) - 1;
    int32_t inset = 0;
    for (int32_t across = 2 * radius - 1;
         across > 0 && across * across + down * down > 4 * radius * radius; across -= 2) {
        ++inset;
    }
    return inset;
}

void gfx_fill_round_rect(framebuffer_t *fb, int32_t x, int32_t y, int32_t w, int32_t h,
                         int32_t radius, uint8_t value)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    const int32_t most = ((w < h) ? w : h) / 2;
    const int32_t r = (radius < most) ? radius : most;
    for (int32_t row = 0; row < h; ++row) {
        const int32_t from_edge = (row < h - 1 - row) ? row : h - 1 - row;
        const int32_t inset = (from_edge < r) ? corner_inset(r, from_edge) : 0;
        gfx_hline(fb, x + inset, y + row, w - 2 * inset, value);
    }
}

void gfx_round_box(framebuffer_t *fb, const rect_t *box, int32_t radius, int32_t line_px,
                   uint8_t line, uint8_t inside)
{
    const int32_t inner = (radius > line_px) ? radius - line_px : 0;
    gfx_fill_round_rect(fb, box->x, box->y, box->w, box->h, radius, line);
    gfx_fill_round_rect(fb, box->x + line_px, box->y + line_px, box->w - 2 * line_px,
                        box->h - 2 * line_px, inner, inside);
}

static bool bit_is_set(const uint8_t *bits, uint8_t width, uint8_t col, uint8_t row)
{
    const size_t row_bytes = ((size_t)width + 7u) / 8u;
    return (bits[row_bytes * row + (col >> 3)] & (0x80u >> (col & 7u))) != 0u;
}

void gfx_blit_glyph1bpp(framebuffer_t *fb, int32_t x, int32_t y, const uint8_t *bits, uint8_t width,
                        uint8_t height, uint8_t value)
{
    if (bits == NULL) {
        return;
    }
    for (uint8_t row = 0; row < height; ++row) {
        for (uint8_t col = 0; col < width; ++col) {
            if (bit_is_set(bits, width, col, row)) {
                framebuffer_set_pixel(fb, x + (int32_t)col, y + (int32_t)row, value);
            }
        }
    }
}

void gfx_swap_1bpp(framebuffer_t *fb, int32_t x, int32_t y, const uint8_t *bits, uint8_t width,
                   uint8_t height, uint8_t a, uint8_t b)
{
    if (bits == NULL) {
        return;
    }
    for (uint8_t row = 0; row < height; ++row) {
        for (uint8_t col = 0; col < width; ++col) {
            const int32_t px = x + (int32_t)col;
            const int32_t py = y + (int32_t)row;
            if (!bit_is_set(bits, width, col, row)) {
                continue;
            }
            const uint8_t was = framebuffer_get_pixel(fb, px, py);
            if (was == a || was == b) {
                framebuffer_set_pixel(fb, px, py, (was == a) ? b : a);
            }
        }
    }
}

// One pixel of `img`, read the way framebuffer_get_pixel() reads a buffer.
// Callers have already clipped (sx, sy) to the picture.
static uint8_t image_pixel(const image_t *img, int32_t sx, int32_t sy)
{
    const uint8_t *row = img->pixels + (size_t)sy * img->stride;

    if (img->format == PIXFMT_GRAY4) {
        const uint8_t byte = row[(size_t)sx / 2u];
        return ((sx & 1) == 0) ? (uint8_t)(byte & 0x0F) : (uint8_t)(byte >> 4);
    }
    const uint8_t bit = (uint8_t)(0x80u >> (sx & 7));
    return (uint8_t)((row[(size_t)sx / 8u] & bit) != 0 ? 1 : 0);
}

void gfx_blit_image(framebuffer_t *fb, int32_t x, int32_t y, const image_t *img)
{
    if (img == NULL || img->pixels == NULL || fb->pixels == NULL || img->format != fb->format) {
        return;
    }

    // The visible part, in buffer coordinates: [x0, x1) by [y0, y1).
    const int32_t x0 = (x > 0) ? x : 0;
    const int32_t y0 = (y > 0) ? y : 0;
    int32_t x1 = x + (int32_t)img->width;
    int32_t y1 = y + (int32_t)img->height;
    if (x1 > (int32_t)fb->width) {
        x1 = (int32_t)fb->width;
    }
    if (y1 > (int32_t)fb->height) {
        y1 = (int32_t)fb->height;
    }
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    // Whole bytes line up only when both the first visible buffer column and
    // the picture column it receives are even -- which, as they differ by x,
    // is the case exactly when both x and x0 are. A row of odd visible width
    // still leaves one pixel to place on its own: copying its whole byte
    // would carry the picture's row padding, or its next column, into the
    // neighbouring buffer pixel.
    const bool whole_bytes = (fb->format == PIXFMT_GRAY4) && ((x & 1) == 0) && ((x0 & 1) == 0);
    const int32_t visible_w = x1 - x0;

    for (int32_t dy = y0; dy < y1; ++dy) {
        const int32_t sy = dy - y;
        int32_t dx = x0;

        if (whole_bytes) {
            const size_t pairs = (size_t)visible_w / 2u;
            uint8_t *dst = fb->pixels + (size_t)dy * fb->stride + (size_t)x0 / 2u;
            const uint8_t *src = img->pixels + (size_t)sy * img->stride + (size_t)(x0 - x) / 2u;
            memcpy(dst, src, pairs);
            dx += (int32_t)(pairs * 2u);
        }
        for (; dx < x1; ++dx) {
            framebuffer_set_pixel(fb, dx, dy, image_pixel(img, dx - x, sy));
        }
    }

    const rect_t drawn = {
        .x = (uint16_t)x0,
        .y = (uint16_t)y0,
        .w = (uint16_t)visible_w,
        .h = (uint16_t)(y1 - y0),
    };
    framebuffer_mark_dirty(fb, &drawn);
}

// What stands for a character that the font lacks: an empty box on the baseline, half a
// line high and wide, with a pixel to either side.
static int32_t box_side(const font_t *font)
{
    return (int32_t)font->line_height / 2;
}

static void draw_box(framebuffer_t *fb, int32_t x, int32_t y, const font_t *font, uint8_t value)
{
    const int32_t side = box_side(font);
    gfx_rect(fb, x + 1, y - side, side - 2, side, value);
}

int32_t gfx_draw_text(framebuffer_t *fb, int32_t x, int32_t y, const font_t *font, const char *text,
                      uint8_t value)
{
    if (font == NULL || text == NULL) {
        return x;
    }

    int32_t cursor = x;
    for (uint32_t c = utf8_next(&text); c != 0u; c = utf8_next(&text)) {
        const font_glyph_t *g = font_glyph(font, c);
        if (g == NULL) {
            draw_box(fb, cursor, y, font, value);
            cursor += box_side(font);
            continue;
        }
        const uint8_t *bits = font->bitmap_data + g->bitmap_offset;
        gfx_blit_glyph1bpp(fb, cursor + g->x_offset, y + g->y_offset, bits, g->width, g->height,
                           value);
        cursor += g->x_advance;
    }
    return cursor;
}

int32_t gfx_measure_text(const font_t *font, const char *text)
{
    if (font == NULL || text == NULL) {
        return 0;
    }

    int32_t width = 0;
    for (uint32_t c = utf8_next(&text); c != 0u; c = utf8_next(&text)) {
        const font_glyph_t *g = font_glyph(font, c);
        width += (g != NULL) ? (int32_t)g->x_advance : box_side(font);
    }
    return width;
}

int32_t gfx_measure_text_ink(const font_t *font, const char *text)
{
    if (font == NULL || text == NULL) {
        return 0;
    }

    int32_t pen = 0;
    int32_t right = 0;
    for (uint32_t c = utf8_next(&text); c != 0u; c = utf8_next(&text)) {
        const font_glyph_t *g = font_glyph(font, c);
        if (g == NULL) {
            pen += box_side(font);
            right = pen - 1;
            continue;
        }
        if (g->width > 0u) {
            const int32_t ink_right = pen + g->x_offset + (int32_t)g->width;
            right = (ink_right > right) ? ink_right : right;
        }
        pen += g->x_advance;
    }
    return right;
}

gfx_ink_t gfx_text_ink(const font_t *font, const char *text)
{
    const char *p = text;
    const font_glyph_t *first = font_glyph(font, utf8_next(&p));
    const int32_t left = (first != NULL) ? first->x_offset : 0;
    return (gfx_ink_t){.left = left, .width = gfx_measure_text_ink(font, text) - left};
}

void gfx_fit_text(char *dst, size_t cap, const font_t *font, const char *text, int32_t max_px)
{
    size_t len = 0u;
    dst[0] = '\0';
    for (const char *next = text; *text != '\0'; text = next) {
        (void)utf8_next(&next);
        const size_t bytes = (size_t)(next - text);
        if (len + bytes >= cap) {
            return;
        }
        memcpy(dst + len, text, bytes);
        dst[len + bytes] = '\0';
        if (gfx_measure_text_ink(font, dst) > max_px) {
            dst[len] = '\0';
            return;
        }
        len += bytes;
    }
}

void gfx_draw_text_centred(framebuffer_t *fb, int32_t y, const font_t *font, const char *text,
                           uint8_t value)
{
    const int32_t x = ((int32_t)fb->width - gfx_measure_text_ink(font, text)) / 2;
    (void)gfx_draw_text(fb, x, y, font, text, value);
}
