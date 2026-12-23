// SPDX-License-Identifier: Apache-2.0
//
// The RTC at boot (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md),
// once the bus is up.

#ifndef HAC_APPS_FIRMWARE_ESP32_BOOT_CLOCK_H
#define HAC_APPS_FIRMWARE_ESP32_BOOT_CLOCK_H

#include "adp_clock.h"
#include "port_i2c.h"
#include "port_log.h"
#include "wall_clock.h"

#ifdef __cplusplus
extern "C" {
#endif

// The system time from the PCF8563, once the bus is up: a time the chip says
// is valid, and no earlier than ADP_CLOCK_WALL_EARLIEST_MS, sets it; VL set,
// a stopped or undecodable clock, an implausible year or a chip that does not
// answer leaves it as it was -- 0 after a chip reset, whatever a previous
// boot set after a software reset (adp_clock.h), which is then what the
// screen shows. The RTC holds UTC. Logged either way, with the chip's own
// time, so a boot log says what the clock was set from.
wall_clock_source_t boot_clock_from_rtc(port_i2c_t *bus, adp_clock_t *clock, const port_log_t *log,
                                        wall_clock_rtc_health_t *health);

// The RTC's CLKOUT off. Its 32.768 kHz has run since the chip's power-on into
// R38, 10 kOhm to VDD3V3, about 165 uA whenever the board is powered, deep sleep
// included (board_notes.md, "The RTC"; the bench plan's decision 12). Nothing
// here uses it. Each boot, since the chip's own power-on turns it back on.
void boot_clock_clkout_off(port_i2c_t *bus, const port_log_t *log);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_BOOT_CLOCK_H
