// SPDX-License-Identifier: Apache-2.0
//
// gfx.c primitives are pinned down here at the pixel level, using a tiny
// synthetic font rather than the real DejaVu tables so that a change to the
// generated glyph data cannot break these tests. The generated fonts get
// their own coverage in tests/golden/.

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/gfx.h"
#include "ui/image.h"

#define FG 9u
#define BG 0u

static void make_fb(framebuffer_t *fb, uint8_t *storage, size_t storage_size, uint16_t width,
                    uint16_t height)
{
    framebuffer_init(fb, storage, storage_size, width, height, PIXFMT_GRAY4);
    framebuffer_clear(fb, BG);
    framebuffer_reset_dirty(fb);  // exercise gfx.c's own dirty tracking, not clear()'s
}

// --- hline / vline -----------------------------------------------------

static void hline_draws_length_pixels_starting_at_x(void)
{
    uint8_t storage[10] = {0};  // 20x1 GRAY4: 10 bytes
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 20, 1);

    gfx_hline(&fb, 3, 0, 4, FG);

    for (int32_t x = 0; x < 20; ++x) {
        const uint8_t expected = (x >= 3 && x < 7) ? FG : BG;
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, 0), expected);
    }
}

static void a_negative_length_draws_to_the_left_of_the_start_point(void)
{
    uint8_t storage[10] = {0};
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 20, 1);

    gfx_hline(&fb, 5, 0, -3, FG);  // equivalent to gfx_hline(&fb, 3, 0, 3, FG)

    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 2, 0), BG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 3, 0), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 4, 0), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 5, 0), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 6, 0), BG);
}

static void vline_draws_length_pixels_starting_at_y(void)
{
    uint8_t storage[5] = {0};  // 2x5 GRAY4: 1 byte/row * 5 rows
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 2, 5);

    gfx_vline(&fb, 0, 1, 3, FG);

    for (int32_t y = 0; y < 5; ++y) {
        const uint8_t expected = (y >= 1 && y < 4) ? FG : BG;
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, y), expected);
    }
}

static void lines_clip_at_the_buffer_edge_instead_of_crashing(void)
{
    uint8_t storage[10] = {0};
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 20, 1);

    gfx_hline(&fb, 18, 0, 10, FG);  // runs 8 pixels past the right edge

    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 17, 0), BG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 18, 0), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 19, 0), FG);
}

// Whole bytes or not, from an odd pixel or an even one: the same pixels, no other, and the
// same dirty rectangle.
static void check_a_run(int32_t x, int32_t length, pixel_format_t format)
{
    uint8_t at_once[3 * 6];
    uint8_t one_by_one[sizeof(at_once)];
    framebuffer_t fb[2];
    framebuffer_init(&fb[0], at_once, sizeof(at_once), 11, 3, format);
    framebuffer_init(&fb[1], one_by_one, sizeof(one_by_one), 11, 3, format);
    for (size_t i = 0u; i < 2u; ++i) {
        framebuffer_clear(&fb[i], 5u);
        framebuffer_reset_dirty(&fb[i]);
    }
    gfx_hline(&fb[0], x, 1, length, FG);
    const int32_t from = (length < 0) ? x + length + 1 : x;
    const int32_t to = (length < 0) ? x + 1 : x + length;
    for (int32_t i = from; i < to; ++i) {
        framebuffer_set_pixel(&fb[1], i, 1, FG);
    }
    HAC_CHECK(memcmp(at_once, one_by_one, fb[0].stride * 3u) == 0);
    HAC_CHECK(fb[0].dirty == fb[1].dirty);
    HAC_CHECK(memcmp(&fb[0].dirty_rect, &fb[1].dirty_rect, sizeof(rect_t)) == 0);
}

static void a_run_is_the_same_as_its_pixels_one_by_one(void)
{
    for (int32_t x = -4; x < 14; ++x) {
        for (int32_t length = -14; length < 18; ++length) {
            check_a_run(x, length, PIXFMT_GRAY4);
            check_a_run(x, length, PIXFMT_MONO1);
        }
    }
}

