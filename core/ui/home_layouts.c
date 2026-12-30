// SPDX-License-Identifier: Apache-2.0

#include "ui/home_layout.h"

#include <stdint.h>

#include "ui/fonts/font_roboto.h"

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
// languages (ui/language.h) and in every unit: CO2's number is "40000", another's
// "-40.0", "1100", "29.92" or its name with the unit and a mark, and a word "Schlecht!" on its
// plate. So the columns are not equal, and one size of a place serves every language.

// --- what names and words are drawn with -----------------------------------------------

static const home_name_type_t k_name_32 = {.font = &font_roboto_text_32,
                                           .unit = &font_roboto_unit_30,
                                           .symbol = home_icons.symbol_34,
                                           .mark = home_icons.mark_28,
                                           .gap = 10};
static const home_name_type_t k_name_36 = {.font = &font_roboto_text_36,
                                           .unit = &font_roboto_unit_33,
                                           .symbol = home_icons.symbol_40,
                                           .mark = home_icons.mark_34,
                                           .gap = 11};
static const home_name_type_t k_name_40 = {.font = &font_roboto_text_40,
                                           .unit = &font_roboto_unit_37,
                                           .symbol = home_icons.symbol_40,
                                           .mark = home_icons.mark_34,
                                           .gap = 12};
static const home_name_type_t k_name_42 = {.font = &font_roboto_text_42,
                                           .unit = &font_roboto_unit_39,
                                           .symbol = home_icons.symbol_40,
                                           .mark = home_icons.mark_34,
                                           .gap = 13};
// Without a symbol: the list's.
static const home_name_type_t k_plain_name_30 = {.font = &font_roboto_text_30,
                                                 .unit = &font_roboto_unit_28,
                                                 .mark = home_icons.mark_28,
                                                 .gap = 9};
static const home_name_type_t k_plain_name_38 = {.font = &font_roboto_text_38,
                                                 .unit = &font_roboto_unit_35,
                                                 .mark = home_icons.mark_34,
                                                 .gap = 12};

static const home_word_type_t k_word_30 = {
    .font = &font_roboto_text_30, .plate_h = 47, .plate_pad = 15, .plate_radius = 13};
static const home_word_type_t k_word_36 = {
    .font = &font_roboto_text_36, .plate_h = 56, .plate_pad = 18, .plate_radius = 15};
static const home_word_type_t k_word_40 = {
    .font = &font_roboto_text_40, .plate_h = 62, .plate_pad = 20, .plate_radius = 15};
// With a face: the cards'.
static const home_word_type_t k_face_word_32 = {.font = &font_roboto_text_32,
                                                .face = home_icons.face_32,
                                                .gap = 10,
                                                .plate_h = 50,
                                                .plate_pad = 16,
                                                .plate_radius = 23};
// A face alone, in black when it warns: where a word would take the number's room.
static const home_word_type_t k_face_32 = {
    .face = home_icons.face_32, .plate_h = 44, .plate_pad = 6, .plate_radius = 22};

// --- STYLE_CARDS -----------------------------------------------------------------------
//
// The cards stand 16 px from the bar and the frame's edges, HOME_CARD_GAP from each other. In
// each the name and the number begin 24 px from its left, and the capitals of the one are as
// far from its top as the other from its bottom, 28 px.

static const home_form_t k_cards_co2_half = {.name_at = {HOME_LEFT, 24, 54},
                                             .name = &k_name_36,
                                             .number_at = {HOME_LEFT, 24, 208},
                                             .number = &font_roboto_digits_162,
                                             .state = home_icons.state_110,
                                             .word_at = {HOME_RIGHT, 476, 41},
                                             .word = &k_face_word_32};
static const home_form_t k_cards_iaq_half = {.name_at = {HOME_LEFT, 24, 54},
                                             .name = &k_name_36,
                                             .number_at = {HOME_LEFT, 24, 208},
                                             .number = &font_roboto_digits_162,
                                             .state = home_icons.state_110,
                                             .word_at = {HOME_RIGHT, 392, 41},
                                             .word = &k_face_word_32};
