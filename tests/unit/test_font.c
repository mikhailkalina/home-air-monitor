// SPDX-License-Identifier: Apache-2.0
//
// core/ui/fonts/font.c: a character's glyph among a font's runs of codepoints; and of the
// generated fonts what the lookup relies on, that their runs rise and do not touch, and what the
// eye does: letters of one thickness, a zero's walls alike, a percent's rings alike, a degree's
// and a point round.

#include "ui/fonts/font.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hac_test.h"
#include "pictures.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/fonts/font_roboto.h"

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

// Those with digits first.
static const font_t *const k_fonts[] = {
    &font_dejavu_sans_16,    &font_dejavu_sans_32,        &font_dejavu_sans_40,
    &font_dejavu_sans_48,    &font_dejavu_sans_digits_88, &font_roboto_digits_108,
    &font_roboto_digits_112, &font_roboto_digits_118,     &font_roboto_digits_150,
    &font_roboto_digits_162, &font_roboto_digits_172,     &font_roboto_narrow_82,
    &font_roboto_time_40,    &font_roboto_seconds_28,     &font_roboto_percent_28,
    &font_roboto_value_30,   &font_roboto_diag_30,        &font_roboto_written_56,
    &font_roboto_text_30,    &font_roboto_text_32,        &font_roboto_text_36,
    &font_roboto_text_38,    &font_roboto_text_40,        &font_roboto_text_42,
    &font_roboto_text_48,    &font_roboto_unit_28,        &font_roboto_unit_30,
    &font_roboto_unit_33,    &font_roboto_unit_35,        &font_roboto_unit_37,
    &font_roboto_unit_39};
#define WITH_DIGITS 18u
#define FIRST_ROBOTO 5u  // after DejaVu's, which are the test apps' and the benches'

static void a_glyph_is_found_in_its_run(void)
{
    static const font_glyph_t k_glyphs[5];
    static const font_range_t k_ranges[] = {{0x20u, 2u}, {0x41u, 1u}, {0x2082u, 2u}};
    const font_t font = {.range_count = 3u, .ranges = k_ranges, .glyphs = k_glyphs};
    HAC_CHECK(font_glyph(&font, 0x1Fu) == NULL);
    HAC_CHECK(font_glyph(&font, 0x20u) == &k_glyphs[0]);
    HAC_CHECK(font_glyph(&font, 0x21u) == &k_glyphs[1]);
    HAC_CHECK(font_glyph(&font, 0x22u) == NULL);
    HAC_CHECK(font_glyph(&font, 0x41u) == &k_glyphs[2]);
    HAC_CHECK(font_glyph(&font, 0x2082u) == &k_glyphs[3]);
    HAC_CHECK(font_glyph(&font, 0x2083u) == &k_glyphs[4]);
    HAC_CHECK(font_glyph(&font, 0x2084u) == NULL);
    HAC_CHECK(font_glyph(&font, 0x12082u) == NULL);  // not its last sixteen bits
}

static void the_runs_of_every_font_rise(void)
{
    for (size_t i = 0u; i < COUNT_OF(k_fonts); ++i) {
        const font_t *f = k_fonts[i];
        HAC_CHECK(f->range_count > 0u);
        for (size_t r = 0u; r < f->range_count; ++r) {
            HAC_CHECK(f->ranges[r].count > 0u);
            if (r > 0u) {
                const font_range_t *before = &f->ranges[r - 1u];
                HAC_CHECK((uint32_t)before->first + before->count < f->ranges[r].first);
            }
        }
    }
}

// A digit gives way to another in its place: every one of a font is as wide, and as high as
// the font says, but for what a round one goes over.
static void the_digits_of_a_font_are_as_wide(void)
{
    for (size_t i = 0u; i < WITH_DIGITS; ++i) {
        const font_glyph_t *zero = font_glyph(k_fonts[i], '0');
        HAC_CHECK(zero != NULL);
        for (uint32_t c = '1'; c <= (uint32_t)'9'; ++c) {
            const font_glyph_t *digit = font_glyph(k_fonts[i], c);
            HAC_CHECK(digit != NULL && zero != NULL && digit->x_advance == zero->x_advance);
            const int32_t over = -digit->y_offset - (int32_t)k_fonts[i]->cap_height;
            HAC_CHECK(over >= -1 && over <= 3);
        }
    }
}

