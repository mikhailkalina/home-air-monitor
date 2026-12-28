// SPDX-License-Identifier: Apache-2.0
//
// core/ui/fonts/font.c: a character's glyph among a font's runs of codepoints; and of the
// generated fonts what the lookup relies on, that their runs rise and do not touch.

#include "ui/fonts/font.h"

#include <stddef.h>
#include <stdint.h>

#include "hac_test.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/fonts/font_roboto.h"

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

// Those with digits first.
static const font_t *const k_fonts[] = {
    &font_dejavu_sans_16,    &font_dejavu_sans_32,        &font_dejavu_sans_40,
    &font_dejavu_sans_48,    &font_dejavu_sans_digits_88, &font_roboto_digits_108,
    &font_roboto_digits_112, &font_roboto_digits_118,     &font_roboto_digits_150,
    &font_roboto_digits_162, &font_roboto_digits_172,     &font_roboto_narrow_82,
    &font_roboto_time_40,    &font_roboto_percent_30,     &font_roboto_text_30,
    &font_roboto_text_32,    &font_roboto_text_36,        &font_roboto_text_38,
    &font_roboto_text_40,    &font_roboto_text_42,        &font_roboto_unit_28,
    &font_roboto_unit_30,    &font_roboto_unit_33,        &font_roboto_unit_35,
    &font_roboto_unit_37,    &font_roboto_unit_39};
#define WITH_DIGITS 14u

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

int main(void)
{
    HAC_RUN(a_glyph_is_found_in_its_run);
    HAC_RUN(the_runs_of_every_font_rise);
    HAC_RUN(the_digits_of_a_font_are_as_wide);
    HAC_RUN(a_capital_is_as_high_as_the_font_says);
    return hac_test_summary();
}