static const home_form_t k_cards_third = {.name_at = {HOME_LEFT, 24, 51},
                                          .name = &k_name_32,
                                          .number_at = {HOME_LEFT, 24, 160},
                                          .number = &font_roboto_digits_108,
                                          .state = home_icons.state_72};

static const home_widget_t k_cards_air[] = {
    {VM_FIELD_CO2, &k_cards_co2_half, {.x = 16, .y = 88, .w = 500, .h = 236}},
    {VM_FIELD_IAQ, &k_cards_iaq_half, {.x = 528, .y = 88, .w = 416, .h = 236}},
    {VM_FIELD_TEMPERATURE, &k_cards_third, {.x = 16, .y = 336, .w = 304, .h = 188}},
    {VM_FIELD_HUMIDITY, &k_cards_third, {.x = 332, .y = 336, .w = 272, .h = 188}},
    {VM_FIELD_PRESSURE, &k_cards_third, {.x = 616, .y = 336, .w = 328, .h = 188}},
};

static const home_form_t k_cards_climate_half = {.name_at = {HOME_LEFT, 24, 54},
                                                 .name = &k_name_36,
                                                 .in_full = true,
                                                 .number_at = {HOME_LEFT, 24, 208},
                                                 .number = &font_roboto_digits_172,
                                                 .state = home_icons.state_130};
static const home_form_t k_cards_climate_third = {.name_at = {HOME_LEFT, 24, 51},
                                                  .name = &k_name_32,
                                                  .number_at = {HOME_LEFT, 24, 160},
                                                  .number = &font_roboto_digits_112,
                                                  .state = home_icons.state_72,
                                                  .word_at = {HOME_AFTER_NAME, 0, 40},
                                                  .word = &k_face_32};

static const home_widget_t k_cards_climate[] = {
    {VM_FIELD_TEMPERATURE, &k_cards_climate_half, {.x = 16, .y = 88, .w = 500, .h = 236}},
    {VM_FIELD_HUMIDITY, &k_cards_climate_half, {.x = 528, .y = 88, .w = 416, .h = 236}},
    {VM_FIELD_CO2, &k_cards_climate_third, {.x = 16, .y = 336, .w = 340, .h = 188}},
    {VM_FIELD_PRESSURE, &k_cards_climate_third, {.x = 368, .y = 336, .w = 312, .h = 188}},
    {VM_FIELD_IAQ, &k_cards_climate_third, {.x = 692, .y = 336, .w = 252, .h = 188}},
};

// --- STYLE_LINES -----------------------------------------------------------------------

static const home_form_t k_lines_half = {.name_at = {HOME_LEFT, 0, 62},
                                         .name = &k_name_42,
                                         .number_at = {HOME_LEFT, 0, 210},
                                         .number = &font_roboto_digits_150,
                                         .state = home_icons.state_110,
                                         .word_at = {HOME_AFTER_NAME, 0, 47},
                                         .word = &k_word_40};
static const home_form_t k_lines_third = {.name_at = {HOME_LEFT, 0, 54},
                                          .name = &k_name_32,
                                          .number_at = {HOME_LEFT, 0, 158},
                                          .number = &font_roboto_digits_108,
                                          .state = home_icons.state_72};

static const home_widget_t k_lines_air[] = {
    {VM_FIELD_CO2, &k_lines_half, {.x = 32, .y = 76, .w = 478, .h = 240}},
    {VM_FIELD_IAQ, &k_lines_half, {.x = 548, .y = 76, .w = 380, .h = 240}},
    {VM_FIELD_TEMPERATURE, &k_lines_third, {.x = 32, .y = 336, .w = 280, .h = 184}},
    {VM_FIELD_HUMIDITY, &k_lines_third, {.x = 350, .y = 336, .w = 237, .h = 184}},
    {VM_FIELD_PRESSURE, &k_lines_third, {.x = 622, .y = 336, .w = 306, .h = 184}},
};
static const rect_t k_lines_air_rules[] = {
    {.x = 32, .y = 318, .w = 896, .h = 2},
    {.x = 528, .y = 101, .w = 2, .h = 189},
    {.x = 325, .y = 352, .w = 2, .h = 148},
    {.x = 597, .y = 352, .w = 2, .h = 148},
};