// What stands about a line's middle is set by the font's height of a capital.
static void a_capital_is_as_high_as_the_font_says(void)
{
    size_t with_capitals = 0u;
    for (size_t i = 0u; i < COUNT_OF(k_fonts); ++i) {
        const font_glyph_t *flat = font_glyph(k_fonts[i], 'H');
        if (flat != NULL) {
            ++with_capitals;
            const int32_t over = -flat->y_offset - (int32_t)k_fonts[i]->cap_height;
            HAC_CHECK(over >= -1 && over <= 1);
        }
    }
    HAC_CHECK(with_capitals >= 13u);  // four of DejaVu's, nine of Roboto's
}

// How wide the first ink of a letter's row is, that many rows above the line it stands on.
static uint32_t upright_of(const font_t *f, uint32_t letter, int32_t above)
{
    const icon_t picture = picture_of_character(f, letter);
    const int32_t y = -font_glyph(f, letter)->y_offset - above;
    int32_t x = 0;
    while (x < picture.width && !picture_has(&picture, x, y)) {
        ++x;
    }
    uint32_t wide = 0u;
    while (x < picture.width && picture_has(&picture, x, y)) {
        ++x;
        ++wide;
    }
    return wide;
}

// Wherever between the panel's pixels it falls: in the device's name, "t" and "r" once stood a
// pixel thicker than "P". At a third of a capital's height these letters are their uprights alone.
static void the_uprights_of_a_font_are_of_one_thickness(void)
{
    static const char k_letters[] = "FHPThimnrt";
    size_t compared = 0u;
    for (size_t i = 0u; i < COUNT_OF(k_fonts); ++i) {
        const int32_t above = (int32_t)k_fonts[i]->cap_height / 3;
        uint32_t wide = 0u;
        for (const char *c = k_letters; *c != '\0'; ++c) {
            if (font_glyph(k_fonts[i], (uint32_t)*c) == NULL) {
                continue;
            }
            const uint32_t here = upright_of(k_fonts[i], (uint32_t)*c, above);
            wide = (wide == 0u) ? here : wide;
            HAC_CHECK_EQ_INT(here, wide);
            ++compared;
        }
    }
    HAC_CHECK(compared > 130u);
}

// How far the first ink of a row is from its left end, or from its right one.
static int32_t inset_of(const icon_t *picture, int32_t y, bool from_right)
{
    int32_t inset = 0;
    while (inset < picture->width &&
           !picture_has(picture, from_right ? picture->width - 1 - inset : inset, y)) {
        ++inset;
    }
    return inset;
}

// A percent's two rings are one, set down twice: its holes are, and from the upper left it is the
// same as from the lower right.
static void the_rings_of_a_percent_are_alike(void)
{
    size_t with_percents = 0u;
    for (size_t i = FIRST_ROBOTO; i < COUNT_OF(k_fonts); ++i) {
        const icon_t percent = picture_of_character(k_fonts[i], '%');
        if (percent.width == 0u) {
            continue;
        }
        ++with_percents;
        shape_t holes[PICTURE_SHAPES_MAX];
        HAC_CHECK_EQ_INT(picture_holes(&percent, holes), 2);
        HAC_CHECK(picture_boxes_alike(&percent, &holes[0], &holes[1]));
        for (int32_t y = 0; y < percent.height * 2 / 5; ++y) {
            HAC_CHECK_EQ_INT(inset_of(&percent, y, false),
                             inset_of(&percent, percent.height - 1 - y, true));
        }
    }
    // The units' six, two of 30 pixels, the titles' and the update's.
    HAC_CHECK_EQ_U64(with_percents, 10u);
}