// --- rect / fill_rect ------------------------------------------------------

static void rect_draws_the_outline_only(void)
{
    uint8_t storage[18] = {0};  // 6x6 GRAY4: 3 bytes/row * 6 rows
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 6, 6);

    gfx_rect(&fb, 1, 1, 4, 3, FG);  // spans x in [1,5), y in [1,4)

    for (int32_t y = 0; y < 6; ++y) {
        for (int32_t x = 0; x < 6; ++x) {
            const bool on_border =
                (x >= 1 && x < 5 && (y == 1 || y == 3)) || (y >= 1 && y < 4 && (x == 1 || x == 4));
            const uint8_t expected = on_border ? FG : BG;
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, y), expected);
        }
    }
}

static void fill_rect_draws_every_pixel_in_the_area(void)
{
    uint8_t storage[18] = {0};  // 6x6 GRAY4
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 6, 6);

    gfx_fill_rect(&fb, 1, 1, 3, 2, FG);  // x in [1,4), y in [1,3)

    for (int32_t y = 0; y < 6; ++y) {
        for (int32_t x = 0; x < 6; ++x) {
            const bool inside = (x >= 1 && x < 4 && y >= 1 && y < 3);
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, y), inside ? FG : BG);
        }
    }
}

// How many pixels of the row `y` are drawn; -1 unless they are one run in the middle of `w`.
static int32_t run_in(const framebuffer_t *fb, int32_t w, int32_t y)
{
    int32_t drawn = 0;
    for (int32_t x = 0; x < w; ++x) {
        const bool here = framebuffer_get_pixel(fb, x, y) == FG;
        if (here != (framebuffer_get_pixel(fb, w - 1 - x, y) == FG)) {
            return -1;
        }
        drawn += here ? 1 : 0;
    }
    return drawn;
}

// A quarter of a circle off each corner, all four alike: by the pixels' middles, so radius 4
// takes 2, 1, 0 and 0 of them -- and half the shorter side at most.
static void a_round_rect_loses_its_corners_alone(void)
{
    static const struct {
        int32_t w, h, radius;
        int32_t rows[8];
    } k_cases[] = {
        {12, 8, 4, {8, 10, 12, 12, 12, 12, 10, 8}},
        {12, 8, 100, {8, 10, 12, 12, 12, 12, 10, 8}},
        {7, 8, 0, {7, 7, 7, 7, 7, 7, 7, 7}},
        {8, 8, 1, {8, 8, 8, 8, 8, 8, 8, 8}},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        uint8_t storage[8 * 8];
        framebuffer_t fb;
        make_fb(&fb, storage, sizeof(storage), 16, 8);
        gfx_fill_round_rect(&fb, 0, 0, k_cases[i].w, k_cases[i].h, k_cases[i].radius, FG);
        for (int32_t y = 0; y < 8; ++y) {
            HAC_CHECK_EQ_INT(run_in(&fb, k_cases[i].w, y), k_cases[i].rows[y]);
        }
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, k_cases[i].w, 4), BG);
    }
}

// The same corners in outline, and within the line another value, all the way round; with square
// ones a frame, and a box too small for an inside is all line.
static void a_round_box_is_an_outline_of_one_thickness(void)
{
    uint8_t storage[10 * 10];
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 20, 10);
    const rect_t box = {1u, 1u, 12u, 8u};
    gfx_round_box(&fb, &box, 4, 2, FG, 5u);
    static const char *const k_rows[] = {"....................", "...########.........",
                                         "..##########........", ".###555555###.......",
                                         ".##55555555##.......", ".##55555555##.......",
                                         ".###555555###.......", "..##########........",
                                         "...########.........", "...................."};
    for (int32_t y = 0; y < 10; ++y) {
        for (int32_t x = 0; x < 20; ++x) {
            const char c = k_rows[y][x];
            const uint8_t want = (c == '#') ? FG : (c == '5') ? 5u : BG;
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, y), want);
        }
    }
    make_fb(&fb, storage, sizeof(storage), 20, 10);
    const rect_t square = {0u, 0u, 6u, 6u};
    gfx_round_box(&fb, &square, 0, 2, FG, 5u);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 1, 1), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 2, 2), 5);
    const rect_t small = {10u, 0u, 4u, 4u};
    gfx_round_box(&fb, &small, 0, 2, FG, 5u);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 11, 1), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 12, 2), FG);
}

