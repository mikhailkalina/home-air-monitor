// SPDX-License-Identifier: Apache-2.0
//
// How the home screen looks, apart from what it says (ui/view_model.h) and where things
// stand (ui/home_layout.h): a const table of inks, typefaces and marks, each by its role
// (docs/adr/0056-themes-and-layouts-are-tables.md). It is a designer's alone: nothing here
// decides what is shown, and no theme can leave a status out -- each has an ink and a mark.
//
// A typeface's size is part of the layout's arithmetic: tests/unit/test_home_layouts.c draws
// every layout in every theme at its widest and holds each reading to its place.

#ifndef HAC_CORE_UI_THEME_H
#define HAC_CORE_UI_THEME_H

#include <stdint.h>

#include "domain/measurement.h"
#include "ui/fonts/font.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// A picture in one ink, as gfx_blit_glyph1bpp() takes it: MSB first, each row padded to a
// byte. A clear bit leaves what is under it.
typedef struct {
    uint8_t width;
    uint8_t height;
    const uint8_t *bits;
} icon_t;

typedef struct {
    uint8_t paper;  // the ground, and what is knocked out of a solid block
    uint8_t text;   // what counts: a word, a sign, a solid block
    uint8_t quiet;  // names, units, rules and frames
    uint8_t faint;  // a weaker claim than text: a link that is down
    // A number's, or its stand-in's, by its status. Lighter is a weaker claim: a stale
    // number is visibly fainter than a fresh one before anything is read.
    uint8_t number[VAL_STATUS_COUNT];
} theme_inks_t;

typedef struct {
    const font_t *bar;     // the status bar and the footer
    const font_t *name;    // a cell's name and the line under its number
    const font_t *number;  // a cell's number
    const font_t *large_name;
    const font_t *large_number;
    const font_t *large_word;  // the word in the frame beside a large number
} theme_fonts_t;

typedef struct {
    theme_inks_t ink;
    theme_fonts_t font;
    icon_t mark[VM_MARK_COUNT];  // squares of one size; none for VM_MARK_NONE alone
    icon_t touch;                // a finger that taps
} theme_t;

// Black on white, DejaVu Sans.
extern const theme_t theme_ordinary;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_THEME_H