// A point is as round as its box lets it be, and a colon is two of them; the bar's seconds have a
// colon alone.
static void a_point_is_even(void)
{
    static const uint32_t k_points[] = {'.', ':'};
    size_t with_points = 0u;
    for (size_t i = FIRST_ROBOTO; i < COUNT_OF(k_fonts); ++i) {
        const icon_t point = picture_of_character(k_fonts[i], '.');
        for (size_t p = 0u; p < COUNT_OF(k_points); ++p) {
            const icon_t picture = picture_of_character(k_fonts[i], k_points[p]);
            shape_t shapes[PICTURE_SHAPES_MAX];
            if (picture.width == 0u) {
                continue;
            }
            ++with_points;
            HAC_CHECK_EQ_INT(picture_uneven_across(&picture), 0);
            HAC_CHECK_EQ_INT(picture_uneven_down(&picture), 0);
            HAC_CHECK_EQ_INT(picture_shapes(&picture, shapes), (int32_t)p + 1);
            HAC_CHECK(point.width == 0u ||
                      (shapes[0].w == point.width && shapes[0].h == point.height));
            // A circle has more than three quarters of its box, a cross less.
            HAC_CHECK(4 * shapes[0].pixels >= 3 * shapes[0].w * shapes[0].h);
        }
    }
    HAC_CHECK(with_points >= 17u);
}

// The zero is the digit whose two walls are seen side by side: straight, and of one thickness.
static void a_large_zeros_walls_are_alike(void)
{
    static const struct {
        const font_t *font;
        int32_t wall;
    } k_zeros[] = {{&font_roboto_digits_108, 13}, {&font_roboto_digits_112, 14}};
    for (size_t i = 0u; i < COUNT_OF(k_zeros); ++i) {
        const icon_t zero = picture_of_character(k_zeros[i].font, '0');
        shape_t hole[PICTURE_SHAPES_MAX];
        HAC_CHECK_EQ_INT(picture_holes(&zero, hole), 1);
        HAC_CHECK_EQ_INT(hole[0].x, k_zeros[i].wall);
        HAC_CHECK_EQ_INT(zero.width - hole[0].x - hole[0].w, k_zeros[i].wall);
        HAC_CHECK_EQ_INT(picture_uneven_across(&zero), 0);
    }
}

// The degree's ring is a circle, as far as pixels go: the same from every side and corner.
static void the_ring_of_a_degree_is_round(void)
{
    size_t with_degrees = 0u;
    for (size_t i = 0u; i < COUNT_OF(k_fonts); ++i) {
        const icon_t ring = picture_of_character(k_fonts[i], 0xB0u);
        if (ring.width == 0u) {
            continue;
        }
        ++with_degrees;
        HAC_CHECK_EQ_INT(ring.height, ring.width);
        HAC_CHECK_EQ_INT(picture_uneven_across(&ring), 0);
        for (int32_t y = 0; y < ring.height && ring.height == ring.width; ++y) {
            for (int32_t x = 0; x < y; ++x) {
                HAC_CHECK(picture_has(&ring, x, y) == picture_has(&ring, y, x));
            }
        }
    }
    HAC_CHECK(with_degrees >= 10u);  // the units' six, the menu's, three of DejaVu's
}

int main(void)
{
    HAC_RUN(a_glyph_is_found_in_its_run);
    HAC_RUN(the_runs_of_every_font_rise);
    HAC_RUN(the_digits_of_a_font_are_as_wide);
    HAC_RUN(a_capital_is_as_high_as_the_font_says);
    HAC_RUN(the_uprights_of_a_font_are_of_one_thickness);
    HAC_RUN(the_rings_of_a_percent_are_alike);
    HAC_RUN(a_point_is_even);
    HAC_RUN(a_large_zeros_walls_are_alike);
    HAC_RUN(the_ring_of_a_degree_is_round);
    return hac_test_summary();
}