static const home_form_t k_lines_climate_half = {.name_at = {HOME_LEFT, 0, 62},
                                                 .name = &k_name_40,
                                                 .in_full = true,
                                                 .number_at = {HOME_LEFT, 0, 206},
                                                 .number = &font_roboto_digits_172,
                                                 .state = home_icons.state_130};
static const home_form_t k_lines_climate_third = {.name_at = {HOME_LEFT, 0, 54},
                                                  .name = &k_name_32,
                                                  .number_at = {HOME_LEFT, 0, 158},
                                                  .number = &font_roboto_digits_118,
                                                  .state = home_icons.state_72,
                                                  .word_at = {HOME_AFTER_NAME, 0, 43},
                                                  .word = &k_face_32};

static const home_widget_t k_lines_climate[] = {
    {VM_FIELD_TEMPERATURE, &k_lines_climate_half, {.x = 32, .y = 76, .w = 438, .h = 240}},
    {VM_FIELD_HUMIDITY, &k_lines_climate_half, {.x = 530, .y = 76, .w = 398, .h = 240}},
    {VM_FIELD_CO2, &k_lines_climate_third, {.x = 32, .y = 336, .w = 319, .h = 184}},
    {VM_FIELD_PRESSURE, &k_lines_climate_third, {.x = 390, .y = 336, .w = 285, .h = 184}},
    {VM_FIELD_IAQ, &k_lines_climate_third, {.x = 713, .y = 336, .w = 215, .h = 184}},
};
static const rect_t k_lines_climate_rules[] = {
    {.x = 32, .y = 318, .w = 896, .h = 2},
    {.x = 499, .y = 101, .w = 2, .h = 189},
    {.x = 368, .y = 352, .w = 2, .h = 148},
    {.x = 691, .y = 352, .w = 2, .h = 148},
};

// --- STYLE_LIST ------------------------------------------------------------------------

// Three rows, 144 px apart; CO2 and IAQ have their word under the name.
static const home_form_t k_list_row = {.name_at = {HOME_LEFT, 0, 80},
                                       .name = &k_plain_name_30,
                                       .number_at = {HOME_RIGHT, 415, 98},
                                       .number = &font_roboto_narrow_82,
                                       .state = home_icons.state_60};
static const home_form_t k_list_row_with_word = {.name_at = {HOME_LEFT, 0, 61},
                                                 .name = &k_plain_name_30,
                                                 .number_at = {HOME_RIGHT, 415, 98},
                                                 .number = &font_roboto_narrow_82,
                                                 .state = home_icons.state_60,
                                                 .word_at = {HOME_LEFT, 0, 93},
                                                 .word = &k_word_30};

static const home_form_t k_list_half = {.name_at = {HOME_LEFT, 4, 47},
                                        .name = &k_plain_name_38,
                                        .number_at = {HOME_LEFT, 1, 175},
                                        .number = &font_roboto_digits_150,
                                        .state = home_icons.state_110,
                                        .word_at = {HOME_RIGHT, 413, 34},
                                        .word = &k_word_36};

static const home_widget_t k_list_air[] = {
    {VM_FIELD_CO2, &k_list_half, {.x = 32, .y = 90, .w = 414, .h = 208}},
    {VM_FIELD_IAQ, &k_list_half, {.x = 32, .y = 304, .w = 414, .h = 208}},
    {VM_FIELD_TEMPERATURE, &k_list_row, {.x = 513, .y = 90, .w = 415, .h = 140}},
    {VM_FIELD_HUMIDITY, &k_list_row, {.x = 513, .y = 234, .w = 415, .h = 140}},
    {VM_FIELD_PRESSURE, &k_list_row, {.x = 513, .y = 378, .w = 415, .h = 140}},
};