static void a_non_positive_width_or_height_draws_nothing(void)
{
    uint8_t storage[18] = {0};  // 6x6 GRAY4
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 6, 6);

    gfx_rect(&fb, 1, 1, 0, 3, FG);
    gfx_rect(&fb, 1, 1, 3, -1, FG);
    gfx_fill_rect(&fb, 1, 1, 0, 3, FG);
    gfx_fill_rect(&fb, 1, 1, 3, 0, FG);

    HAC_CHECK(!fb.dirty);
}

// --- swap_1bpp ---------------------------------------------------------

// A line drawn across the bitmap's edge: turned over inside it, as it was outside. A third
// value stays, and so does what a clear bit covers.
static void swap_turns_two_values_over_under_the_set_bits(void)
{
    uint8_t storage[10] = {0};  // 10x2 GRAY4: 5 bytes a row
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 10, 2);
    gfx_hline(&fb, 2, 0, 5, FG);
    framebuffer_set_pixel(&fb, 1, 1, 5u);
    const uint8_t bits[] = {0xF0u, 0xC0u};  // XXXX....  XX......
    gfx_swap_1bpp(&fb, 0, 0, bits, 8, 2, FG, BG);

    static const uint8_t k_expected[2][10] = {{FG, FG, BG, BG, FG, FG, FG, BG, BG, BG},
                                              {FG, 5u, BG, BG, BG, BG, BG, BG, BG, BG}};
    for (int32_t y = 0; y < 2; ++y) {
        for (int32_t x = 0; x < 10; ++x) {
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, y), k_expected[y][x]);
        }
    }
}

static void swap_clips_and_takes_no_bitmap(void)
{
    uint8_t storage[2] = {0};  // 4x1
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 4, 1);
    const uint8_t bits[] = {0xFFu, 0xFFu, 0xFFu};
    gfx_swap_1bpp(&fb, -6, -1, bits, 8, 3, FG, BG);
    for (int32_t x = 0; x < 4; ++x) {
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, 0), (x < 2) ? FG : BG);
    }
    gfx_swap_1bpp(&fb, 0, 0, NULL, 8, 1, FG, BG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), FG);
}

// --- blit_glyph1bpp ----------------------------------------------------

static void blit_paints_set_bits_and_leaves_clear_bits_untouched(void)
{
    // Two rows, 5 columns wide (not byte-aligned): row bytes are padded, and
    // the padding bits past column 4 must never be read.
    static const uint8_t bits[] = {
        0xB0,  // 0b10110xxx -> columns 0,2,3 set
        0x40,  // 0b01000xxx -> column 1 set
    };

    uint8_t storage[8] = {0};  // 8x2 GRAY4: 4 bytes/row * 2 rows
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 8, 2);

    gfx_blit_glyph1bpp(&fb, 0, 0, bits, 5, 2, FG);

    const uint8_t row0_expected[8] = {FG, BG, FG, FG, BG, BG, BG, BG};
    const uint8_t row1_expected[8] = {BG, FG, BG, BG, BG, BG, BG, BG};
    for (int32_t x = 0; x < 8; ++x) {
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, 0), row0_expected[x]);
        HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, 1), row1_expected[x]);
    }
}

static void blit_composites_over_the_existing_background(void)
{
    static const uint8_t bits[] = {0x80};  // 1x1, the single bit set

    uint8_t storage[1] = {0};
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 2, 1);
    framebuffer_set_pixel(&fb, 1, 0, 7);  // pre-existing pixel next to the glyph

    gfx_blit_glyph1bpp(&fb, 0, 0, bits, 1, 1, FG);

    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 0), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 1, 0), 7);  // untouched by the glyph's clear bits
}

