// SPDX-License-Identifier: Apache-2.0
//
// The typeface of the home screen, in every style (core/ui/home_layouts.c), of the menu and of
// the page of its languages: Roboto, rasterized by apps/tools/font_gen/generate_fonts.py from
// third_party/fonts/roboto/. Each font has only the characters that are written with it, in
// all the languages (core/ui/languages.c); the other screens are in DejaVu Sans.

#ifndef HAC_CORE_UI_FONTS_FONT_ROBOTO_H
#define HAC_CORE_UI_FONTS_FONT_ROBOTO_H

#include "ui/fonts/font.h"

#ifdef __cplusplus
extern "C" {
#endif

// Names, words and the title; the menu's in 32, and its pages' titles in 40.
extern const font_t font_roboto_text_30;
extern const font_t font_roboto_text_32;
extern const font_t font_roboto_text_36;
extern const font_t font_roboto_text_38;
extern const font_t font_roboto_text_40;
extern const font_t font_roboto_text_42;

// Units, lighter and a little smaller than the name they stand beside.
extern const font_t font_roboto_unit_28;
extern const font_t font_roboto_unit_30;
extern const font_t font_roboto_unit_33;
extern const font_t font_roboto_unit_35;
extern const font_t font_roboto_unit_37;
extern const font_t font_roboto_unit_39;

// Digits, all of one advance, and what else a number is written with.
extern const font_t font_roboto_digits_108;
extern const font_t font_roboto_digits_112;
extern const font_t font_roboto_digits_118;
extern const font_t font_roboto_digits_150;
extern const font_t font_roboto_digits_162;
extern const font_t font_roboto_digits_172;
extern const font_t font_roboto_narrow_82;

// The bar's: the time, and the percentage, each digit in the middle of 18 px so that the
// battery's full part ends between two of them.
extern const font_t font_roboto_time_40;
extern const font_t font_roboto_percent_28;

// The firmware's version, which may be of any ASCII, and the menu's word for it: as light as
// a unit.
extern const font_t font_roboto_version_30;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_FONTS_FONT_ROBOTO_H
