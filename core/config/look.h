// SPDX-License-Identifier: Apache-2.0
//
// How the owner has the home screen look: what is chosen in the menu on the device
// (ui/screen_look.h, ui/screen_languages.h), and where it is kept: each choice under a key of its
// own, so that a choice added by a later firmware leaves the others as they are
// (docs/adr/0058-the-menu-and-the-look.md).
//
// The units are for the home screen's numbers alone: what is compared, recorded, logged and
// published stays in Celsius and hectopascals. The language is for every screen but the
// diagnostics (ui/language.h).

#ifndef HAC_CORE_CONFIG_LOOK_H
#define HAC_CORE_CONFIG_LOOK_H

#include <stdint.h>

#include "hal_status.h"
#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

// What is chosen.
typedef enum {
    LOOK_LAYOUT = 0,
    LOOK_STYLE,
    LOOK_TEMPERATURE,
    LOOK_PRESSURE,
    LOOK_LANGUAGE,
    LOOK_ITEM_COUNT,
} look_item_t;

// What each may be. The numbers are what is stored: one never changes its meaning, and a new
// one goes last. 0 is the default of each.

// Which readings are the large ones, whatever the style.
typedef enum {
    LAYOUT_AIR = 0,  // CO2 and IAQ, the two that have a word
    LAYOUT_CLIMATE,  // temperature and humidity
    LAYOUT_COUNT,
} layout_id_t;

// How they are drawn, whatever the layout: A, B and C on the menu.
typedef enum {
    STYLE_CARDS = 0,  // each on a white card, on grey
    STYLE_LINES,      // on white, thin lines between them
    STYLE_LIST,       // the large ones at the left, the others a list at the right
    STYLE_COUNT,
} style_id_t;

typedef enum {
    TEMPERATURE_CELSIUS = 0,
    TEMPERATURE_FAHRENHEIT,
    TEMPERATURE_UNIT_COUNT,
} temperature_unit_t;

typedef enum {
    PRESSURE_HPA = 0,
    PRESSURE_MMHG,
    PRESSURE_INHG,
    PRESSURE_KPA,
    PRESSURE_UNIT_COUNT,
} pressure_unit_t;

// What the screens speak. In what order a person finds them is their page's
// (ui/screen_languages.h).
typedef enum {
    LANGUAGE_ENGLISH = 0,
    LANGUAGE_GERMAN,
    LANGUAGE_SPANISH,
    LANGUAGE_FRENCH,
    LANGUAGE_ITALIAN,
    LANGUAGE_LITHUANIAN,
    LANGUAGE_POLISH,
    LANGUAGE_BELARUSIAN,
    LANGUAGE_RUSSIAN,
    LANGUAGE_UKRAINIAN,
    LANGUAGE_COUNT,
} language_id_t;

typedef struct {
    uint8_t chosen[LOOK_ITEM_COUNT];  // by look_item_t, one of its options above
} look_t;

// What one tap chooses: `item` is to be `option`, which it may be already. A picture of a home
// screen (ui/screen_look.h) is of a layout and of a style, and chooses both at once.
typedef struct {
    look_item_t item;
    uint8_t option;
} look_choice_t;

#define LOOK_CHOICES_MAX 2

typedef struct {
    look_choice_t of[LOOK_CHOICES_MAX];
    uint8_t count;
} look_choices_t;

// Air, on cards, Celsius, hPa, in English.
look_t look_default(void);

// How many options `item` has; 0 out of range.
uint8_t look_option_count(look_item_t item);

// For logs, "layout" and "climate"; "?" out of range.
const char *look_item_name(look_item_t item);
const char *look_option_name(look_item_t item, uint8_t option);

// The look kept in `storage`: the default for each choice that is not there, or that is one
// this firmware does not know.
look_t look_load(port_storage_t *storage);

// Keeps `look`'s choice of `item`: the storage's answer, the old one staying there if it is
// not HAL_OK. HAL_ERR_INVALID_ARG for a choice that cannot be.
hal_status_t look_save(port_storage_t *storage, const look_t *look, look_item_t item);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_CONFIG_LOOK_H
