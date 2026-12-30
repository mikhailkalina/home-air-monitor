// SPDX-License-Identifier: Apache-2.0
//
// What the screens say, in each language that the owner can choose (config/look.h): a table
// of words by an enum, and how a number and a date are written
// (docs/adr/0061-ten-languages.md).
//
// A word stands alone, or with one number in it: no sentence is put together from pieces, for
// languages differ in how the pieces bend each other. What is written the same everywhere
// is no word: "CO₂", "IAQ", "hPa", the title.
//
// English alone, whatever is chosen: the log, the console, what goes to Home Assistant, and
// the diagnostics screen under its title.
//
// apps/tools/font_gen/generate_fonts.py reads the table and gives each font the characters of
// the words that are written with it: run it after changing a word.

#ifndef HAC_CORE_UI_LANGUAGE_H
#define HAC_CORE_UI_LANGUAGE_H

#include <stddef.h>

#include "config/look.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    // How good the air is, from the best to the worst (domain/air_quality.h).
    WORD_EXCELLENT = 0,
    WORD_GOOD,
    WORD_FAIR,
    WORD_POOR,
    WORD_VERY_POOR,  // the same word, louder
    // What is measured: beside a unit, where room is short, and in full.
    WORD_TEMPERATURE_SHORT,
    WORD_HUMIDITY_SHORT,
    WORD_PRESSURE_SHORT,
    WORD_GAS,  // gas resistance, without BSEC
    WORD_TEMPERATURE,
    WORD_HUMIDITY,
    // The units that not every language writes alike.
    WORD_KILOOHM,
    WORD_MEGAOHM,
    WORD_MMHG,
    // The menu (ui/screen_menu.h) and its pages, and "Temperature" as above. Each of its lines is
    // named as the page that it opens.
    WORD_MENU,
    WORD_SCREEN,
    WORD_SCREEN_HOLDS,  // what there is to choose on that page, beginning with WORD_LAYOUT
    WORD_LAYOUT,
    WORD_STYLE,
    WORD_PRESSURE,
    WORD_LANGUAGE,
    WORD_DIAGNOSTICS,
    WORD_DIAGNOSTICS_HOLDS,  // what that screen tells of, in its order
    WORD_FIRMWARE,
    WORD_AIR,      // the layout with CO2 and IAQ large
    WORD_CLIMATE,  // ... with temperature and humidity
    // The sensors (ui/screen_sensors.h), one of them (ui/screen_sensor.h) and its history
    // (ui/screen_history.h).
    WORD_SENSORS,
    WORD_SENSORS_HOLD,  // WORD_HISTORY, and the units
    WORD_HISTORY,
    WORD_HISTORY_HOLDS,  // the graph, and the three numbers over it
    WORD_UNITS,
    WORD_HOUR,  // how long a graph is
    WORD_8_HOURS,
    WORD_DAY,
    WORD_WEEK,
    WORD_MONTH,
    WORD_MIN,
    WORD_MEAN,
    WORD_MAX,
    WORD_NO_DATA,
    // An update from the card (ui/screen_firmware_update.h).
    WORD_FIRMWARE_UPDATE,
    WORD_CHECKING_IMAGE,
    WORD_WRITING_FIRMWARE,
    WORD_VERIFYING_IMAGE,
    WORD_PREPARING_RESTART,
    WORD_WRITTEN,  // {}: how many percent
    WORD_KEEP_POWER_ON,
    WORD_RESTARTING,
    WORD_UPDATE_FAILED,
    WORD_IMAGE_REJECTED,
    WORD_TAP_TO_RETURN,
    // The last frame of an empty cell (ui/screen_battery_empty.h).
    WORD_BATTERY_EMPTY,
    WORD_CONNECT_USB,
    WORD_NO_MEASUREMENTS_SINCE,  // {}: a date and a time
    WORD_COUNT,
} word_t;

typedef struct {
    const char *name;  // its own: "Deutsch"
    char decimal_sign;
    const char *date;  // "DD.MM", with the day where DD is and the month where MM is
    const char *words[WORD_COUNT];
} language_t;

extern const language_t languages[LANGUAGE_COUNT];

// The one that is chosen.
const language_t *language_of(const look_t *look);

// Long enough for any word with what stands in it, a Cyrillic letter being two bytes.
#define LANGUAGE_TEXT_MAX 96

// `word` with `what` in the place of its "{}", into `dst`, terminated, cut short if `cap` is
// too small.
void language_fill(char *dst, size_t cap, const char *word, const char *what);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_LANGUAGE_H
