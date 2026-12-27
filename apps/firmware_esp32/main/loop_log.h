// SPDX-License-Identifier: Apache-2.0
//
// What the event loop says in the log, and so on the card: the core tells what
// happened (core/app/app_core.h, app_observer_t) and this words it -- each
// redraw and how it ended, taps, changes of screen and of the link shown, what
// the reporter published -- and once a minute every source's latest sample and
// the battery's, and the temperature and humidity shown, which two sensors have
// a part in (docs/adr/0049): whose numbers they are, and what they do until
// their source's next reading. On a battery, whose wakes are shorter, each
// source's sample as it is taken.
//
// These lines are read back from the card, by eye and by scripts, months
// later: a changed name or field breaks a comparison with the days before.
// Tested on the host from this location (tests/unit/test_loop_log.c).

#ifndef HAC_APPS_FIRMWARE_ESP32_LOOP_LOG_H
#define HAC_APPS_FIRMWARE_ESP32_LOOP_LOG_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_core.h"
#include "app/power_status.h"
#include "board_battery.h"
#include "domain/measurement.h"
#include "port_log.h"
#include "sensing/sensor_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

// What the hourly line counts, as the reporter had it at the last one.
typedef struct {
    uint32_t state;
    uint32_t heartbeats;
    uint32_t discovery;
    uint32_t sessions;
    uint32_t lost;
    uint32_t refused;
} loop_log_counts_t;

// Whose number is shown, and how it goes on.
typedef struct {
    uint8_t source_id;
    value_follow_t follow;
} loop_log_origin_t;

typedef struct {
    const port_log_t *log;
    const sensor_manager_t *sensors;
    const power_status_t *power;
    const board_battery_burst_t *burst;  // the last one read, for the battery's line

    uint64_t booted_ms;
    uint64_t next_sample_ms;
    uint64_t logged_ms[SENSOR_MANAGER_MAX_SOURCES];  // the last sample logged, when it was taken
    power_source_t source;
    loop_log_origin_t temperature;  // as last logged
    loop_log_origin_t humidity;
    loop_log_counts_t counted;
    uint64_t next_hour_ms;
} loop_log_t;

// Everything is borrowed for the life of the firmware, and none may be NULL. `now_ms`: the
// boot's time, which tells its own readings from those of before a deep sleep.
void loop_log_init(loop_log_t *l, const port_log_t *log, const sensor_manager_t *sensors,
                   const power_status_t *power, const board_battery_burst_t *burst,
                   uint64_t now_ms);

// For app_core_deps_t.
app_observer_t loop_log_observer(loop_log_t *l);

// app_hooks_t's on_reading: once a minute the samples, on a battery each as it
// comes, and a line at once whenever USB comes or goes (docs/adr/0043), or
// another source's number is shown, or it goes on another way.
void loop_log_reading(loop_log_t *l, const air_reading_t *reading, uint64_t now_ms);

// app_hooks_t's first_redraw_over, with the time, which the board's "radio
// started" line is read against.
void loop_log_first_frame(const loop_log_t *l, bool shown, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_LOOP_LOG_H
