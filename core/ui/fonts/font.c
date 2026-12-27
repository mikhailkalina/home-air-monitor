// SPDX-License-Identifier: Apache-2.0

#include "ui/fonts/font.h"

#include <stddef.h>

const font_glyph_t *font_glyph(const font_t *font, uint32_t codepoint)
{
    const font_glyph_t *glyphs = font->glyphs;
    for (uint8_t i = 0u; i < font->range_count; ++i) {
        const font_range_t *r = &font->ranges[i];
        if (codepoint < r->first) {
            return NULL;
        }
        if (codepoint - r->first < r->count) {
            return &glyphs[codepoint - r->first];
        }
        glyphs += r->count;
    }
    return NULL;
}
