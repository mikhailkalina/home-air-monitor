// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen's view model: what the core and the composition
// already know about the device's health, as text and nothing that still
// needs a decision -- the same split as view_model.h, so "what does this say
// when the BME68x keeps failing" is a unit test over plain data
// (tests/unit/test_diagnostics_view.c).
//
// It is handed facts of its own kind (diag_facts_t) and knows none of the
// modules they come from: core/app/diagnostics_facts.h reads the sensor
// manager, the recorder and the reporter into them
// (docs/adr/0046-one-direction-between-the-cores-directories.md).
//
// It shows (docs/adr/0025-touch-input-gt911.md):
//
//   * each sensor source the manager drives: its name, its state --
//     "starting" until its first init() succeeds, "running", "failing" once
//     a read or start failed and none succeeded since, "restarting" while it
//     waits out the backoff before init() again -- its failures and its
//     restarts since boot;
//   * each reading the home screen shows, gas resistance in IAQ's place where
//     nothing gives one (view_model_quantity()): both are of one sensor and
//     warm up together, so a line for each would say the same twice. Of each
//     its status in the home screen's words, its accuracy where the source
//     gives one, and which source the merge took it from -- a temperature
//     "from scd4x" is the fallback at work. Where the source is a slow one
//     and another measures the same more often, the accuracy's place says
//     what the number does between two readings of its own
//     (docs/adr/0049-bsec-every-300-s.md): "waits for scd4x", it stands;
//     "as measured", just read; "follows scd4x";
//   * the network (docs/adr/0031-the-network-on-the-screen.md): the Wi-Fi
//     link's state, the network's name, the signal and the device's address;
//     the MQTT session's state, the state messages sent, the messages the
//     adapter refused, and the local time the last state message went;
//   * whether the wall clock is set, and from where when the composition
//     says;
//   * the card: what the recorder does with it, or why it has none, and of one that is there its
//     type, its size and how much of it is free;
//   * the devices beside the sensors that no sensor manager drives -- the
//     touch controller and the RTC -- as the composition finds them: a state
//     in the sources' words where they fit ("starting", "running") and words
//     of their own where they do not ("asleep", "missing", "no time"), the
//     transfers that failed since boot, and one detail each -- the bus
//     address the touch controller answers at, which moves between its two
//     (board_log.md, "The touch panel on the board"), and the RTC's drift
//     against the network's time
//     (docs/adr/0041-touch-rtc-and-battery-on-the-diagnostics-screen.md);
//   * the power: where it comes from, the status bar's percentage and the millivolts behind it.
//
// The screen is a developer's, up for minutes while someone tests the device,
// and it is live: everything it draws redraws as soon as it changes
// (diag_view_equal() compares all of it), with a partial refresh at once --
// not held to a sensor cycle, not counted against the budget -- and the loop
// looks at it every second while it is up
// (docs/adr/0038-the-diagnostics-screen-is-a-developers.md and its
// amendment). Partial refreshes are not saved on it: the full refresh home
// clears what they leave. What moves most often is the signal, which the
// network adapter reads every 10 s, and the battery's millivolts, a median
// that moves at every burst, 12 s apart: a redraw each, every 10 s or so.
//
// What it shows is chosen for what it says, not for what it costs. The slot
// states fold IDLE and MEASURING into "running": they are the phases of every
// measurement, not the source's health, and a forced-mode BME68x passes
// through both every cycle -- the word would flicker, not inform. "joining"
// covers a whole outage, every attempt and the backoff between them, as one
// state. The link the status bar shows (core/app/link_hold.h) is not on
// this screen: it is the MQTT line's state, said twice, a minute late.
// Neither is it compared: compared and not drawn, a change of it made a
// redraw due whose picture was the one on the glass -- an empty diff, tried
// again every second until the screen timed out
// (docs/adr/0034-a-change-of-screen-is-a-full-refresh.md, amending
// docs/adr/0031-the-network-on-the-screen.md).

#ifndef HAC_CORE_UI_DIAGNOSTICS_VIEW_H
#define HAC_CORE_UI_DIAGNOSTICS_VIEW_H

#include <stdbool.h>
#include <stdint.h>

#include "domain/card.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "port_net.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The most sources the screen has lines for; core/app/diagnostics_facts.c
// checks that it is the sensor manager's own bound.
#define DIAG_MAX_SLOTS 4u

// A source's name as the screen keeps it; the renderer shortens it further
// to fit its column.
#define DIAG_NAME_MAX 24

// Counts are shown up to this, then as "999+": the widest text a count can
// be, so the layout holds whatever the device has been through.
#define DIAG_COUNT_SHOWN_MAX 999u
#define DIAG_COUNT_TEXT_MAX 8  // "999+"

#define DIAG_LINE_MAX 40

// The network's name as the screen keeps it: every octet the port gives,
// those outside printable ASCII as '?'; the renderer shortens it to its
// column.
#define DIAG_SSID_MAX (PORT_NET_SSID_MAX + 1u)

