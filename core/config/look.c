// SPDX-License-Identifier: Apache-2.0

#include "config/look.h"

#include <stdbool.h>

// The longest list of options there is.
#define OPTIONS_MAX LANGUAGE_COUNT

typedef struct {
    const char *name;
    const char *key;  // in the storage
    uint8_t count;
    const char *options[OPTIONS_MAX];
} item_t;

static const item_t k_items[LOOK_ITEM_COUNT] = {
    [LOOK_LAYOUT] = {.name = "layout",
                     .key = "look_layout",
                     .count = LAYOUT_COUNT,
                     .options = {[LAYOUT_AIR] = "air", [LAYOUT_CLIMATE] = "climate"}},
    [LOOK_STYLE] =
        {.name = "style",
         .key = "look_style",
         .count = STYLE_COUNT,
         .options = {[STYLE_CARDS] = "cards", [STYLE_LINES] = "lines", [STYLE_LIST] = "list"}},
    [LOOK_TEMPERATURE] =
        {.name = "temperature",
         .key = "look_temp",
         .count = TEMPERATURE_UNIT_COUNT,
         .options = {[TEMPERATURE_CELSIUS] = "celsius", [TEMPERATURE_FAHRENHEIT] = "fahrenheit"}},
    [LOOK_PRESSURE] = {.name = "pressure",
                       .key = "look_pressure",
                       .count = PRESSURE_UNIT_COUNT,
                       .options = {[PRESSURE_HPA] = "hpa",
                                   [PRESSURE_MMHG] = "mmhg",
                                   [PRESSURE_INHG] = "inhg",
                                   [PRESSURE_KPA] = "kpa"}},
    [LOOK_LANGUAGE] = {.name = "language",
                       .key = "look_language",
                       .count = LANGUAGE_COUNT,
                       .options = {[LANGUAGE_ENGLISH] = "english",
                                   [LANGUAGE_GERMAN] = "german",
                                   [LANGUAGE_SPANISH] = "spanish",
                                   [LANGUAGE_FRENCH] = "french",
                                   [LANGUAGE_ITALIAN] = "italian",
                                   [LANGUAGE_LITHUANIAN] = "lithuanian",
                                   [LANGUAGE_POLISH] = "polish",
                                   [LANGUAGE_BELARUSIAN] = "belarusian",
                                   [LANGUAGE_RUSSIAN] = "russian",
                                   [LANGUAGE_UKRAINIAN] = "ukrainian"}},
};

look_t look_default(void)
{
    return (look_t){.chosen = {[LOOK_LAYOUT] = LAYOUT_AIR,
                               [LOOK_STYLE] = STYLE_CARDS,
                               [LOOK_TEMPERATURE] = TEMPERATURE_CELSIUS,
                               [LOOK_PRESSURE] = PRESSURE_HPA,
                               [LOOK_LANGUAGE] = LANGUAGE_ENGLISH}};
}

uint8_t look_option_count(look_item_t item)
{
    return ((unsigned)item < LOOK_ITEM_COUNT) ? k_items[item].count : 0u;
}

static bool known(look_item_t item, uint8_t option)
{
    return option < look_option_count(item);
}

const char *look_item_name(look_item_t item)
{
    return ((unsigned)item < LOOK_ITEM_COUNT) ? k_items[item].name : "?";
}

const char *look_option_name(look_item_t item, uint8_t option)
{
    return known(item, option) ? k_items[item].options[option] : "?";
}

look_t look_load(port_storage_t *storage)
{
    look_t look = look_default();
    for (unsigned i = 0u; i < LOOK_ITEM_COUNT; ++i) {
        uint8_t kept = 0u;
        if (storage->kv_get(storage, k_items[i].key, &kept, sizeof(kept)) == HAL_OK &&
            known((look_item_t)i, kept)) {
            look.chosen[i] = kept;
        }
    }
    return look;
}

hal_status_t look_save(port_storage_t *storage, const look_t *look, look_item_t item)
{
    if ((unsigned)item >= LOOK_ITEM_COUNT || !known(item, look->chosen[item])) {
        return HAL_ERR_INVALID_ARG;
    }
    return storage->kv_set(storage, k_items[item].key, &look->chosen[item], sizeof(uint8_t));
}
