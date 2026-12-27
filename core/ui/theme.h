// SPDX-License-Identifier: Apache-2.0
//
// How the home screen looks, apart from what it says (ui/view_model.h) and where things
// stand (ui/home_layout.h): a const table of inks, typefaces and icons, each by its role
// (docs/adr/0056-themes-and-layouts-are-tables.md). It is a designer's alone: nothing here
// decides what is shown, and no theme can leave a status out -- each number has an ink, and
// what has none an icon (docs/adr/0057-the-home-screen-in-icons.md).
//
// A typeface's size is part of the layout's arithmetic, and so is an icon's:
// tests/unit/test_home_layouts.c draws every layout in every theme at its widest and holds
// each reading to its place.

#ifndef HAC_CORE_UI_THEME_H
#define HAC_CORE_UI_THEME_H

#include <stdint.h>

#include "domain/measurement.h"
#include "ui/fonts/font.h"
#include "ui/home_layout.h"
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
    uint8_t text;   // what counts: a word, an icon, a solid block
    uint8_t quiet;  // names, units, rules and frames
    // A number's, or the icon's in its place, by its status. A stale number is visibly
    // fainter than a fresh one before anything is read.
    uint8_t number[VAL_STATUS_COUNT];
} theme_inks_t;

typedef struct {
    const font_t *bar;      // the bar's title and time
    const font_t *battery;  // the percentage in the battery's icon: digits alone
} theme_fonts_t;

// A reading, drawn as one of the layouts' kinds.
typedef struct {
    const font_t *name;    // and unit
    const font_t *number;  // digits, "-", "+", "." and "?" alone
    const font_t *word;
    const icon_t *mark;  // VM_MARK_COUNT of them: the set of theme_icons_t for its name's size
} theme_reading_t;

typedef struct {
    // Beside a name, squares of one size; none for VM_MARK_NONE.
    icon_t mark[VM_MARK_COUNT];
    icon_t large_mark[VM_MARK_COUNT];
    // In a number's place, as high as its digits; none for VAL_OK and VAL_STALE.
    icon_t state[HOME_WIDGET_KIND_COUNT][VAL_STATUS_COUNT];
    // The bar's.
    icon_t updated;              // before the time: of the last reading, not of now
    icon_t usb[USB_LINK_COUNT];  // none for USB_LINK_NONE
    icon_t touch[2];             // whether it works
    icon_t broker[VM_BROKER_COUNT];
    icon_t wifi[VM_WIFI_COUNT];
    icon_t battery;  // an empty one
    // All of its size, and over it: how much of it is full, none for an empty one, and what
    // stands in the percentage's place. Where it is full, that is knocked out.
    icon_t charge[BATTERY_BARS + 1u];
    icon_t bolt;       // on USB
    icon_t no_charge;  // the percentage is not known
} theme_icons_t;

typedef struct {
    theme_inks_t ink;
    theme_fonts_t font;
    theme_reading_t reading[HOME_WIDGET_KIND_COUNT];
    const theme_icons_t *icon;
} theme_t;

// Black on white, DejaVu Sans.
extern const theme_t theme_ordinary;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_THEME_H
