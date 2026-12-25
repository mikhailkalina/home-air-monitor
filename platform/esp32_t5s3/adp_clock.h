// SPDX-License-Identifier: Apache-2.0
//
// port_clock over esp_timer_get_time(): microseconds since this boot, truncated to
// milliseconds, after what the clock had reached before it.
//
// esp_timer starts from 0 at every boot, a wake from deep sleep too; the RTC timer runs
// through the sleep. adp_clock_prepare_sleep() keeps both, and the wake goes on from
// there by what the RTC timer says has passed (adp_clock_pure.h, docs/adr/0053). At any
// other boot now_ms() starts from 0.
//
// The RTC timer's own pace is the chip's RC oscillator, calibrated at each boot against
// the crystal and off by what the temperature has moved it since: an error of the
// intervals across a sleep, of a fraction of a percent, which nothing here corrects. The
// wall time does not carry it: the RTC sets it at each wake (main/boot_clock.h).
//
// wall_ms() is ESP-IDF's system time -- gettimeofday() -- and
// adp_clock_set_wall_ms() sets it with settimeofday(). The composition sets
// it from the PCF8563 at boot and from the console's time_set; SNTP
// (apps/firmware_esp32/main/net_time.c) sets the same system time through
// ESP-IDF's own settimeofday(), and needs nothing here
// (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md).
//
// Until something has set it, wall_ms() is 0, as ports/port_clock.h promises
// for an unsynchronized clock: a system time before ADP_CLOCK_WALL_EARLIEST_MS
// is one nobody set. At a power-on ESP-IDF's system time starts from the epoch:
// its "boot time" lives in two RTC_CNTL store registers, which a power-on
// clears (components/newlib/src/port/esp_time_impl.c, ESP-IDF 5.5). Every other
// reset seen on the board -- esp_restart(), a watchdog's, a USB host's, a
// brownout's -- leaves the registers and the RTC timer under them running, so
// the system time a previous boot set comes back still running, before anything
// reads the RTC (the boot's `kept_across_reset=true`).

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_CLOCK_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_CLOCK_H

#include <stdint.h>

#include "adp_clock_pure.h"
#include "hal_status.h"
#include "port_clock.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: the earliest system time wall_ms() believes, 2026-01-01T00:00:00Z.
// Nothing this firmware sets can be earlier -- none of it existed before
// then -- and an RTC that says otherwise has not been set by it either, so
// the composition holds the PCF8563's time to the same floor.
#define ADP_CLOCK_WALL_EARLIEST_MS 1767225600000ull

typedef struct {
    port_clock_t port;
    const port_log_t *log;  // may be NULL; port_log_write() is NULL-safe
} adp_clock_t;

// `log` is borrowed and may be NULL (before a logger exists, or if none is
// wanted); delay_ms() uses it to report each call's requested and actual
// duration at LOG_LEVEL_DEBUG -- see the reasoning in adp_clock.c and
// docs/adr/0006-delay-ms-rounds-up-a-full-extra-tick.md for why that number
// is worth watching.
void adp_clock_init(adp_clock_t *c, const port_log_t *log);

const port_clock_t *adp_clock_port(const adp_clock_t *c);

// Where this boot's now_ms() started, whichever adp_clock_t is asked, and before one is
// set up: for what stamps the log's lines before (main/log_tee.h).
const adp_clock_start_t *adp_clock_boot(void);

// now_ms() at a moment stamped with esp_timer's time in this boot: an interrupt's.
uint64_t adp_clock_ms_at(uint64_t timer_us);

// How long the chip has had its power, by the RTC timer: through every reset and sleep
// but a power-on, which it starts from 0 at.
uint64_t adp_clock_powered_ms(void);

// Just before a deep sleep, and nowhere else: what now_ms() is to go on from.
void adp_clock_prepare_sleep(void);

// Sets the system time -- what wall_ms() returns from then on -- to
// `unix_ms`, milliseconds since the epoch, UTC. HAL_ERR_INVALID_ARG, with the
// system time unchanged, for a time before ADP_CLOCK_WALL_EARLIEST_MS;
// HAL_ERR_IO if settimeofday() refuses it.
hal_status_t adp_clock_set_wall_ms(adp_clock_t *c, uint64_t unix_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_CLOCK_H
