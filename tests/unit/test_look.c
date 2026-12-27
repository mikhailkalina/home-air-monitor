// SPDX-License-Identifier: Apache-2.0
//
// core/config/look.c: each choice of the menu through the storage by itself, and what is
// taken for one that is not there or that this firmware does not know.

#include "config/look.h"

#include <stdint.h>
#include <string.h>

#include "adp_storage_host.h"
#include "config/settings.h"
#include "hac_test.h"

static adp_storage_host_t g_storage;

static port_storage_t *empty_storage(void)
{
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    return adp_storage_host_port(&g_storage);
}

static bool alike(const look_t *a, const look_t *b)
{
    return memcmp(a, b, sizeof(*a)) == 0;
}

static void nothing_kept_is_the_default(void)
{
    const look_t kept = look_load(empty_storage());
    const look_t want = look_default();
    HAC_CHECK(alike(&kept, &want));
    HAC_CHECK_EQ_INT(want.chosen[LOOK_LAYOUT], LAYOUT_CO2_LARGE);
    HAC_CHECK_EQ_INT(want.chosen[LOOK_TEMPERATURE], TEMPERATURE_CELSIUS);
    HAC_CHECK_EQ_INT(want.chosen[LOOK_PRESSURE], PRESSURE_HPA);
}

// Every option of each, with the others left as they are.
static void each_choice_is_kept_by_itself(void)
{
    port_storage_t *storage = empty_storage();
    look_t want = look_default();
    for (unsigned item = 0u; item < LOOK_ITEM_COUNT; ++item) {
        HAC_CHECK(look_option_count((look_item_t)item) >= 2u);
        for (uint8_t option = 0u; option < look_option_count((look_item_t)item); ++option) {
            want.chosen[item] = option;
            HAC_CHECK_EQ_INT(look_save(storage, &want, (look_item_t)item), HAL_OK);
            const look_t kept = look_load(storage);
            HAC_CHECK(alike(&kept, &want));
        }
    }
}

// Another choice in `look` than the one that is saved is not saved with it.
static void only_the_item_asked_for_is_saved(void)
{
    port_storage_t *storage = empty_storage();
    const look_t look = {{LAYOUT_ALL_ALIKE, TEMPERATURE_FAHRENHEIT, PRESSURE_KPA}};
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_TEMPERATURE), HAL_OK);
    const look_t kept = look_load(storage);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_LAYOUT], LAYOUT_CO2_LARGE);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_TEMPERATURE], TEMPERATURE_FAHRENHEIT);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_PRESSURE], PRESSURE_HPA);
}

// By a newer firmware, before the older one came back: its layout is unknown here, and the
// unit beside it is none the worse for that. Another shape is none either.
static void what_this_firmware_does_not_know_is_the_default(void)
{
    port_storage_t *storage = empty_storage();
    const uint8_t unknown = LAYOUT_COUNT;
    const uint8_t inches = PRESSURE_INHG;
    const uint16_t wide = 1u;
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_layout", &unknown, sizeof(unknown)), HAL_OK);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_pressure", &inches, sizeof(inches)), HAL_OK);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_temp", &wide, sizeof(wide)), HAL_OK);
    const look_t kept = look_load(storage);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_LAYOUT], LAYOUT_CO2_LARGE);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_TEMPERATURE], TEMPERATURE_CELSIUS);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_PRESSURE], PRESSURE_INHG);
}

static void what_cannot_be_is_not_saved(void)
{
    port_storage_t *storage = empty_storage();
    look_t look = look_default();
    look.chosen[LOOK_PRESSURE] = PRESSURE_KPA;
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_PRESSURE), HAL_OK);
    look.chosen[LOOK_PRESSURE] = PRESSURE_UNIT_COUNT;
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_PRESSURE), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_ITEM_COUNT), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(look_load(storage).chosen[LOOK_PRESSURE], PRESSURE_KPA);  // the old one
}

// The battery's settings and the look are apart: neither is lost by the other.
static void the_settings_are_apart(void)
{
    port_storage_t *storage = empty_storage();
    const settings_t settings = {.interval_s = 120u, .dynamic = false};
    HAC_CHECK_EQ_INT(settings_save(storage, &settings), HAL_OK);
    look_t look = look_default();
    look.chosen[LOOK_LAYOUT] = LAYOUT_ALL_ALIKE;
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_LAYOUT), HAL_OK);
    HAC_CHECK_EQ_INT(settings_load(storage).interval_s, 120);
    HAC_CHECK_EQ_INT(look_load(storage).chosen[LOOK_LAYOUT], LAYOUT_ALL_ALIKE);
}

// Every one of them, and each different from the others of its kind: the log is read by them.
static void every_choice_has_a_name(void)
{
    for (unsigned item = 0u; item < LOOK_ITEM_COUNT; ++item) {
        HAC_CHECK(look_item_name((look_item_t)item)[0] != '?');
        for (uint8_t i = 0u; i < look_option_count((look_item_t)item); ++i) {
            const char *name = look_option_name((look_item_t)item, i);
            HAC_CHECK(name[0] != '?');
            for (uint8_t j = 0u; j < i; ++j) {
                HAC_CHECK(strcmp(name, look_option_name((look_item_t)item, j)) != 0);
            }
        }
    }
    HAC_CHECK(strcmp(look_item_name(LOOK_ITEM_COUNT), "?") == 0);
    HAC_CHECK(strcmp(look_option_name(LOOK_LAYOUT, LAYOUT_COUNT), "?") == 0);
    HAC_CHECK(strcmp(look_option_name(LOOK_ITEM_COUNT, 0u), "?") == 0);
    HAC_CHECK_EQ_INT(look_option_count(LOOK_ITEM_COUNT), 0);
}

int main(void)
{
    HAC_RUN(nothing_kept_is_the_default);
    HAC_RUN(each_choice_is_kept_by_itself);
    HAC_RUN(only_the_item_asked_for_is_saved);
    HAC_RUN(what_this_firmware_does_not_know_is_the_default);
    HAC_RUN(what_cannot_be_is_not_saved);
    HAC_RUN(the_settings_are_apart);
    HAC_RUN(every_choice_has_a_name);
    return hac_test_summary();
}
