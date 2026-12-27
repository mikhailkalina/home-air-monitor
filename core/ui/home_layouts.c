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
// languages to come and in every unit (docs/phase-6-ui.md): CO2's number is "40000", which as
// a headline must clear the word's frame beside it, another's "-40.0", "1100", "29.92" or its
// name with the unit and a mark (tests/unit/test_home_layouts.c). So the columns are not
// equal. Each one's text starts 11px right of its separator and keeps 12px clear of the next.

static const home_widget_t k_co2_large[] = {
    {VM_FIELD_CO2, HOME_HEADLINE, {.x = 20, .y = 61, .w = 920, .h = 232}},
    {VM_FIELD_TEMPERATURE, HOME_CELL_SMALL, {.x = 20, .y = 312, .w = 223, .h = 210}},
    {VM_FIELD_HUMIDITY, HOME_CELL_SMALL, {.x = 269, .y = 312, .w = 207, .h = 210}},
    {VM_FIELD_PRESSURE, HOME_CELL_SMALL, {.x = 502, .y = 312, .w = 248, .h = 210}},
    {VM_FIELD_IAQ, HOME_CELL_SMALL, {.x = 776, .y = 312, .w = 164, .h = 210}},
};

static const rect_t k_co2_large_rules[] = {
    {.x = 20, .y = 296, .w = 920, .h = 3},
    {.x = 255, .y = 312, .w = 3, .h = 210},
    {.x = 488, .y = 312, .w = 3, .h = 210},
    {.x = 762, .y = 312, .w = 3, .h = 210},
};

static const home_widget_t k_climate_large[] = {
    {VM_FIELD_TEMPERATURE, HOME_HEADLINE, {.x = 20, .y = 61, .w = 515, .h = 239}},
    {VM_FIELD_HUMIDITY, HOME_HEADLINE, {.x = 561, .y = 61, .w = 379, .h = 239}},
    {VM_FIELD_CO2, HOME_CELL_MEDIUM, {.x = 20, .y = 330, .w = 347, .h = 192}},
    {VM_FIELD_PRESSURE, HOME_CELL_MEDIUM, {.x = 393, .y = 330, .w = 310, .h = 192}},
    {VM_FIELD_IAQ, HOME_CELL_MEDIUM, {.x = 729, .y = 330, .w = 211, .h = 192}},
};

static const rect_t k_climate_large_rules[] = {
    {.x = 20, .y = 314, .w = 920, .h = 3},
    {.x = 547, .y = 74, .w = 3, .h = 227},
    {.x = 379, .y = 330, .w = 3, .h = 192},
    {.x = 715, .y = 330, .w = 3, .h = 192},
};

static const home_widget_t k_all_alike[] = {
    {VM_FIELD_CO2, HOME_CELL_LARGE, {.x = 20, .y = 75, .w = 521, .h = 211}},
    {VM_FIELD_IAQ, HOME_CELL_LARGE, {.x = 567, .y = 75, .w = 373, .h = 211}},
    {VM_FIELD_TEMPERATURE, HOME_CELL_LARGE, {.x = 20, .y = 312, .w = 305, .h = 210}},
    {VM_FIELD_HUMIDITY, HOME_CELL_LARGE, {.x = 351, .y = 312, .w = 226, .h = 210}},
    {VM_FIELD_PRESSURE, HOME_CELL_LARGE, {.x = 603, .y = 312, .w = 337, .h = 210}},
};

static const rect_t k_all_alike_rules[] = {
    {.x = 20, .y = 298, .w = 920, .h = 3},
    {.x = 553, .y = 75, .w = 3, .h = 211},
    {.x = 337, .y = 312, .w = 3, .h = 210},
    {.x = 589, .y = 312, .w = 3, .h = 210},
};

#define LAYOUT(table)                          \
    {                                          \
        .widgets = (table),                    \
        .widget_count = COUNT_OF(table),       \
        .rules = table##_rules,                \
        .rule_count = COUNT_OF(table##_rules), \
    }

const home_layout_t home_layouts[LAYOUT_COUNT] = {
    [LAYOUT_CO2_LARGE] = LAYOUT(k_co2_large),
    [LAYOUT_CLIMATE_LARGE] = LAYOUT(k_climate_large),
    [LAYOUT_ALL_ALIKE] = LAYOUT(k_all_alike),
};

const home_layout_t *home_layout_of(const look_t *look)
{
    return &home_layouts[look->chosen[LOOK_LAYOUT]];
}
