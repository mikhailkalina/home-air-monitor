// SPDX-License-Identifier: Apache-2.0
//
// DejaVu Sans, rasterized to the font_t format at the sizes that the slideshow, the bench
// and the screens but the home one and the menu use. DejaVu is a permissively licensed (Bitstream
// Vera-derived) typeface; the source TTF and its license are vendored under
// third_party/fonts/dejavu-sans/, and the dependency is recorded in
// THIRD_PARTY_NOTICES.md.
//
// Which characters each has is in apps/tools/font_gen/generate_fonts.py, which
// regenerates them.

#ifndef HAC_CORE_UI_FONTS_FONT_DEJAVU_SANS_H
#define HAC_CORE_UI_FONTS_FONT_DEJAVU_SANS_H

#include "ui/fonts/font.h"

#ifdef __cplusplus
extern "C" {
#endif

// ASCII. Small: the slideshow's caption and the test card.
extern const font_t font_dejavu_sans_16;

// The screens' texts: ASCII, "°", "₂" and "Ω"; in 32 and 48 what an update's screen and an
// empty cell's say in every language as well (core/ui/languages.c).
extern const font_t font_dejavu_sans_32;
extern const font_t font_dejavu_sans_40;
extern const font_t font_dejavu_sans_48;

// Digits and what else a number is written with, alone: the power probe's counter.
extern const font_t font_dejavu_sans_digits_88;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_FONTS_FONT_DEJAVU_SANS_H
