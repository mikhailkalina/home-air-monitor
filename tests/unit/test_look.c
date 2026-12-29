// SPDX-License-Identifier: Apache-2.0
//
// core/config/look.c: each choice of the menu through the storage by itself, and what is
// taken for one that is not there or that this firmware does not know.

#include "config/look.h"

#include <stdint.h>
#include <string.h>

#include "adp_storage_host.h"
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
    HAC_CHECK_EQ_INT(want.chosen[LOOK_LAYOUT], LAYOUT_AIR);
    HAC_CHECK_EQ_INT(want.chosen[LOOK_STYLE], STYLE_CARDS);
    HAC_CHECK_EQ_INT(want.chosen[LOOK_TEMPERATURE], TEMPERATURE_CELSIUS);
    HAC_CHECK_EQ_INT(want.chosen[LOOK_PRESSURE], PRESSURE_HPA);
    HAC_CHECK_EQ_INT(want.chosen[LOOK_LANGUAGE], LANGUAGE_ENGLISH);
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
    const look_t look = {.chosen = {[LOOK_LAYOUT] = LAYOUT_CLIMATE,
                                    [LOOK_STYLE] = STYLE_LIST,
                                    [LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT,
                                    [LOOK_PRESSURE] = PRESSURE_KPA}};
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_TEMPERATURE), HAL_OK);
    const look_t kept = look_load(storage);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_LAYOUT], LAYOUT_AIR);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_STYLE], STYLE_CARDS);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_TEMPERATURE], TEMPERATURE_FAHRENHEIT);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_PRESSURE], PRESSURE_HPA);
}

// What the firmware before the styles kept: its units are the same, and of its layouts Climate
// is; CO2 alone large, 0, and all five alike, 2, are Air now, and the style beside them is the
// default.
static void a_look_kept_before_there_were_styles_is_read(void)
{
    static const uint8_t k_layouts[] = {0u, 1u, 2u};
    static const layout_id_t k_now[] = {LAYOUT_AIR, LAYOUT_CLIMATE, LAYOUT_AIR};
    const uint8_t fahrenheit = 1u;
    const uint8_t kpa = 3u;
    for (size_t i = 0u; i < sizeof(k_layouts); ++i) {
        port_storage_t *storage = empty_storage();
        HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_layout", &k_layouts[i], 1u), HAL_OK);
        HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_temp", &fahrenheit, 1u), HAL_OK);
        HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_pressure", &kpa, 1u), HAL_OK);
        const look_t kept = look_load(storage);
        HAC_CHECK_EQ_INT(kept.chosen[LOOK_LAYOUT], k_now[i]);
        HAC_CHECK_EQ_INT(kept.chosen[LOOK_STYLE], STYLE_CARDS);
        HAC_CHECK_EQ_INT(kept.chosen[LOOK_TEMPERATURE], TEMPERATURE_FAHRENHEIT);
        HAC_CHECK_EQ_INT(kept.chosen[LOOK_PRESSURE], PRESSURE_KPA);
    }
}

// A number is kept for good, so none may come to mean another option.
static void what_is_kept_is_these_numbers(void)
{
    HAC_CHECK_EQ_INT(LAYOUT_AIR, 0);
    HAC_CHECK_EQ_INT(LAYOUT_CLIMATE, 1);
    HAC_CHECK_EQ_INT(STYLE_CARDS, 0);
    HAC_CHECK_EQ_INT(STYLE_LINES, 1);
    HAC_CHECK_EQ_INT(STYLE_LIST, 2);
    static const language_id_t k_languages[] = {
        LANGUAGE_ENGLISH, LANGUAGE_GERMAN,     LANGUAGE_SPANISH, LANGUAGE_FRENCH,
        LANGUAGE_ITALIAN, LANGUAGE_LITHUANIAN, LANGUAGE_POLISH,  LANGUAGE_BELARUSIAN,
        LANGUAGE_RUSSIAN, LANGUAGE_UKRAINIAN};
    for (size_t i = 0u; i < sizeof(k_languages) / sizeof(k_languages[0]); ++i) {
        HAC_CHECK_EQ_INT(k_languages[i], (int)i);
    }
    port_storage_t *storage = empty_storage();
    look_t look = look_default();
    look.chosen[LOOK_STYLE] = STYLE_LIST;
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_STYLE), HAL_OK);
    uint8_t kept = 0u;
    HAC_CHECK_EQ_INT(storage->kv_get(storage, "look_style", &kept, sizeof(kept)), HAL_OK);
    HAC_CHECK_EQ_INT(kept, 2);
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_POLISH;
    HAC_CHECK_EQ_INT(look_save(storage, &look, LOOK_LANGUAGE), HAL_OK);
    HAC_CHECK_EQ_INT(storage->kv_get(storage, "look_language", &kept, sizeof(kept)), HAL_OK);
    HAC_CHECK_EQ_INT(kept, 6);
}

// By a newer firmware, before the older one came back: its layout and its style are unknown
// here, and the unit beside them is none the worse for that. Another shape is none either.
static void what_this_firmware_does_not_know_is_the_default(void)
{
    port_storage_t *storage = empty_storage();
    const uint8_t unknown = LAYOUT_COUNT;
    const uint8_t style = STYLE_COUNT;
    const uint8_t inches = PRESSURE_INHG;
    const uint16_t wide = 1u;
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_layout", &unknown, sizeof(unknown)), HAL_OK);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_style", &style, sizeof(style)), HAL_OK);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_pressure", &inches, sizeof(inches)), HAL_OK);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "look_temp", &wide, sizeof(wide)), HAL_OK);
    const look_t kept = look_load(storage);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_LAYOUT], LAYOUT_AIR);
    HAC_CHECK_EQ_INT(kept.chosen[LOOK_STYLE], STYLE_CARDS);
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
    HAC_RUN(a_look_kept_before_there_were_styles_is_read);
    HAC_RUN(what_is_kept_is_these_numbers);
    HAC_RUN(what_this_firmware_does_not_know_is_the_default);
    HAC_RUN(what_cannot_be_is_not_saved);
    HAC_RUN(every_choice_has_a_name);
    return hac_test_summary();
}