// --- blit_image -------------------------------------------------------
//
// A 5x3 GRAY4 picture -- an odd width, so every row ends in a padding nibble
// -- placed on a 12x6 canvas at every offset from wholly off the left/top
// edge to wholly off the right/bottom one. That covers both copy paths
// (whole bytes at an even x, pixel by pixel at an odd one) and every kind of
// clipping, and each placement is checked pixel for pixel against the
// definition: picture inside the visible rectangle, canvas everywhere else.
//
// The picture's levels are 1..13, the canvas is 15 and the padding nibble 14,
// so a copy that drags padding across the picture's right edge shows up as a
// 14 where the canvas should be.

#define PIC_W 5
#define PIC_H 3
#define PIC_STRIDE 3u  // ceil(5 / 2)
#define PIC_PADDING 14u
#define CANVAS_W 12
#define CANVAS_H 6
#define CANVAS_BYTES 36u  // 6 bytes/row * 6 rows
#define CANVAS 15u
#define GUARD_BYTES 4u
#define GUARD 0xA5u

static uint8_t pic_level(int32_t px, int32_t py)
{
    return (uint8_t)(1 + (px + PIC_W * py) % 13);
}

static void make_picture(image_t *img, uint8_t *storage)
{
    for (int32_t py = 0; py < PIC_H; ++py) {
        uint8_t *row = storage + (size_t)py * PIC_STRIDE;
        for (size_t b = 0; b < PIC_STRIDE; ++b) {
            const int32_t even = (int32_t)b * 2;
            const uint8_t lo = pic_level(even, py);
            const uint8_t hi = (even + 1 < PIC_W) ? pic_level(even + 1, py) : PIC_PADDING;
            row[b] = (uint8_t)((uint8_t)(hi << 4) | lo);  // docs/adr/0003: odd x high
        }
    }
    img->pixels = storage;
    img->width = PIC_W;
    img->height = PIC_H;
    img->stride = PIC_STRIDE;
    img->format = PIXFMT_GRAY4;
}

// Blits at (x, y) and checks every canvas pixel, the guard bytes past the
// canvas, and the dirty rect. One HAC_CHECK per kind of fault, naming the
// placement, so a broken path reports a handful of lines rather than
// thousands.
static void check_blit_at(int32_t x, int32_t y)
{
    uint8_t pic_storage[PIC_STRIDE * PIC_H];
    image_t img;
    make_picture(&img, pic_storage);

    uint8_t storage[CANVAS_BYTES + GUARD_BYTES];
    memset(storage + CANVAS_BYTES, GUARD, GUARD_BYTES);
    framebuffer_t fb;
    framebuffer_init(&fb, storage, CANVAS_BYTES, CANVAS_W, CANVAS_H, PIXFMT_GRAY4);
    framebuffer_clear(&fb, CANVAS);
    framebuffer_reset_dirty(&fb);

    gfx_blit_image(&fb, x, y, &img);

    bool pixels_ok = true;
    for (int32_t cy = 0; cy < CANVAS_H && pixels_ok; ++cy) {
        for (int32_t cx = 0; cx < CANVAS_W; ++cx) {
            const bool inside = cx >= x && cx < x + PIC_W && cy >= y && cy < y + PIC_H;
            const uint8_t expected = inside ? pic_level(cx - x, cy - y) : CANVAS;
            if (framebuffer_get_pixel(&fb, cx, cy) != expected) {
                printf("  blit at (%d, %d): pixel (%d, %d) is %u, expected %u\n", (int)x, (int)y,
                       (int)cx, (int)cy, framebuffer_get_pixel(&fb, cx, cy), expected);
                pixels_ok = false;
                break;
            }
        }
    }
    HAC_CHECK(pixels_ok);

    bool guard_ok = true;
    for (size_t i = 0; i < GUARD_BYTES; ++i) {
        guard_ok = guard_ok && (storage[CANVAS_BYTES + i] == GUARD);
    }
    HAC_CHECK(guard_ok);

    const int32_t vx0 = (x > 0) ? x : 0;
    const int32_t vy0 = (y > 0) ? y : 0;
    const int32_t vx1 = (x + PIC_W < CANVAS_W) ? x + PIC_W : CANVAS_W;
    const int32_t vy1 = (y + PIC_H < CANVAS_H) ? y + PIC_H : CANVAS_H;
    if (vx0 < vx1 && vy0 < vy1) {
        const bool dirty_ok = fb.dirty && fb.dirty_rect.x == vx0 && fb.dirty_rect.y == vy0 &&
                              fb.dirty_rect.w == vx1 - vx0 && fb.dirty_rect.h == vy1 - vy0;
        if (!dirty_ok) {
            printf("  blit at (%d, %d): dirty rect wrong\n", (int)x, (int)y);
        }
        HAC_CHECK(dirty_ok);
    } else {
        HAC_CHECK(!fb.dirty);
    }
}

