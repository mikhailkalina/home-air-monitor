// SPDX-License-Identifier: Apache-2.0

#include "ui/home_layout.h"

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

uint32_t home_layout_quantities(const home_layout_t *layout, const air_sample_t *air)
{
    uint32_t quantities = 0u;
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        quantities |= 1u << view_model_quantity(layout->widgets[i].field, air);
    }
    return quantities;
}

// Every place is as wide as the widest thing its reading can say, in the widest of the
// languages to come (docs/phase-6-ui.md): the headline's number is "40000", which must clear
// the word's frame beside it, a cell's "-40.0", "1100" or its name with the unit and a mark
// (tests/unit/test_home_layouts.c). So the columns are not equal. Each cell's text starts
// 11px right of its separator and keeps 12px clear of the next.

static const home_widget_t k_co2_large[] = {
    {VM_FIELD_CO2, HOME_HEADLINE, {.x = 20, .y = 61, .w = 920, .h = 232}},
    {VM_FIELD_TEMPERATURE, HOME_CELL, {.x = 20, .y = 312, .w = 223, .h = 210}},
    {VM_FIELD_HUMIDITY, HOME_CELL, {.x = 269, .y = 312, .w = 207, .h = 210}},
    {VM_FIELD_PRESSURE, HOME_CELL, {.x = 502, .y = 312, .w = 248, .h = 210}},
    {VM_FIELD_IAQ, HOME_CELL, {.x = 776, .y = 312, .w = 164, .h = 210}},
};

static const rect_t k_co2_large_rules[] = {
    {.x = 20, .y = 296, .w = 920, .h = 3},
    {.x = 255, .y = 312, .w = 3, .h = 210},
    {.x = 488, .y = 312, .w = 3, .h = 210},
    {.x = 762, .y = 312, .w = 3, .h = 210},
};

const home_layout_t home_layout_co2_large = {
    .widgets = k_co2_large,
    .widget_count = COUNT_OF(k_co2_large),
    .rules = k_co2_large_rules,
    .rule_count = COUNT_OF(k_co2_large_rules),
};
