// SPDX-License-Identifier: Apache-2.0

#include "ui/framebuffer.h"

#include <string.h>

static size_t stride_for(uint16_t width, pixel_format_t format)
{
    if (format == PIXFMT_GRAY4) {
        return ((size_t)width + 1u) / 2u;
    }
    return ((size_t)width + 7u) / 8u;
}

bool rect_is_empty(const rect_t *r)
{
    return r->w == 0u || r->h == 0u;
}

rect_t rect_union(const rect_t *a, const rect_t *b)
{
    if (rect_is_empty(a)) {
        return *b;
    }
    if (rect_is_empty(b)) {
        return *a;
    }

    const uint32_t x0 = (a->x < b->x) ? a->x : b->x;
    const uint32_t y0 = (a->y < b->y) ? a->y : b->y;
    const uint32_t ax1 = (uint32_t)a->x + a->w;
    const uint32_t bx1 = (uint32_t)b->x + b->w;
    const uint32_t ay1 = (uint32_t)a->y + a->h;
    const uint32_t by1 = (uint32_t)b->y + b->h;
    const uint32_t x1 = (ax1 > bx1) ? ax1 : bx1;
    const uint32_t y1 = (ay1 > by1) ? ay1 : by1;

    rect_t u;
    u.x = (uint16_t)x0;
    u.y = (uint16_t)y0;
    u.w = (uint16_t)(x1 - x0);
    u.h = (uint16_t)(y1 - y0);
    return u;
}

bool rect_contains(const rect_t *outer, const rect_t *inner)
{
    if (rect_is_empty(inner)) {
        return true;
    }
    if (rect_is_empty(outer)) {
        return false;
    }
    return inner->x >= outer->x && inner->y >= outer->y &&
           (uint32_t)inner->x + inner->w <= (uint32_t)outer->x + outer->w &&
           (uint32_t)inner->y + inner->h <= (uint32_t)outer->y + outer->h;
}

size_t framebuffer_required_size(uint16_t width, uint16_t height, pixel_format_t format)
{
    return stride_for(width, format) * (size_t)height;
}

void framebuffer_init(framebuffer_t *fb, uint8_t *pixels, size_t pixels_size, uint16_t width,
                      uint16_t height, pixel_format_t format)
{
    memset(fb, 0, sizeof(*fb));

    const size_t stride = stride_for(width, format);
    const size_t required = stride * (size_t)height;

    if (pixels == NULL || pixels_size < required) {
        return;  // left zero-sized: every later call clips to nothing
    }

    fb->pixels = pixels;
    fb->pixels_size = pixels_size;
    fb->width = width;
    fb->height = height;
    fb->stride = stride;
    fb->format = format;
}

void framebuffer_clear(framebuffer_t *fb, uint8_t value)
{
    if (fb->pixels == NULL || fb->width == 0 || fb->height == 0) {
        return;
    }

    uint8_t fill_byte;
    if (fb->format == PIXFMT_GRAY4) {
        const uint8_t nibble = value & 0x0F;
        fill_byte = (uint8_t)((uint8_t)(nibble << 4) | nibble);
    } else {
        fill_byte = (uint8_t)((value != 0) ? 0xFF : 0x00);
    }

    memset(fb->pixels, fill_byte, fb->stride * (size_t)fb->height);

    fb->dirty = true;
    fb->dirty_rect.x = 0;
    fb->dirty_rect.y = 0;
    fb->dirty_rect.w = fb->width;
    fb->dirty_rect.h = fb->height;
}

static void mark_dirty_pixel(framebuffer_t *fb, uint16_t x, uint16_t y)
{
    if (!fb->dirty) {
        fb->dirty = true;
        fb->dirty_rect.x = x;
        fb->dirty_rect.y = y;
        fb->dirty_rect.w = 1;
        fb->dirty_rect.h = 1;
        return;
    }

    const int32_t x0 = fb->dirty_rect.x < x ? fb->dirty_rect.x : x;
    const int32_t y0 = fb->dirty_rect.y < y ? fb->dirty_rect.y : y;
    const int32_t old_x1 = (int32_t)fb->dirty_rect.x + fb->dirty_rect.w;
    const int32_t old_y1 = (int32_t)fb->dirty_rect.y + fb->dirty_rect.h;
    const int32_t x1 = old_x1 > (int32_t)x + 1 ? old_x1 : (int32_t)x + 1;
    const int32_t y1 = old_y1 > (int32_t)y + 1 ? old_y1 : (int32_t)y + 1;

    fb->dirty_rect.x = (uint16_t)x0;
    fb->dirty_rect.y = (uint16_t)y0;
    fb->dirty_rect.w = (uint16_t)(x1 - x0);
    fb->dirty_rect.h = (uint16_t)(y1 - y0);
}