// The network section's short texts: "-127 dBm", "255.255.255.255",
// "sent 999k+", "refused 999+", "last 15.10 23:58".
#define DIAG_SHORT_TEXT_MAX 20

// The state messages sent are counted exactly up to this, then in whole
// thousands -- "sent 12k" -- up to DIAG_SENT_THOUSANDS_MAX of them, then
// "sent 999k+": a device sends some 1,500 a day, and the column has room for
// four digits and a suffix.
#define DIAG_SENT_EXACT_MAX 9999u
#define DIAG_SENT_THOUSANDS_MAX 999u
#define DIAG_SENT_PER_THOUSAND 1000u

// The RTC's drift is shown with a tenth of a ppm up to this, in whole ppm up
// to DIAG_DRIFT_WHOLE_MAX_PPM, and at that past it: a crystal is off by tens
// of ppm, and the column has room for "drift -99.9 ppm" and "drift -999 ppm".
#define DIAG_DRIFT_TENTHS_MAX_PPM 99.9f
#define DIAG_DRIFT_WHOLE_MAX_PPM 999.0f

// How a sensor source is.
typedef enum {
    DIAG_SOURCE_STARTING = 0,  // no init() has succeeded yet
    DIAG_SOURCE_RUNNING,
    DIAG_SOURCE_FAILING,     // a read or a start failed, and none succeeded since
    DIAG_SOURCE_RESTARTING,  // waiting out the backoff before init() again
} diag_source_state_t;

typedef struct {
    const char *name;  // NULL: shown as "?"
    uint8_t id;        // measurement_f32_t's source_id for its readings
    diag_source_state_t state;
    uint32_t failures;  // since boot
    uint32_t restarts;  // since boot, the first start not counted
} diag_source_t;

typedef enum {
    DIAG_RECORDER_NONE = 0,  // no recorder: "off"
    DIAG_RECORDER_WAITING,   // nothing to record yet
    DIAG_RECORDER_ON,
    DIAG_RECORDER_NO_MEDIUM,
    DIAG_RECORDER_FULL,
    DIAG_RECORDER_FAILED,
} diag_recorder_state_t;

typedef struct {
    bool present;                // telemetry configured; without it nothing below is read
    bool has_net;                // a network to ask; without one the next three say nothing
    net_state_t net;             // the link as it is now, not held
    int8_t rssi_dbm;             // while up
    net_info_t net_info;         // its name, and the address while up
    bool session;                // an MQTT session now
    uint32_t state_messages;     // sent since boot
    uint32_t refusals;           // messages the adapter refused since boot
    bool published;              // a state message has gone out since boot
    uint64_t last_published_ms;  // and when the last one went, on port_clock
} diag_network_t;

// How a device beside the sensors is, as the composition finds it.
typedef enum {
    DIAG_DEVICE_NONE = 0,  // none in this build: no line
    DIAG_DEVICE_STARTING,  // not looked for yet
    DIAG_DEVICE_RUNNING,   // answering; an RTC holding a time to use
    DIAG_DEVICE_ASLEEP,    // put to sleep on purpose
    DIAG_DEVICE_MISSING,   // not answering where it should
    DIAG_DEVICE_NO_TIME,   // an RTC that answers and holds no time to use
} diag_device_state_t;

typedef struct {
    diag_device_state_t state;
    uint32_t failures;  // reads that failed since boot
    uint8_t address;    // the bus address it answers at; 0 when not known
} diag_touch_t;

typedef struct {
    diag_device_state_t state;
    uint32_t failures;  // writes that failed since boot
    bool drift_known;
    float drift_ppm;  // against the network's time, last measured; positive: it gains
} diag_rtc_t;

typedef enum {
    DIAG_DEVICE_TOUCH = 0,
    DIAG_DEVICE_RTC,
    DIAG_DEVICE_COUNT,
} diag_device_id_t;

typedef struct {
    char name[DIAG_NAME_MAX];
    const char *state;  // "starting", "running", "failing", "restarting"
    bool trouble;       // failing or restarting
    char failures[DIAG_COUNT_TEXT_MAX];
    char restarts[DIAG_COUNT_TEXT_MAX];
} diag_slot_view_t;

typedef struct {
    const char *label;   // "CO2", "Temperature", ...
    const char *status;  // "ok", "warm", "stale", "ERR", "n/a" -- the home screen's words
    // The accuracy, "high" to "unreliable", where its source reports one; else how the
    // number goes on, "waits for scd4x", "as measured", "follows scd4x"; or "-".
    char note[DIAG_LINE_MAX];
    char source[DIAG_NAME_MAX];  // the name of the slot it came from, "" when none
    bool trouble;                // an error, or a number its source has not calibrated
} diag_field_view_t;

typedef struct {
    const char *name;   // "touch", "rtc"
    const char *state;  // "starting", "running", "asleep", "missing", "no time"
    bool trouble;       // missing, or no time
    char failures[DIAG_COUNT_TEXT_MAX];
    char detail[DIAG_SHORT_TEXT_MAX];  // "at 0x5D", "drift -20.8 ppm", "drift -"; "" for none
} diag_device_view_t;

