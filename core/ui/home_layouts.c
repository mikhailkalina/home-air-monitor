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

// Every place is as wide as the widest thing its reading can say: the headline's number is
// "40000", which must clear the word's frame beside it, a cell's "warm" or "-40.0"
// (tests/unit/test_home_layouts.c). Each cell's text starts 14px right of its separator and
// keeps 12px clear of the next.

static const home_widget_t k_co2_large[] = {
    {VM_FIELD_CO2, HOME_HEADLINE, {.x = 20, .y = 61, .w = 920, .h = 205}},
    {VM_FIELD_TEMPERATURE, HOME_CELL, {.x = 20, .y = 269, .w = 218, .h = 189}},
    {VM_FIELD_HUMIDITY, HOME_CELL, {.x = 264, .y = 269, .w = 204, .h = 189}},
    {VM_FIELD_PRESSURE, HOME_CELL, {.x = 494, .y = 269, .w = 204, .h = 189}},
    {VM_FIELD_IAQ, HOME_CELL, {.x = 724, .y = 269, .w = 216, .h = 189}},
};

static const rect_t k_co2_large_rules[] = {
    {.x = 20, .y = 266, .w = 920, .h = 3},
    {.x = 249, .y = 282, .w = 3, .h = 160},
    {.x = 479, .y = 282, .w = 3, .h = 160},
    {.x = 709, .y = 282, .w = 3, .h = 160},
};

const home_layout_t home_layout_co2_large = {
    .widgets = k_co2_large,
    .widget_count = COUNT_OF(k_co2_large),
    .rules = k_co2_large_rules,
    .rule_count = COUNT_OF(k_co2_large_rules),
};
