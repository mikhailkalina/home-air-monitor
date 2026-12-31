// SPDX-License-Identifier: Apache-2.0
//
// air_reading_t turned into what the home screen says: numbers, words, marks
// and states. How it looks and where it stands is a layout's in a style
// (ui/home_layout.h), which does not decide what is said
// (docs/adr/0060-styles-and-layouts.md).
//
// The split exists so that "what does the user see when the SCD41 fails" is a
// unit test over plain data rather than a pixel comparison. screen_home.c does
// no interpretation of its own: if a rule is not visible here, the screen does
// not apply it.
//
// Every value_status_t reaches the glass as a distinct treatment, so that a
// field is never silently blank (docs/requirements.md 9.2, 14.4, 15.1,
// docs/adr/0057-the-home-screen-in-icons.md):
//
//   VAL_OK           the number
//   VAL_STALE        the number, in an ink of its own, and the stale mark
//   VAL_ERROR        no text: the icon for a failure in its place
//   VAL_WARMUP       ... for a sensor that is warming up
//   VAL_UNAVAILABLE  ... for no such sensor
//
// States are icons and not words, for the device speaks more than one
// language. Names and units are always there.
//
// The words, the decimal sign and the order of a date are the chosen language's
// (ui/language.h).
//
// Temperature and pressure are in the units that the owner has chosen (config/look.h), and
// this is the one place that converts them: what is measured stays in Celsius and
// hectopascals wherever else it goes. A unit has as many decimals as say what the sensors
// do: "23.4" °C or "74.1" °F, and "104" from a hundred on, which so takes no wider a place;
// "1013" hPa, "760" mmHg, "29.92" inHg, "101.3" kPa.
//
// A VAL_OK number whose source rates it ACC_LOW or ACC_UNRELIABLE
// (measurement_low_accuracy()) has a mark of its own, a reading on a scale its
// source has not yet calibrated. An old one has the stale mark, which says
// more (docs/adr/0021-measurement-accuracy-and-iaq-levels.md).
//
// The IAQ cell. An index of air quality needs Bosch's BSEC library, which a
// build links only on request (docs/adr/0020-bsec-iaq.md); without it the
// BME68x still measures its gas sensor's raw resistance, which
// docs/requirements.md 17.2 asks to be shown in its place. So when IAQ is
// VAL_UNAVAILABLE -- nothing provides it -- and gas resistance is anything
// else, the cell shows gas resistance under its own name and
// never as IAQ (13.3), with the gas's own status treatment. An IAQ in any
// other status keeps the cell: warming up or failing, it is provided. It takes no more
// than IAQ's three digits: "9.9 kΩ", "118 kΩ", "1.1 MΩ".
//
// The time says when the values on the screen were measured, as a local date and time of day: the
// moment the freshest value carrying a number was measured, "16.10 14:07" or as the language has
// it, rounded down to the minute, and on USB its seconds too, ":30", in a text of their own. There
// readings come every few seconds, and two of one minute can be told apart; on a battery, or on a
// supply that is not known, a minute is all there is to say. Dashes in the places of the digits,
// "--.-- --:--", while no wall time is known (air_reading_t.wall_time_ms is 0) or nothing carries a
// number. Never an age: an age is out of date the moment the e-paper keeps showing it, and would
// need a redraw on a timer to stay true. A time of measurement stays true for as long as the
// readings it describes are the ones on the glass -- which, with nothing redrawn because time
// passed, is exactly as long as it is shown. For the same reason the date is always there: what the
// glass still shows tomorrow was measured on this one. Freshness is the stale marks' job
// (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md).
//
// CO2 and IAQ have a word for how good the air is by that quantity
// (core/domain/air_quality.h), the same words for both: "Excellent", "Good", "Fair",
// "Poor", "Poor!". It is a part of the reading, so it goes wherever a layout puts it and
// never stands beside another quantity. From "Poor" on it is a warning.
//
// The bar has six icons, each in its own place. What two of them say of the way to Home
// Assistant is the held state the reading carries (core/app/link_hold.h,
// docs/adr/0031-the-network-on-the-screen.md):
//
//   link_status_t    the broker's        Wi-Fi's
//   LINK_ONLINE      all it is told      its level
//   LINK_SENT        all it was told,    its level when it was last up
//                    or behind
//   LINK_FAILED      not all there       ... as above
//   LINK_NO_WIFI     not all there       lost
//   LINK_NO_BROKER   none                its level
//   LINK_UNKNOWN     not known           not known, or its level
//   LINK_OFF         none                not known
//
// A session kept and a report delivered are drawn alike: Home Assistant has what is on the
// screen. It is behind while the numbers drawn are newer than the last report's
// (air_reading_t's `unreported`), which happens on a battery alone.
//
// Touch: whether a touch of the screen would be answered
// (docs/adr/0025-touch-input-gt911.md) -- on USB whenever the controller answers; on a
// battery only while the device is awake, the button's minute above all. One that should
// answer and does not is told apart from one that is off.
//
// USB: what the device is to a PC, a serial port or a disk
// (docs/adr/0036-the-card-as-a-usb-disk.md). The one icon that is not always there: without
// a PC there is nothing to say that the battery's icon does not.
//
// The card: what the device does with it (docs/adr/0064-the-card-on-the-screen.md), as the reading
// carries it. How much room it has is its page's to say (ui/card_view.h).

