// SPDX-License-Identifier: Apache-2.0
//
// The normalized measurement contract shared by the sensor manager, the UI and
// every reporting backend: what the device measures (quantity_t), one
// measurement of it (measurement_f32_t), one of each (air_sample_t), and what
// the device knows now (air_reading_t).
//
// What matters more than the list of quantities:
//
//   * every quantity carries its own status and acquisition time, so a failed
//     SCD41 is distinguishable from a genuine 0 ppm, and a stale value is
//     distinguishable from a fresh one;
//   * ageing is derived, not observed. Nothing here reads the system clock;
//     the caller passes now_ms, which it obtained from port_clock;
//   * whether there is a usable number (value_status_t) and how far its
//     source trusts it (value_accuracy_t) are two questions, answered
//     separately: a number can be fresh and not yet calibrated, or stale and
//     fully calibrated.

#ifndef HAC_CORE_DOMAIN_MEASUREMENT_H
#define HAC_CORE_DOMAIN_MEASUREMENT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// VAL_UNAVAILABLE is 0 so that a zero-filled air_reading_t reads as
// "nothing known yet" rather than as a set of valid zeroes.
typedef enum {
    VAL_UNAVAILABLE = 0,  // sensor absent, or does not provide this quantity
    VAL_WARMUP,           // sensor warming up (SCD41, BME68x burn-in)
    VAL_OK,               // fresh and trustworthy
    VAL_STALE,            // value present but older than the allowed age
    VAL_ERROR,            // read failure, or a physically implausible value
} value_status_t;
#define VAL_STATUS_COUNT ((unsigned)VAL_ERROR + 1u)

// How far the source trusts its own number. Most sources give no verdict
// (ACC_NOT_REPORTED, the zero value, so a measurement built without one says
// nothing); Bosch's BSEC rates its IAQ (docs/adr/0020-bsec-iaq.md). The scale
// is the core's own, four steps, and a source maps its verdict onto it; the
// core knows no sensor's numbering. It travels with the value -- through the
// sensor manager's merge, which still ranks by status alone, and through
// ageing, which leaves it alone.
typedef enum {
    ACC_NOT_REPORTED = 0,  // the source gives no verdict
    ACC_UNRELIABLE,        // the number is a placeholder; goes with VAL_WARMUP
    ACC_LOW,               // a reading, on a scale not yet calibrated
    ACC_MEDIUM,            // calibration under way
    ACC_HIGH,              // calibrated
} value_accuracy_t;

// How a number merged from several sources goes on between two readings of the one whose
// level it keeps (the sensor manager's merge, docs/adr/0049-bsec-every-300-s.md): it moves
// with another source's readings, once the two have been read together. Not a status: the
// number is as good as its status says, and this goes to the diagnostics screen and the log
// alone.
typedef enum {
    FOLLOW_NONE = 0,  // there is no other source for it to move with, or no number
    FOLLOW_WAITS,     // there is, and it has no reading to compare: the number stands
    FOLLOW_MEASURED,  // as measured, the other source's reading beside it
    FOLLOW_MOVED,     // moved by what the other source's has changed by since
} value_follow_t;

typedef struct {
    value_follow_t how;
    uint8_t source_id;  // the other source; 0 for FOLLOW_NONE
} measurement_follow_t;

// The link to the smart home, as the screen shows it
// (docs/adr/0031-the-network-on-the-screen.md): not the link as it is this
// instant, which may flap, but a state it has held for a while
// (core/app/link_hold.h); or, with a session for each report, how the last
// report ended. LINK_OFF is the zero value: a reading built without one has
// no telemetry.
typedef enum {
    LINK_OFF = 0,    // no telemetry configured
    LINK_UNKNOWN,    // configured, and no state has held long enough since start
    LINK_NO_WIFI,    // the network asked for and not up
    LINK_NO_BROKER,  // the network up, no MQTT session
    LINK_FAILED,     // a report's session that ended before the broker had it all
    LINK_SENT,       // a report that the broker has, its session over
    LINK_ONLINE,     // an MQTT session: the readings are being published
} link_status_t;

// What powers the device, as ports/port_power.h reports it
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md). UNKNOWN is the
// zero value: a reading built without a power port shows the battery's
// fields alone, as before there was one.
typedef enum {
    POWER_SOURCE_UNKNOWN = 0,  // no power port, or a board that cannot tell
    POWER_SOURCE_USB,          // VBUS present: USB, charging a cell or not
    POWER_SOURCE_BATTERY,      // no VBUS: the cell is the only supply
} power_source_t;

