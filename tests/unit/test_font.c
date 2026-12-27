// SPDX-License-Identifier: Apache-2.0
//
// core/ui/fonts/font.c: a character's glyph among a font's runs of codepoints; and of the
// generated fonts what the lookup relies on, that their runs rise and do not touch.

#include "ui/fonts/font.h"

#include <stddef.h>
#include <stdint.h>

#include "hac_test.h"
#include "ui/fonts/font_dejavu_sans.h"

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

static const font_t *const k_fonts[] = {&font_dejavu_sans_16,        &font_dejavu_sans_32,
                                        &font_dejavu_sans_40,        &font_dejavu_sans_48,
                                        &font_dejavu_sans_digits_88, &font_dejavu_sans_digits_200};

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

// A digit gives way to another in its place: every one of a font is as wide.
static void the_digits_of_a_font_are_as_wide(void)
{
    for (size_t i = 0u; i < COUNT_OF(k_fonts); ++i) {
        const font_glyph_t *zero = font_glyph(k_fonts[i], '0');
        HAC_CHECK(zero != NULL);
        for (uint32_t c = '1'; c <= (uint32_t)'9'; ++c) {
            const font_glyph_t *digit = font_glyph(k_fonts[i], c);
            HAC_CHECK(digit != NULL && zero != NULL && digit->x_advance == zero->x_advance);
        }
    }
}

int main(void)
{
    HAC_RUN(a_glyph_is_found_in_its_run);
    HAC_RUN(the_runs_of_every_font_rise);
    HAC_RUN(the_digits_of_a_font_are_as_wide);
    return hac_test_summary();
}
