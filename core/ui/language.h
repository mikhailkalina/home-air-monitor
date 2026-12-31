// SPDX-License-Identifier: Apache-2.0
//
// What the screens say, in each language that the owner can choose (config/look.h): a table
// of words by an enum, and how a number and a date are written
// (docs/adr/0061-ten-languages.md).
//
// A word stands alone, or with one number in it: no sentence is put together from pieces, for
// languages differ in how the pieces bend each other. What is written the same everywhere
// is no word: "CO₂", "IAQ", "hPa".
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
    // The recordings' card: its line in the menu and its page (ui/screen_card.h). What it is about
    // (domain/measurement.h's card_status_t), but for CARD_UNAVAILABLE, which is CARD_FAILED's.
    WORD_CARD,
    WORD_CARD_SEARCHING,
    WORD_CARD_LENT,
    WORD_USB_DISK,  // ... in the menu's line, which has no room for more
    WORD_CARD_EJECTED,
    WORD_CARD_LOST,
    WORD_CARD_UNREADABLE,
    WORD_CARD_ABSENT,
    WORD_CARD_FULL,
    WORD_CARD_FAILED,
    WORD_CARD_LOW,
    WORD_CARD_RECORDING,
    WORD_CARD_READY,
    WORD_CARD_EJECTING,
    // ... and what that means.
    WORD_RECORDING_UNAVAILABLE,
    WORD_RECORDING_STOPPED,
    WORD_RECORDING_PAUSED,
    WORD_WAITING_FOR_DATA,
    WORD_NOT_KNOWN_YET,
    WORD_CARD_DISCONNECTED,
    WORD_MAY_BE_REMOVED,
    WORD_DO_NOT_REMOVE,
    // Its room; a filled word's {} is a number with one of the two units.
    WORD_FREE,
    WORD_FREE_SPACE,
    WORD_USED_SPACE,
    WORD_TOTAL_SPACE,
    WORD_COUNTING_SPACE,
    WORD_SPACE_UNKNOWN,
    WORD_GB,
    WORD_MB,
    // {}: a time, and a date with one.
    WORD_CHECKED_AT,
    WORD_CHECKED_ON,
    // What there is to do about it, or what follows, for each of the above.
    WORD_ADVICE_SEARCHING,
    WORD_ADVICE_UNAVAILABLE,
    WORD_ADVICE_LENT,
    WORD_ADVICE_EJECTED,
    WORD_ADVICE_LOST,
    WORD_ADVICE_UNREADABLE,
    WORD_ADVICE_ABSENT,
    WORD_ADVICE_FULL,
    WORD_ADVICE_FAILED,
    WORD_ADVICE_LOW,
    WORD_ADVICE_RECORDING,
    WORD_ADVICE_READY,
    WORD_EJECT_FAILED,
    WORD_GRAPHS_IN_MEMORY,
    // Its buttons, and the page that asks before the card is given up.
    WORD_CHECK_AGAIN,
    WORD_EJECT_CARD,
    WORD_USE_CARD,
    WORD_CANCEL,
    WORD_EJECT,
    WORD_EJECTION,
    WORD_EJECT_QUESTION,
    WORD_RECORDING_WILL_STOP,
    WORD_GRAPHS_STAY,
    // The network: its line in the menu and its page (ui/screen_network.h). How the network is, or
    // the broker, or both.
    WORD_NETWORK,
    WORD_BROKER,
    WORD_NOT_SET_UP,
    WORD_CONNECTED,
    WORD_CONNECTING,
    WORD_NETWORK_NOT_FOUND,
    WORD_PASSWORD_REFUSED,
    WORD_NO_CONNECTION,
    WORD_FOR_EACH_REPORT,  // on a battery
    WORD_WAITING_FOR_WIFI,
    WORD_REPORT_DELIVERED,
    WORD_REPORT_NOT_DELIVERED,
    // ... two lines that say what its button leads to, and the button.
    WORD_SET_FROM_A_PHONE,
    WORD_MEANWHILE_NO_WIFI,
    WORD_SET_UP_FROM_A_PHONE,
    // The page that button opens: its name, and what there is to do. The network's password stands
    // after WORD_PASSWORD, the address after WORD_TYPE_IN_BROWSER; WORD_PAGE_OPENS leads to that
    // one.
    WORD_SETUP_FROM_A_PHONE,
    WORD_JOIN_THE_DEVICE,
    WORD_PASSWORD,
    WORD_PAGE_OPENS,
    WORD_TYPE_IN_BROWSER,
    WORD_OR_WITH_CAMERA,
    // ... or in the place of all that.
    WORD_SETUP_OPENING,
    WORD_SETUP_FAILED,
    WORD_SETTINGS_KEPT,
    // What the phone shows (ui/setup_form.h), and WORD_PASSWORD: in the phone's font, and in none
    // of the device's.
    WORD_FORM_NETWORK,
    WORD_FORM_KEEPS_PASSWORD,
    WORD_FORM_BROKER,
    WORD_FORM_NO_BROKER,
    WORD_FORM_ADDRESS,
    WORD_FORM_USER,
    WORD_FORM_SAVE,
    WORD_FORM_KEPT,
    WORD_FORM_WHAT_CAME,
    WORD_FAULT_NETWORK,
    WORD_FAULT_PASSWORD,
    WORD_FAULT_BROKER,
    WORD_FAULT_USER,
    WORD_FAULT_NOT_KEPT,
    // The firmware's page (ui/screen_firmware.h): the two versions, {} being one of them in the
    // menu's line; its button; and two lines of what that brings about, or how a version comes.
    WORD_INSTALLED_VERSION,
    WORD_NEW_VERSION,
    WORD_NO_NEW_VERSION,
    WORD_VERSION_AVAILABLE,
    WORD_INSTALL,
    WORD_UPDATE_TAKES,
    WORD_UPDATE_KEEPS,
    WORD_VERSIONS_COME,
    // An update (ui/screen_firmware_update.h).
    WORD_FIRMWARE_UPDATE,
    WORD_CHECKING_IMAGE,
    WORD_FETCHING_FIRMWARE,
    WORD_WRITING_FIRMWARE,
    WORD_VERIFYING_IMAGE,
    WORD_PREPARING_RESTART,
    WORD_WRITTEN,  // {}: how many percent
    WORD_FETCHED,  // {}: the same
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
#define LANGUAGE_TEXT_MAX 128

// `word` with `what` in the place of its "{}", into `dst`, terminated, cut short if `cap` is
// too small.
void language_fill(char *dst, size_t cap, const char *word, const char *what);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_LANGUAGE_H