// What the device is to a PC at the other end of its USB cable
// (docs/adr/0036-the-card-as-a-usb-disk.md). NONE is the zero value: no cable, a charger,
// or a device that cannot tell.
typedef enum {
    USB_LINK_NONE = 0,
    USB_LINK_SERIAL,  // a serial port: its log and its console
    USB_LINK_DISK,    // its card, as an external disk; also while a PC is waited for
    USB_LINK_COUNT,
} usb_link_t;

// What a touch of the screen finds (docs/adr/0025-touch-input-gt911.md). OFF is the zero value:
// a controller asleep, not looked for yet, or none.
typedef enum {
    TOUCH_OFF = 0,
    TOUCH_WORKS,   // it would be answered now
    TOUCH_FAILED,  // the controller does not answer where it should
    TOUCH_STATUS_COUNT,
} touch_status_t;

// What the device does with the card of its recordings
// (docs/adr/0064-the-card-on-the-screen.md), as the first of these that holds.
// SEARCHING is the zero value: nobody has looked yet, or somebody is looking.
typedef enum {
    CARD_SEARCHING = 0,
    CARD_UNAVAILABLE,  // nothing here could record to one
    CARD_LENT,         // an external disk to a PC
    CARD_EJECTED,      // given up on purpose: it may be taken out
    CARD_LOST,         // it was there and does not answer any more
    CARD_UNREADABLE,   // no filesystem on it that the device reads
    CARD_ABSENT,
    CARD_FULL,    // there, and nothing more goes onto it
    CARD_FAILED,  // ... and it refused what was written
    CARD_LOW,     // recorded to, with little room left
    CARD_RECORDING,
    CARD_READY,  // there, before the first reading to record
    CARD_STATUS_COUNT,
} card_status_t;

typedef struct {
    float value;
    value_status_t status;
    uint64_t ts_ms;     // monotonic acquisition time, from port_clock
    uint8_t source_id;  // which sensor_source produced it; 0 = none
    value_accuracy_t accuracy;
} measurement_f32_t;

// The quantities the device measures: the one list of them
// (docs/adr/0048-one-list-of-quantities.md). What treats every quantity alike
// -- the merge, ageing, the recordings and their replay, the state message --
// loops over it; what decides something for each -- a column's name, a
// redraw's delta, a place on a screen -- keeps a table of its own by it. The
// recordings' columns and the state message's keys follow this order: append.
typedef enum {
    QUANTITY_TEMPERATURE = 0,
    QUANTITY_HUMIDITY,
    QUANTITY_PRESSURE,
    QUANTITY_CO2,  // measured, never an estimate from another gas (requirements 13.3)
    QUANTITY_IAQ,
    QUANTITY_VOC_INDEX,
    QUANTITY_GAS_RESISTANCE,
    QUANTITY_COUNT,
} quantity_t;

// A measurement of each quantity, by its name and, in the same storage, by its
// quantity_t: `air.co2_ppm` is `air.by_quantity[QUANTITY_CO2]`. One source's
// reading (ports/port_sensor.h's sensor_sample_t), or the merge of them all.
typedef union {
    struct {  // in quantity_t's order, which measurement.c checks
        measurement_f32_t temperature_c;
        measurement_f32_t humidity_rh;
        measurement_f32_t pressure_hpa;
        measurement_f32_t co2_ppm;
        measurement_f32_t iaq;
        measurement_f32_t voc_index;
        measurement_f32_t gas_resistance_ohm;
    };
    measurement_f32_t by_quantity[QUANTITY_COUNT];
} air_sample_t;

// How full the battery is, in quarters: the steps that leave a percentage of two digits
// whole in its icon (docs/adr/0057-the-home-screen-in-icons.md).
#define BATTERY_BARS 4u

