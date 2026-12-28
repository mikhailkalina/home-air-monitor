// SPDX-License-Identifier: Apache-2.0
//
// The bitmap font format gfx.c renders. A font has the characters it is wanted for, as
// runs of codepoints, each character with a 1bpp bitmap (MSB-first, every row padded to a
// byte) plus the metrics needed to place it on the baseline and advance the cursor. There
// is no vector data and no hinting: everything is pre-rasterized at the size it was
// generated for, which is what keeps gfx_draw_text() cheap enough to call on every redraw.
//
// See apps/tools/font_gen/generate_fonts.py for how the fonts under
// core/ui/fonts/*.generated.c are produced.

#ifndef HAC_CORE_UI_FONTS_FONT_H
#define HAC_CORE_UI_FONTS_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t width;           // bitmap width in pixels; 0 for a glyph with no ink (space)
    uint8_t height;          // bitmap height in pixels
    int8_t x_offset;         // added to the cursor to get the bitmap's left edge
    uint8_t x_advance;       // distance the cursor moves after this glyph
    int16_t y_offset;        // added to the baseline y to get the bitmap's top edge
    uint32_t bitmap_offset;  // byte offset of this glyph's rows in bitmap_data
} font_glyph_t;

// The codepoints [first, first + count).
typedef struct {
    uint16_t first;
    uint16_t count;
} font_range_t;

typedef struct {
    const char *name;
    uint8_t line_height;  // recommended distance between successive baselines
    uint8_t cap_height;   // of a capital and of a digit, above the baseline
    uint8_t range_count;
    const font_range_t *ranges;  // rising, none touching the next
    const font_glyph_t *glyphs;  // of the first range, then of the second, ...
    const uint8_t *bitmap_data;  // every glyph's rows, back to back
} font_t;

// The glyph of `codepoint`, or NULL when the font has none.
const font_glyph_t *font_glyph(const font_t *font, uint32_t codepoint);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_FONTS_FONT_H
