// SPDX-License-Identifier: Apache-2.0
//
// Which reading stands where on the home screen, how large and drawn how: const tables, one
// for each style and layout (config/look.h, docs/adr/0060-styles-and-layouts.md). A layout
// says which readings are the large ones, a style what a screen of them looks like; neither
// has a place or a size without the other, so there are six tables and no two halves of one.
// The bar at the top is the same on all (ui/screen_home.h); a table has what is under it.
//
// Places are in pixels of a 960x540 frame. A smaller one shows a part of it. A typeface's
// size is part of the tables' arithmetic, and so is an icon's: tests/unit/test_home_layouts.c
// draws every table at its widest, in every language, and holds each reading to
// its place.

#ifndef HAC_CORE_UI_HOME_LAYOUT_H
#define HAC_CORE_UI_HOME_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "ui/fonts/font.h"
#include "ui/home_icons.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// Which end of it stands at a part's `x`.
typedef enum {
    HOME_LEFT = 0,
    HOME_RIGHT,
    HOME_AFTER_NAME,  // a word alone: right after the name, its unit and its mark, wherever `x` is
} home_side_t;

// Where a part of a reading stands, from the corner of the reading's place. `y` is the
// baseline of a name and of a number, and the middle of a word.
typedef struct {
    home_side_t side;
    uint16_t x;
    uint16_t y;
} home_spot_t;

// What a name is drawn with, sizes that go together.
typedef struct {
    const font_t *font;
    const font_t *unit;
    const icon_t *symbol;  // by quantity_t, before the name; NULL: none
    const icon_t *mark;    // by vm_mark_t, after the unit
    uint8_t gap;           // between two of these
} home_name_type_t;

// ... and a word: by its letters, by a face that says the same, or by both.
typedef struct {
    const font_t *font;  // NULL: the face alone, right after the name as a mark is
    const icon_t *face;  // by air_level_t, before the word; NULL: none
    uint8_t gap;         // between them
    // The black plate that a warning is knocked out of.
    uint8_t plate_h;
    uint8_t plate_pad;  // at either end
    uint8_t plate_radius;
} home_word_type_t;

// How a reading is drawn in its place.
typedef struct {
    home_spot_t name_at;
    const home_name_type_t *name;
    bool in_full;  // "Temperature", not "Temp."
    home_spot_t number_at;
    const font_t *number;
    const icon_t *state;  // by value_status_t: what stands in the number's place
    home_spot_t word_at;
    const home_word_type_t *word;  // NULL: for a reading that has none
} home_form_t;

typedef struct {
    vm_field_t field;
    const home_form_t *form;
    rect_t place;  // whatever the reading says is drawn within it
} home_widget_t;

// CHOICE: between two cards, across and down.
#define HOME_CARD_GAP 12

typedef struct {
    const home_widget_t *widgets;
    size_t widget_count;
    const rect_t *rules;  // the lines between the widgets
    size_t rule_count;
    bool cards;  // each place is a white card on a grey ground
} home_layout_t;

// What the layout shows of `air`, a bit `1u << quantity_t` for each. It is the layout's, and
// the same in every style: what a redraw is worth goes by it (app/update_policy.h).
uint32_t home_layout_quantities(const home_layout_t *layout, const air_sample_t *air);

// LAYOUT_AIR: CO2 and IAQ large, the other three small.
// LAYOUT_CLIMATE: temperature and humidity large, the other three small.
extern const home_layout_t home_layouts[STYLE_COUNT][LAYOUT_COUNT];

// The one that is chosen.
const home_layout_t *home_layout_of(const look_t *look);

// The reading that a finger at (x, y) is on, under the bar: the one whose place is the nearest, for
// a finger between two of them means one all the same.
vm_field_t home_layout_field_at(const home_layout_t *layout, uint16_t x, uint16_t y);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_HOME_LAYOUT_H