static void blit_image_places_and_clips_correctly_at_every_offset(void)
{
    for (int32_t y = -PIC_H - 1; y <= CANVAS_H + 1; ++y) {
        for (int32_t x = -PIC_W - 1; x <= CANVAS_W + 1; ++x) {
            check_blit_at(x, y);
        }
    }
}

// The property the GRAY4 layout exists for (docs/adr/0003): a picture the
// size of the buffer, placed at the origin, is the buffer's bytes exactly.
static void a_buffer_sized_picture_lands_byte_for_byte(void)
{
    uint8_t pic_storage[CANVAS_BYTES];
    for (size_t i = 0; i < sizeof(pic_storage); ++i) {
        pic_storage[i] = (uint8_t)(i * 37u + 11u);
    }
    const image_t img = {
        .pixels = pic_storage,
        .width = CANVAS_W,
        .height = CANVAS_H,
        .stride = CANVAS_BYTES / CANVAS_H,
        .format = PIXFMT_GRAY4,
    };

    uint8_t storage[CANVAS_BYTES];
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), CANVAS_W, CANVAS_H);

    gfx_blit_image(&fb, 0, 0, &img);

    HAC_CHECK(memcmp(storage, pic_storage, CANVAS_BYTES) == 0);
}

static void blit_image_of_another_format_or_nothing_draws_nothing(void)
{
    uint8_t pic_storage[PIC_STRIDE * PIC_H];
    image_t img;
    make_picture(&img, pic_storage);
    img.format = PIXFMT_MONO1;

    uint8_t storage[CANVAS_BYTES];
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), CANVAS_W, CANVAS_H);

    gfx_blit_image(&fb, 0, 0, &img);
    gfx_blit_image(&fb, 0, 0, NULL);
    img.format = PIXFMT_GRAY4;
    img.pixels = NULL;
    gfx_blit_image(&fb, 0, 0, &img);

    HAC_CHECK(!fb.dirty);
    for (size_t i = 0; i < CANVAS_BYTES; ++i) {
        if (storage[i] != 0u) {
            HAC_CHECK_EQ_INT(storage[i], 0);
            break;
        }
    }
}

// --- draw_text / measure_text -----------------------------------------

// A minimal font covering only 'A' (a 2x2 block), 'B' (a 1x1 dot) and, apart from them,
// "°" (a dot as well), so these tests do not depend on the generated DejaVu tables.
static const uint8_t k_test_bitmap[] = {
    0xC0,
    0xC0,  // 'A': 2x2, both rows = 0b11xxxxxx
    0x80,  // 'B': 1x1, set
};

static const font_glyph_t k_test_glyphs[3] = {
    {.width = 2, .height = 2, .x_offset = 0, .y_offset = -2, .x_advance = 3, .bitmap_offset = 0},
    {.width = 1, .height = 1, .x_offset = 1, .y_offset = -1, .x_advance = 2, .bitmap_offset = 2},
    {.width = 1, .height = 1, .x_offset = 0, .y_offset = -3, .x_advance = 2, .bitmap_offset = 2},
};