#ifndef HAC_CORE_UI_VIEW_MODEL_H
#define HAC_CORE_UI_VIEW_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/air_quality.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

// Long enough for every reading this module produces: "40000" (CO2),
// "-12.3" (temperature).
#define VM_TEXT_MAX 12
// "DD.MM. HH:MM", the longest time, German's; and ":SS".
#define VM_UPDATED_TEXT_MAX 13
#define VM_SECONDS_TEXT_MAX 4
#define VM_PERCENT_TEXT_MAX 4

// CHOICE: from which signal on the Wi-Fi's icon has all three arcs, two and one; under the last
// only the dot. Rules of thumb for a link that carries anything, for one that begins to lose
// packets and for one that is about to go, not measured on a board.
#define VM_WIFI_STRONG_FROM_DBM (-67)
#define VM_WIFI_GOOD_FROM_DBM (-75)
#define VM_WIFI_FAIR_FROM_DBM (-82)

// The quantities the screen shows (docs/requirements.md 14.4).
typedef enum {
    VM_FIELD_CO2 = 0,
    VM_FIELD_TEMPERATURE,
    VM_FIELD_HUMIDITY,
    VM_FIELD_PRESSURE,
    VM_FIELD_IAQ,
    VM_FIELD_COUNT,
} vm_field_t;

// Beside the name of a field whose number is not to be taken as it stands.
typedef enum {
    VM_MARK_NONE = 0,
    VM_MARK_STALE,         // VAL_STALE
    VM_MARK_LOW_ACCURACY,  // VAL_OK, measurement_low_accuracy()
    VM_MARK_COUNT,
} vm_mark_t;

typedef enum {
    VM_WIFI_UNKNOWN = 0,
    VM_WIFI_LOST,
    VM_WIFI_WEAK,
    VM_WIFI_FAIR,
    VM_WIFI_GOOD,
    VM_WIFI_STRONG,
    VM_WIFI_COUNT,
} vm_wifi_t;

typedef enum {
    VM_BROKER_UNKNOWN = 0,
    VM_BROKER_NONE,    // it does not answer, or there is none to ask
    VM_BROKER_FAILED,  // the last report did not get through
    VM_BROKER_SENT,    // ... did, or a session is kept
    VM_BROKER_BEHIND,  // ... did, and the numbers drawn are newer than its
    VM_BROKER_COUNT,
} vm_broker_t;

typedef struct {
    quantity_t quantity;     // that is shown: view_model_quantity()
    const char *name;        // "CO₂", "Temp.", ..., "IAQ" or "Gas", in the language chosen
    const char *full_name;   // "Temperature", "Humidity"...; the same where there is no longer one
    const char *unit;        // "ppm", "°C", "%", "hPa", "kΩ"...; "" for IAQ, which has none
    char text[VM_TEXT_MAX];  // the number; "" without one, whose place `status` then takes
    value_status_t status;
    vm_mark_t mark;
    air_level_t level;  // how good the air is by this quantity; AIR_LEVEL_UNKNOWN for none
    const char *word;   // for that; NULL for none
    bool warns;         // the word is a warning (docs/requirements.md 9.2)
} vm_field_view_t;

