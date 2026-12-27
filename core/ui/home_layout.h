// SPDX-License-Identifier: Apache-2.0
//
// Which reading stands where on the home screen, and how large: a const table
// (docs/adr/0056-themes-and-layouts-are-tables.md). The bar at the top is every layout's
// (ui/screen_home.h); a layout has what is under it.
//
// There are three (config/look.h), chosen in the menu (ui/screen_menu.h).
//
// Places are in pixels of a 960x540 frame. A smaller one shows a part of it.

#ifndef HAC_CORE_UI_HOME_LAYOUT_H
#define HAC_CORE_UI_HOME_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// How a reading is drawn: a headline has its word in a frame at the right, a cell under the
// number. Each has typefaces of its own (theme_t::reading).
typedef enum {
    HOME_HEADLINE = 0,
    HOME_CELL_SMALL,
    HOME_CELL_MEDIUM,
    HOME_CELL_LARGE,
    HOME_WIDGET_KIND_COUNT,
} home_widget_kind_t;

typedef struct {
    vm_field_t field;
    home_widget_kind_t kind;
    rect_t place;  // whatever the reading says is drawn within it
} home_widget_t;

typedef struct {
    const home_widget_t *widgets;
    size_t widget_count;
    const rect_t *rules;  // the lines between the widgets
    size_t rule_count;
} home_layout_t;

// What the layout shows of `air`, a bit `1u << quantity_t` for each.
uint32_t home_layout_quantities(const home_layout_t *layout, const air_sample_t *air);

// LAYOUT_CO2_LARGE: CO2 as the headline, the other four in a row under it.
// LAYOUT_CLIMATE_LARGE: temperature and humidity as headlines, the other three under them.
// LAYOUT_ALL_ALIKE: CO2 and IAQ, which have words, over the other three, all of one size.
extern const home_layout_t home_layouts[LAYOUT_COUNT];

// The one that is chosen.
const home_layout_t *home_layout_of(const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_HOME_LAYOUT_H