static const font_range_t k_test_ranges[2] = {{'A', 2u}, {0xB0u, 1u}};

static const font_t k_test_font = {
    .name = "test",
    .line_height = 8,
    .range_count = 2,
    .ranges = k_test_ranges,
    .glyphs = k_test_glyphs,
    .bitmap_data = k_test_bitmap,
};

static void draw_text_places_each_glyph_and_advances_the_cursor(void)
{
    uint8_t storage[30] = {0};  // 10x6 GRAY4: 5 bytes/row * 6 rows
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 10, 6);

    const int32_t end = gfx_draw_text(&fb, 0, 4, &k_test_font, "AB", FG);

    // 'A': 2x2 at (0 + x_offset=0, 4 + y_offset=-2) = (0, 2).
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 2), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 1, 2), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 3), FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 1, 3), FG);

    // Cursor after 'A' is 0 + 3 = 3. 'B': 1x1 at (3 + x_offset=1, 4 + y_offset=-1) = (4, 3).
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 4, 3), FG);

    // Final cursor: 3 (after 'A') + 2 (after 'B') = 5.
    HAC_CHECK_EQ_INT(end, 5);
}

// Two bytes in the text, one character on the screen.
static void draw_text_reads_utf8(void)
{
    uint8_t storage[30] = {0};  // 10x6 GRAY4
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 10, 6);

    const int32_t end = gfx_draw_text(&fb, 0, 4, &k_test_font, "°B", FG);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 0, 1), FG);  // 4 + y_offset=-3
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 3, 3), FG);  // 'B' after one advance of 2
    HAC_CHECK_EQ_INT(end, 4);
}

// A box, half a line high and as wide, on the baseline: never nothing.
static void a_character_the_font_lacks_is_a_box(void)
{
    uint8_t storage[30] = {0};  // 10x6 GRAY4
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 10, 6);

    // 'A' to 3, the box of 'x' two pixels wide at 4, 'B' at 7.
    const int32_t end = gfx_draw_text(&fb, 0, 4, &k_test_font, "AxB", FG);
    HAC_CHECK_EQ_INT(end, 9);
    for (int32_t y = 0; y < 6; ++y) {
        for (int32_t x = 3; x < 7; ++x) {
            const bool box = (x == 4 || x == 5) && y < 4;
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, x, y), box ? FG : 0u);
        }
    }
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&fb, 8, 3), FG);
}

static void measure_text_matches_where_draw_text_leaves_the_cursor(void)
{
    HAC_CHECK_EQ_INT(gfx_measure_text(&k_test_font, "AB"), 5);
    HAC_CHECK_EQ_INT(gfx_measure_text(&k_test_font, "AxB"), 9);
    HAC_CHECK_EQ_INT(gfx_measure_text(&k_test_font, "°B"), 4);
    HAC_CHECK_EQ_INT(gfx_measure_text(&k_test_font, ""), 0);
}

// 'A' paints columns 0-1 and advances 3; 'B' paints column 1 of its own cell
// and advances 2. The ink ends short of the advance, and where the last
// glyph -- or any earlier one -- puts it.
static void measure_text_ink_is_where_the_ink_ends(void)
{
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(&k_test_font, "A"), 2);
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(&k_test_font, "AB"), 5);
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(&k_test_font, "BA"), 4);
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(&k_test_font, "AxB"), 9);
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(&k_test_font, "Ax"), 6);
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(NULL, "AB"), 0);
    HAC_CHECK_EQ_INT(gfx_measure_text_ink(&k_test_font, NULL), 0);
}

static void check_fit(const char *text, int32_t max_px, size_t cap, const char *fits)
{
    char out[8] = "#######";
    gfx_fit_text(out, cap, &k_test_font, text, max_px);
    hac_test_check(strcmp(out, fits) == 0, fits, out, __LINE__);
}