typedef struct {
    diag_slot_view_t slots[DIAG_MAX_SLOTS];
    uint8_t slot_count;
    // The devices the composition has, touch first; device_count of them.
    diag_device_view_t devices[DIAG_DEVICE_COUNT];
    uint8_t device_count;
    diag_field_view_t fields[VM_FIELD_COUNT];

    // The card: "recording", "waiting" for something to record, "off" without a recorder; "no
    // card", "no FAT", "ejected", "USB disk", "full", "failed".
    const char *card_state;
    bool card_trouble;                    // nothing can be recorded to it
    char card_size[DIAG_SHORT_TEXT_MAX];  // "SDHC 14.4 GB"; "" while none is mounted
    char card_free[DIAG_SHORT_TEXT_MAX];  // "14.2 GB free"; "" while it is not known

    // The network (above).
    bool network_present;    // a reporter: telemetry configured
    const char *wifi_state;  // "up", "joining", "failed", "off"; "-" without a network port
    bool wifi_trouble;       // telemetry, and the link not up
    char ssid[DIAG_SSID_MAX];
    char rssi[DIAG_SHORT_TEXT_MAX];     // "-61 dBm"; "" while not up
    char address[DIAG_SHORT_TEXT_MAX];  // "192.0.2.10"; "" while not up
    const char *broker_state;           // "online", "offline"; "off" without telemetry
    bool broker_trouble;                // telemetry, and no session
    char sent[DIAG_SHORT_TEXT_MAX];     // "sent 412", "sent 12k", "sent 999k+"; "" without
    char refused[DIAG_SHORT_TEXT_MAX];  // "refused 0" ... "refused 999+"; "" without
    bool refused_trouble;               // a refusal since start
    // "last 14:07", "last 15.10 23:58", "last --:--" without a wall clock,
    // "last -" before the first; "" without telemetry.
    char last[DIAG_SHORT_TEXT_MAX];

    bool clock_set;
    const char *clock_source;  // where the time came from, as it is given; NULL for not said

    // The supply: "USB", "battery", or "-" where nothing tells (docs/adr/0043).
    const char *power;
    // "74 %", the status bar's number, "n/a", "ERR"; "" on USB, where it is the charger's float
    // and no cell's charge. And "3976 mV" whenever the gauge has a voltage, a cell's or not; ""
    // without one.
    char battery[DIAG_SHORT_TEXT_MAX];
    bool battery_trouble;  // the gauge in error: no burst for minutes
    char battery_mv[DIAG_SHORT_TEXT_MAX];
} diag_view_t;

typedef struct {
    const air_reading_t *reading;           // required
    diag_source_t sources[DIAG_MAX_SLOTS];  // the first source_count of them
    uint8_t source_count;
    measurement_follow_t follows[QUANTITY_COUNT];  // how each of reading->air goes on
    diag_recorder_state_t recorder;
    card_facts_t card;  // left zero: the recorder's state says all
    // Where the wall clock came from, in the composition's word -- "rtc",
    // "sntp", "--wall-time" -- or NULL. Shown only while it is set.
    const char *clock_source;
    diag_network_t network;
    // port_clock's time at which reading->wall_time_ms was read, and the zone
    // the time of the last message is shown in; without a zone it is not.
    uint64_t now_ms;
    const time_zone_t *zone;
    // The devices beside the sensors, as the composition finds them; left
    // zero, DIAG_DEVICE_NONE: no line.
    diag_touch_t touch;
    diag_rtc_t rtc;
} diag_facts_t;

void diag_view_build(diag_view_t *v, const diag_facts_t *facts);

// What the menu says of all that in a word (ui/screen_menu.h): how much of the device does not do
// what it is there for, and whether that is known yet. Each part counts as one:
//
//   a sensor that fails or is started over; or, with every one of them well, readings in error
//   the touch controller that does not answer, the clock that does not or has no time
//   the way to Home Assistant, as the home screen's bar has it (reading->link)
//   the card, full, or refusing what is written, or not to be read
//   the battery's gauge
//
// What once failed and works again is none, nor is a card that somebody took out, nor a number that
// its source has not calibrated yet.
typedef struct {
    bool known;  // false until every sensor has started once, and without any
    uint8_t troubles;
} diag_health_t;

diag_health_t diag_health(const diag_facts_t *facts);

// Whether the screen showing `b` has nothing to redraw for `a`: everything
// either would draw is the same. Everything it compares is drawn, and
// everything drawn is compared.
bool diag_view_equal(const diag_view_t *a, const diag_view_t *b);

// "starting", "running", "failing", "restarting"; never NULL.
const char *diag_view_source_state(diag_source_state_t state);

// "starting", "running", "asleep", "missing", "no time" for a device; NULL
// for DIAG_DEVICE_NONE.
const char *diag_view_device_state(diag_device_state_t state);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_DIAGNOSTICS_VIEW_H