void framebuffer_set_pixel(framebuffer_t *fb, int32_t x, int32_t y, uint8_t value)
{
    if (fb->pixels == NULL || x < 0 || y < 0 || x >= (int32_t)fb->width ||
        y >= (int32_t)fb->height) {
        return;
    }

    const size_t row = (size_t)y * fb->stride;

    if (fb->format == PIXFMT_GRAY4) {
        const size_t index = row + (size_t)x / 2u;
        const uint8_t nibble = value & 0x0F;
        uint8_t byte = fb->pixels[index];
        if ((x & 1) == 0) {
            byte = (uint8_t)((byte & 0xF0) | nibble);
        } else {
            byte = (uint8_t)((byte & 0x0F) | (uint8_t)(nibble << 4));
        }
        fb->pixels[index] = byte;
    } else {
        const size_t index = row + (size_t)x / 8u;
        const uint8_t bit = (uint8_t)(0x80u >> (x & 7));
        if (value != 0) {
            fb->pixels[index] = (uint8_t)(fb->pixels[index] | bit);
        } else {
            fb->pixels[index] = (uint8_t)(fb->pixels[index] & (uint8_t)~bit);
        }
    }

    mark_dirty_pixel(fb, (uint16_t)x, (uint16_t)y);
}

uint8_t framebuffer_get_pixel(const framebuffer_t *fb, int32_t x, int32_t y)
{
    if (fb->pixels == NULL || x < 0 || y < 0 || x >= (int32_t)fb->width ||
        y >= (int32_t)fb->height) {
        return 0;
    }

    const size_t row = (size_t)y * fb->stride;

    if (fb->format == PIXFMT_GRAY4) {
        const uint8_t byte = fb->pixels[row + (size_t)x / 2u];
        return ((x & 1) == 0) ? (uint8_t)(byte & 0x0F) : (uint8_t)(byte >> 4);
    }

    const uint8_t byte = fb->pixels[row + (size_t)x / 8u];
    const uint8_t bit = (uint8_t)(0x80u >> (x & 7));
    return (uint8_t)((byte & bit) != 0 ? 1 : 0);
}

void framebuffer_reset_dirty(framebuffer_t *fb)
{
    fb->dirty = false;
    memset(&fb->dirty_rect, 0, sizeof(fb->dirty_rect));
}

static uint32_t pixels_per_byte(pixel_format_t format)
{
    return (format == PIXFMT_GRAY4) ? 2u : 8u;
}

bool framebuffer_diff_dirty_rect(const framebuffer_t *current, const framebuffer_t *previous,
                                 rect_t *out)
{
    memset(out, 0, sizeof(*out));

    if (current->pixels == NULL || previous->pixels == NULL || current->width != previous->width ||
        current->height != previous->height || current->format != previous->format ||
        current->stride != previous->stride) {
        return false;
    }

    bool any = false;
    uint16_t min_y = 0u;
    uint16_t max_y = 0u;
    size_t min_byte = 0u;
    size_t max_byte = 0u;

    for (uint16_t y = 0u; y < current->height; ++y) {
        const uint8_t *row_a = current->pixels + (size_t)y * current->stride;
        const uint8_t *row_b = previous->pixels + (size_t)y * previous->stride;

        for (size_t bx = 0u; bx < current->stride; ++bx) {
            if (row_a[bx] == row_b[bx]) {
                continue;
            }
            if (!any) {
                min_y = y;
                min_byte = bx;
                max_byte = bx;
                any = true;
            } else {
                if (bx < min_byte) {
                    min_byte = bx;
                }
                if (bx > max_byte) {
                    max_byte = bx;
                }
            }
            max_y = y;
        }
    }

    if (!any) {
        return false;
    }

    const uint32_t ppb = pixels_per_byte(current->format);
    const uint32_t x0 = (uint32_t)min_byte * ppb;
    uint32_t x1 = ((uint32_t)max_byte + 1u) * ppb;
    if (x1 > current->width) {
        x1 = current->width;
    }

    out->x = (uint16_t)x0;
    out->y = min_y;
    out->w = (uint16_t)(x1 - x0);
    out->h = (uint16_t)(max_y - min_y + 1u);
    return true;
}