static const home_form_t k_list_climate_half = {.name_at = {HOME_LEFT, 4, 47},
                                                .name = &k_plain_name_38,
                                                .in_full = true,
                                                .number_at = {HOME_LEFT, 1, 175},
                                                .number = &font_roboto_digits_150,
                                                .state = home_icons.state_110};

static const home_widget_t k_list_climate[] = {
    {VM_FIELD_TEMPERATURE, &k_list_climate_half, {.x = 32, .y = 90, .w = 414, .h = 208}},
    {VM_FIELD_HUMIDITY, &k_list_climate_half, {.x = 32, .y = 304, .w = 414, .h = 208}},
    {VM_FIELD_CO2, &k_list_row_with_word, {.x = 513, .y = 90, .w = 415, .h = 140}},
    {VM_FIELD_PRESSURE, &k_list_row, {.x = 513, .y = 234, .w = 415, .h = 140}},
    {VM_FIELD_IAQ, &k_list_row_with_word, {.x = 513, .y = 378, .w = 415, .h = 140}},
};
static const rect_t k_list_rules[] = {
    {.x = 480, .y = 103, .w = 2, .h = 399},
    {.x = 32, .y = 300, .w = 414, .h = 2},
    {.x = 513, .y = 231, .w = 415, .h = 2},
    {.x = 513, .y = 375, .w = 415, .h = 2},
};

// ---------------------------------------------------------------------------------------

#define BETWEEN_RULES(table, lines)      \
    {                                    \
        .widgets = (table),              \
        .widget_count = COUNT_OF(table), \
        .rules = (lines),                \
        .rule_count = COUNT_OF(lines),   \
    }

#define ON_CARDS(table)                  \
    {                                    \
        .widgets = (table),              \
        .widget_count = COUNT_OF(table), \
        .cards = true,                   \
    }

const home_layout_t home_layouts[STYLE_COUNT][LAYOUT_COUNT] = {
    [STYLE_CARDS] =
        {
            [LAYOUT_AIR] = ON_CARDS(k_cards_air),
            [LAYOUT_CLIMATE] = ON_CARDS(k_cards_climate),
        },
    [STYLE_LINES] =
        {
            [LAYOUT_AIR] = BETWEEN_RULES(k_lines_air, k_lines_air_rules),
            [LAYOUT_CLIMATE] = BETWEEN_RULES(k_lines_climate, k_lines_climate_rules),
        },
    [STYLE_LIST] =
        {
            [LAYOUT_AIR] = BETWEEN_RULES(k_list_air, k_list_rules),
            [LAYOUT_CLIMATE] = BETWEEN_RULES(k_list_climate, k_list_rules),
        },
};

const home_layout_t *home_layout_of(const look_t *look)
{
    return &home_layouts[look->chosen[LOOK_STYLE]][look->chosen[LOOK_LAYOUT]];
}

// How far `at` is from the pixels `from` to `from + size - 1`.
static int32_t off(int32_t at, int32_t from, int32_t size)
{
    if (at < from) {
        return from - at;
    }
    return (at >= from + size) ? at - (from + size - 1) : 0;
}

vm_field_t home_layout_field_at(const home_layout_t *layout, uint16_t x, uint16_t y)
{
    vm_field_t nearest = layout->widgets[0].field;
    int32_t least = INT32_MAX;
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        const rect_t *place = &layout->widgets[i].place;
        const int32_t across = off(x, place->x, place->w);
        const int32_t down = off(y, place->y, place->h);
        const int32_t far = across * across + down * down;
        if (far < least) {
            least = far;
            nearest = layout->widgets[i].field;
        }
    }
    return nearest;
}
