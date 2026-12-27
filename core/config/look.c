// SPDX-License-Identifier: Apache-2.0

#include "config/look.h"

#include <stdbool.h>
#include <string.h>

// The longest list of options there is.
#define OPTIONS_MAX 4u

typedef struct {
    const char *name;
    const char *key;  // in the storage
    uint8_t count;
    const char *options[OPTIONS_MAX];
} item_t;

static const item_t k_items[LOOK_ITEM_COUNT] = {
    [LOOK_LAYOUT] = {"layout",
                     "look_layout",
                     LAYOUT_COUNT,
                     {[LAYOUT_CO2_LARGE] = "co2_large",
                      [LAYOUT_CLIMATE_LARGE] = "climate_large",
                      [LAYOUT_ALL_ALIKE] = "all_alike"}},
    [LOOK_TEMPERATURE] =
        {"temperature",
         "look_temp",
         TEMPERATURE_UNIT_COUNT,
         {[TEMPERATURE_CELSIUS] = "celsius", [TEMPERATURE_FAHRENHEIT] = "fahrenheit"}},
    [LOOK_PRESSURE] = {"pressure",
                       "look_pressure",
                       PRESSURE_UNIT_COUNT,
                       {[PRESSURE_HPA] = "hpa",
                        [PRESSURE_MMHG] = "mmhg",
                        [PRESSURE_INHG] = "inhg",
                        [PRESSURE_KPA] = "kpa"}},
};

look_t look_default(void)
{
    look_t look;
    memset(&look, 0, sizeof(look));
    return look;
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
