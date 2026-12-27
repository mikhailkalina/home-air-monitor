// SPDX-License-Identifier: Apache-2.0
//
// DejaVu Sans, rasterized to the font_t format at the sizes the screens use
// (core/ui/screen_home.c, apps/slideshow/). DejaVu is a permissively licensed (Bitstream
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

// The screens' texts: ASCII, "°", "₂" and "Ω".
extern const font_t font_dejavu_sans_32;
extern const font_t font_dejavu_sans_40;
extern const font_t font_dejavu_sans_48;

// Digits and what else a number is written with, alone: a cell's reading, in each layout of
// the home screen (core/ui/home_layout.h), and a headline's.
extern const font_t font_dejavu_sans_digits_88;
extern const font_t font_dejavu_sans_digits_108;
extern const font_t font_dejavu_sans_digits_116;
extern const font_t font_dejavu_sans_digits_200;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_FONTS_FONT_DEJAVU_SANS_H