// The battery's icon: its percentage and bars -- or, on USB, a bolt in the percentage's
// place, for the cell's node then reads the charger
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md), and the bars about as full as
// the cell (core/app/power_status.h).
typedef struct {
    bool on_usb;
    char percent[VM_PERCENT_TEXT_MAX];  // "87"; "" on USB and when it is not known
    uint8_t bars;                       // 0 to BATTERY_BARS
} vm_battery_t;

// The bar's six icons (ui/bar_signs.h).
typedef struct {
    vm_battery_t battery;
    vm_wifi_t wifi;
    vm_broker_t broker;
    touch_status_t touch;
    card_status_t card;
    usb_link_t usb;
} vm_signs_t;

typedef struct {
    vm_field_view_t fields[VM_FIELD_COUNT];
    vm_signs_t signs;
    // When the screen's data was measured, in local time: "15.10 23:58" or as the language has it;
    // "--.-- --:--" when that is not known.
    char updated_text[VM_UPDATED_TEXT_MAX];
    char updated_seconds[VM_SECONDS_TEXT_MAX];  // ":07", or ":--"; "" but on USB
} view_model_t;

// Whether both would show the same numbers, in the units of `look`. A mark that says that one
// is old is no other number.
bool view_model_same_numbers(const air_sample_t *a, const air_sample_t *b, const look_t *look);

// The quantity a field shows of `air`: its own, but for gas resistance in IAQ's place
// (above, "The IAQ cell").
quantity_t view_model_quantity(vm_field_t field, const air_sample_t *air);

// Its own, whatever there is of it.
quantity_t view_model_own_quantity(vm_field_t field);

// Builds the whole view from one reading. `now_ms` is port_clock's monotonic
// time at the moment `reading->wall_time_ms` was read -- both loops read the
// two together, after the poll -- so that a value measured at ts_ms was
// measured at wall_time_ms - (now_ms - ts_ms). `zone` turns that into the
// local time the bar shows; it is the composition's
// (core/domain/civil_time.h), and required. `look` has the language and the units, and is
// required too.
// Nothing here reads a clock.
void view_model_build(view_model_t *vm, const air_reading_t *reading, uint64_t now_ms,
                      const time_zone_t *zone, const look_t *look);

// How a quantity is written in the units and the language of `look`, for the screens that show
// one of them by itself.
typedef struct {
    const char *name;  // in full
    const char *unit;  // "°F", "mmHg"; "" for IAQ
    // What a value as it is measured becomes: it times `scale`, and `offset` more.
    float scale;
    float offset;
} vm_quantity_t;

vm_quantity_t view_model_describe(quantity_t quantity, const look_t *look);

// The number that the home screen would show for `value`, which is as it is measured: into `dst`,
// VM_TEXT_MAX long.
void view_model_value_text(char *dst, size_t cap, quantity_t quantity, float value,
                           const look_t *look);

// Any number with so many decimals, and `language`'s sign before them. As above.
void view_model_number_text(char *dst, size_t cap, float value, unsigned decimals,
                            const language_t *language);

// "14:07", and a date as the language writes it, "28.12"; both into VM_TEXT_MAX.
void view_model_time_text(char *dst, size_t cap, const civil_time_t *t);
void view_model_date_text(char *dst, size_t cap, const civil_time_t *t, const language_t *language);

// A dash in the place of each digit of either, for a time that is not known.
void view_model_dash_digits(char *text);

// A local time of day as the screens write it: "HH:MM", with `language`'s date before it
// when `at_wall_ms` falls on an earlier local day than `now_wall_ms`; both
// UTC milliseconds, `zone` the composition's. Into `dst`, terminated, cut
// short if `cap` is smaller than VM_UPDATED_TEXT_MAX.
void view_model_local_time_text(char *dst, size_t cap, uint64_t at_wall_ms, uint64_t now_wall_ms,
                                const time_zone_t *zone, const language_t *language);

// With the date whatever the day is, for what may be read days later. As above.
void view_model_local_date_time_text(char *dst, size_t cap, uint64_t at_wall_ms,
                                     const time_zone_t *zone, const language_t *language);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_VIEW_MODEL_H
