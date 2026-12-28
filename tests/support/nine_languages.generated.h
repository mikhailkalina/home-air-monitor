// SPDX-License-Identifier: Apache-2.0
//
// GENERATED FILE - do not edit by hand.
// Produced by apps/tools/font_gen/generate_fonts.py on 2026-12-28.
//
// How wide the home screen's names and words are in the widest of nine languages, in
// pixels of ink, in each of its fonts: what a layout must hold before the languages come
// (docs/phase-6-ui.md). The texts are the generator's.

#ifndef HAC_TESTS_NINE_LANGUAGES_GENERATED_H
#define HAC_TESTS_NINE_LANGUAGES_GENERATED_H

#include <stdint.h>

#include "domain/air_quality.h"
#include "domain/measurement.h"
#include "ui/fonts/font_roboto.h"

typedef struct {
    const font_t *font;
    uint16_t name[QUANTITY_COUNT];
    uint16_t full_name[QUANTITY_COUNT];
    uint16_t word[AIR_LEVEL_COUNT];
} widest_texts_t;

static const widest_texts_t k_widest_texts[] = {
    {.font = &font_roboto_text_30,
     .name = {[QUANTITY_TEMPERATURE] = 84,
              [QUANTITY_HUMIDITY] = 106,
              [QUANTITY_PRESSURE] = 81,
              [QUANTITY_CO2] = 51,
              [QUANTITY_IAQ] = 47,
              [QUANTITY_GAS_RESISTANCE] = 75},
     .full_name = {[QUANTITY_TEMPERATURE] = 185,
                   [QUANTITY_HUMIDITY] = 187,
                   [QUANTITY_PRESSURE] = 81,
                   [QUANTITY_CO2] = 51,
                   [QUANTITY_IAQ] = 47,
                   [QUANTITY_GAS_RESISTANCE] = 75},
     .word = {0, 129, 111, 124, 117, 124}},
    {.font = &font_roboto_text_32,
     .name = {[QUANTITY_TEMPERATURE] = 90,
              [QUANTITY_HUMIDITY] = 114,
              [QUANTITY_PRESSURE] = 87,
              [QUANTITY_CO2] = 53,
              [QUANTITY_IAQ] = 49,
              [QUANTITY_GAS_RESISTANCE] = 79},
     .full_name = {[QUANTITY_TEMPERATURE] = 197,
                   [QUANTITY_HUMIDITY] = 197,
                   [QUANTITY_PRESSURE] = 87,
                   [QUANTITY_CO2] = 53,
                   [QUANTITY_IAQ] = 49,
                   [QUANTITY_GAS_RESISTANCE] = 79},
     .word = {0, 137, 117, 132, 125, 132}},
    {.font = &font_roboto_text_36,
     .name = {[QUANTITY_TEMPERATURE] = 100,
              [QUANTITY_HUMIDITY] = 127,
              [QUANTITY_PRESSURE] = 99,
              [QUANTITY_CO2] = 61,
              [QUANTITY_IAQ] = 56,
              [QUANTITY_GAS_RESISTANCE] = 88},
     .full_name = {[QUANTITY_TEMPERATURE] = 220,
                   [QUANTITY_HUMIDITY] = 222,
                   [QUANTITY_PRESSURE] = 99,
                   [QUANTITY_CO2] = 61,
                   [QUANTITY_IAQ] = 56,
                   [QUANTITY_GAS_RESISTANCE] = 88},
     .word = {0, 153, 133, 148, 139, 147}},
    {.font = &font_roboto_text_38,
     .name = {[QUANTITY_TEMPERATURE] = 106,
              [QUANTITY_HUMIDITY] = 134,
              [QUANTITY_PRESSURE] = 105,
              [QUANTITY_CO2] = 63,
              [QUANTITY_IAQ] = 59,
              [QUANTITY_GAS_RESISTANCE] = 95},
     .full_name = {[QUANTITY_TEMPERATURE] = 233,
                   [QUANTITY_HUMIDITY] = 237,
                   [QUANTITY_PRESSURE] = 105,
                   [QUANTITY_CO2] = 63,
                   [QUANTITY_IAQ] = 59,
                   [QUANTITY_GAS_RESISTANCE] = 95},
     .word = {0, 162, 141, 158, 146, 155}},
    {.font = &font_roboto_text_40,
     .name = {[QUANTITY_TEMPERATURE] = 113,
              [QUANTITY_HUMIDITY] = 141,
              [QUANTITY_PRESSURE] = 111,
              [QUANTITY_CO2] = 67,
              [QUANTITY_IAQ] = 62,
              [QUANTITY_GAS_RESISTANCE] = 98},
     .full_name = {[QUANTITY_TEMPERATURE] = 247,
                   [QUANTITY_HUMIDITY] = 249,
                   [QUANTITY_PRESSURE] = 111,
                   [QUANTITY_CO2] = 67,
                   [QUANTITY_IAQ] = 62,
                   [QUANTITY_GAS_RESISTANCE] = 98},
     .word = {0, 172, 148, 167, 154, 163}},
    {.font = &font_roboto_text_42,
     .name = {[QUANTITY_TEMPERATURE] = 114,
              [QUANTITY_HUMIDITY] = 142,
              [QUANTITY_PRESSURE] = 111,
              [QUANTITY_CO2] = 68,
              [QUANTITY_IAQ] = 62,
              [QUANTITY_GAS_RESISTANCE] = 99},
     .full_name = {[QUANTITY_TEMPERATURE] = 252,
                   [QUANTITY_HUMIDITY] = 252,
                   [QUANTITY_PRESSURE] = 111,
                   [QUANTITY_CO2] = 68,
                   [QUANTITY_IAQ] = 62,
                   [QUANTITY_GAS_RESISTANCE] = 99},
     .word = {0, 173, 152, 170, 156, 164}},
};

// Of gas resistance, in the language that has most of its name and unit together; every
// other unit is widest in English.
typedef struct {
    const font_t *font;
    uint16_t gas;
} widest_unit_t;

static const widest_unit_t k_widest_units[] = {
    {&font_roboto_unit_28, 39}, {&font_roboto_unit_30, 43}, {&font_roboto_unit_33, 47},
    {&font_roboto_unit_35, 51}, {&font_roboto_unit_37, 53}, {&font_roboto_unit_39, 56},
};

#endif  // HAC_TESTS_NINE_LANGUAGES_GENERATED_H
