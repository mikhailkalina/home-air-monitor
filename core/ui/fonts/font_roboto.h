// SPDX-License-Identifier: Apache-2.0
//
// The typeface of every screen of the product's: Roboto, rasterized by
// apps/tools/font_gen/generate_fonts.py from third_party/fonts/roboto/. Each font has only the
// characters that are written with it, in all the languages (core/ui/languages.c).

#ifndef HAC_CORE_UI_FONTS_FONT_ROBOTO_H
#define HAC_CORE_UI_FONTS_FONT_ROBOTO_H

#include "ui/fonts/font.h"

#ifdef __cplusplus
extern "C" {
#endif

// Names and words; the menu's names and buttons in 32; in 40 its pages' titles, an
// update's and an empty cell's, and why an update has stopped.
extern const font_t font_roboto_text_30;
extern const font_t font_roboto_text_32;
extern const font_t font_roboto_text_36;
extern const font_t font_roboto_text_38;
extern const font_t font_roboto_text_40;
extern const font_t font_roboto_text_42;

// What a line of the menu says of the page behind it, and the firmware's version; the small lines
// of an update's and an empty cell's screens; the names on the diagnostics screen.
extern const font_t font_roboto_value_30;

// What the diagnostics screen says beside those names, lighter: ASCII.
extern const font_t font_roboto_diag_30;

// How much of an update is written: that line, its digits and "%".
extern const font_t font_roboto_written_56;

// The card's page (ui/screen_card.h): what stands in the place of its number, that number's unit,
// and what is asked before the card is given up.
extern const font_t font_roboto_text_48;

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

// The bar's: the time, its seconds, and the percentage, each digit in the middle of 18 px so that
// the battery's full part ends between two of them.
extern const font_t font_roboto_time_40;
extern const font_t font_roboto_seconds_28;
extern const font_t font_roboto_percent_28;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_FONTS_FONT_ROBOTO_H