static void a_text_is_cut_to_its_room_by_whole_characters(void)
{
    check_fit("AB", 5, 8u, "AB");  // its ink, to the last column
    check_fit("AB", 4, 8u, "A");
    check_fit("AB", 1, 8u, "");
    check_fit("", 5, 8u, "");
    check_fit("A°A", 100, 8u, "A°A");
    check_fit("A°A", 4, 8u, "A°");
    check_fit("A°A", 100, 4u, "A°");  // by its bytes, two of them the sign's
    check_fit("A°A", 100, 3u, "A");   // ... which is not cut in half
}

static void centred_text_has_its_ink_in_the_middle(void)
{
    uint8_t beside[33] = {0};  // 11x6 GRAY4
    uint8_t centred[33] = {0};
    framebuffer_t a;
    framebuffer_t b;
    make_fb(&a, beside, sizeof(beside), 11, 6);
    make_fb(&b, centred, sizeof(centred), 11, 6);
    (void)gfx_draw_text(&a, 3, 4, &k_test_font, "AB", FG);  // five columns of ink
    gfx_draw_text_centred(&b, 4, &k_test_font, "AB", FG);
    HAC_CHECK(memcmp(beside, centred, sizeof(beside)) == 0);
}

static void a_null_font_or_text_is_handled_without_crashing(void)
{
    uint8_t storage[30] = {0};  // 10x6 GRAY4
    framebuffer_t fb;
    make_fb(&fb, storage, sizeof(storage), 10, 6);

    HAC_CHECK_EQ_INT(gfx_draw_text(&fb, 7, 0, NULL, "AB", FG), 7);
    HAC_CHECK_EQ_INT(gfx_draw_text(&fb, 7, 0, &k_test_font, NULL, FG), 7);
    HAC_CHECK_EQ_INT(gfx_measure_text(NULL, "AB"), 0);
    HAC_CHECK_EQ_INT(gfx_measure_text(&k_test_font, NULL), 0);
}

int main(void)
{
    HAC_RUN(hline_draws_length_pixels_starting_at_x);
    HAC_RUN(a_negative_length_draws_to_the_left_of_the_start_point);
    HAC_RUN(vline_draws_length_pixels_starting_at_y);
    HAC_RUN(lines_clip_at_the_buffer_edge_instead_of_crashing);
    HAC_RUN(a_run_is_the_same_as_its_pixels_one_by_one);

    HAC_RUN(rect_draws_the_outline_only);
    HAC_RUN(fill_rect_draws_every_pixel_in_the_area);
    HAC_RUN(a_round_rect_loses_its_corners_alone);
    HAC_RUN(a_round_box_is_an_outline_of_one_thickness);
    HAC_RUN(a_non_positive_width_or_height_draws_nothing);

    HAC_RUN(blit_paints_set_bits_and_leaves_clear_bits_untouched);
    HAC_RUN(blit_composites_over_the_existing_background);

    HAC_RUN(blit_image_places_and_clips_correctly_at_every_offset);
    HAC_RUN(a_buffer_sized_picture_lands_byte_for_byte);
    HAC_RUN(blit_image_of_another_format_or_nothing_draws_nothing);

    HAC_RUN(draw_text_places_each_glyph_and_advances_the_cursor);
    HAC_RUN(draw_text_reads_utf8);
    HAC_RUN(a_character_the_font_lacks_is_a_box);
    HAC_RUN(swap_turns_two_values_over_under_the_set_bits);
    HAC_RUN(swap_clips_and_takes_no_bitmap);
    HAC_RUN(measure_text_matches_where_draw_text_leaves_the_cursor);
    HAC_RUN(measure_text_ink_is_where_the_ink_ends);
    HAC_RUN(a_text_is_cut_to_its_room_by_whole_characters);
    HAC_RUN(centred_text_has_its_ink_in_the_middle);
    HAC_RUN(a_null_font_or_text_is_handled_without_crashing);

    return hac_test_summary();
}