// What the device knows now, for its screens: the air, merged from the
// sources, and beside it what the device says of itself. The state message
// carries the air and a part of its own (core/reporting/mqtt_payload.h).
typedef struct {
    air_sample_t air;

    measurement_f32_t battery_percent;
    measurement_f32_t battery_mv;
    // 0 to BATTERY_BARS: on a battery the percentage's, on USB about how full the cell is
    // (core/app/power_status.h).
    uint8_t battery_bars;
    // Drawn: on USB a bolt stands for a percentage, which the charger's voltage would fake
    // (docs/adr/0043).
    power_source_t power_source;

    touch_status_t touch;  // drawn

    usb_link_t usb;  // drawn; a PC gone for a moment is still there (core/app/app_core.h)

    card_status_t card;  // drawn

    // Drawn: on a battery, a number on the screen reads otherwise than in the last report
    // (docs/adr/0057-the-home-screen-in-icons.md). Decided at each redraw.
    bool unreported;

    link_status_t link;     // held, so that a flapping one redraws nothing (core/app/link_hold.h)
    int8_t wifi_rssi_dbm;   // the Wi-Fi's signal when it was last up; 0 when not known
    uint64_t wall_time_ms;  // real time, if synchronized; 0 otherwise
} air_reading_t;

// Returned by measurement_age_ms() when the age cannot be established: the
// measurement carries no timestamp, or now_ms predates it because the
// monotonic clock restarted (deep sleep is a cold boot). An unknown age is
// always older than any limit, so such a value is never treated as fresh.
#define MEASUREMENT_AGE_UNKNOWN UINT64_MAX

// --- construction ----------------------------------------------------------

// A quantity this source does not provide.
measurement_f32_t measurement_unavailable(void);

// A successful reading. A non-finite value is rejected as VAL_ERROR, so a NaN
// out of a driver cannot reach the UI or the MQTT payload.
measurement_f32_t measurement_ok(float value, uint64_t ts_ms, uint8_t source_id);

// A reading that failed or is not usable yet: VAL_WARMUP, VAL_ERROR. The value
// is zeroed, since no caller may use it.
measurement_f32_t measurement_status(value_status_t status, uint64_t ts_ms, uint8_t source_id);

// --- queries ---------------------------------------------------------------

// True when the measurement carries a number that may be shown or published,
// whether or not it is still fresh (VAL_OK or VAL_STALE).
bool measurement_has_value(const measurement_f32_t *m);

// True when the source rates its own number below calibrated-enough to
// trust its scale: ACC_UNRELIABLE or ACC_LOW. False for ACC_NOT_REPORTED --
// no verdict is not a bad one -- and for ACC_MEDIUM and ACC_HIGH, which the
// screen does not tell apart (docs/adr/0021-measurement-accuracy-and-iaq-levels.md).
bool measurement_low_accuracy(const measurement_f32_t *m);

// True when both carry a number and they differ by strictly more than
// `delta`. A quantity that gained or lost its number has not moved: its status
// changed.
bool measurement_moved(const measurement_f32_t *now, const measurement_f32_t *then, float delta);

// "-", "unreliable", "low", "medium", "high"; never NULL.
const char *measurement_accuracy_name(value_accuracy_t accuracy);

// "none", "waits", "measured", "moved", for logs; never NULL.
const char *measurement_follow_name(value_follow_t how);

// "off", "unknown", "no-wifi", "no-broker", "failed", "sent", "online", for logs; never NULL.
const char *link_status_name(link_status_t link);

// "unknown", "usb", "battery", for logs; never NULL.
const char *power_source_name(power_source_t source);

// Time elapsed since acquisition, or MEASUREMENT_AGE_UNKNOWN.
uint64_t measurement_age_ms(const measurement_f32_t *m, uint64_t now_ms);

// True when the measurement is older than max_age_ms, or already VAL_STALE.
// Statuses that carry no value at all (VAL_UNAVAILABLE, VAL_WARMUP, VAL_ERROR)
// are never stale: they are already worse than stale.
bool measurement_is_stale(const measurement_f32_t *m, uint64_t now_ms, uint32_t max_age_ms);

// --- ageing ----------------------------------------------------------------

// Derive VAL_STALE: demote VAL_OK to VAL_STALE once it is older than
// max_age_ms. Idempotent, and it never revives a value that already aged out.
void measurement_apply_age(measurement_f32_t *m, uint64_t now_ms, uint32_t max_age_ms);

// --- air_reading_t ---------------------------------------------------------

// Reset every measurement to VAL_UNAVAILABLE and everything else to unknown.
void air_reading_init(air_reading_t *r);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_DOMAIN_MEASUREMENT_H
