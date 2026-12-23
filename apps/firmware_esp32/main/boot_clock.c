// SPDX-License-Identifier: Apache-2.0

#include "boot_clock.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board_config.h"
#include "hal_status.h"
#include "pcf8563.h"

wall_clock_source_t boot_clock_from_rtc(port_i2c_t *bus, adp_clock_t *clock, const port_log_t *log,
                                        wall_clock_rtc_health_t *health)
{
    const bool kept = clock->port.wall_ms(&clock->port) != 0u;
    wall_clock_rtc_t rtc;
    wall_clock_read_rtc(bus, BOARD_RTC_I2C_ADDRESS, ADP_CLOCK_WALL_EARLIEST_MS, &rtc);
    wall_clock_health_read(health, &rtc);

    wall_clock_source_t source = kept ? WALL_CLOCK_SOURCE_KEPT : WALL_CLOCK_SOURCE_NONE;
    if (rtc.usable && adp_clock_set_wall_ms(clock, rtc.unix_ms) == HAL_OK) {
        source = WALL_CLOCK_SOURCE_RTC;
    }

    const log_field_t fields[] = {
        log_str("source", wall_clock_source_name(source)),
        log_str("rtc", wall_clock_rtc_reason(&rtc)),
        log_u64("rtc_unix_ms", rtc.decoded ? rtc.unix_ms : 0u),
        log_bool("kept_across_reset", kept),
        log_u64("wall_ms", clock->port.wall_ms(&clock->port)),
    };
    port_log_write(log, (source == WALL_CLOCK_SOURCE_NONE) ? LOG_LEVEL_WARN : LOG_LEVEL_INFO,
                   "main", "wall clock", fields, sizeof(fields) / sizeof(fields[0]));
    return source;
}

void boot_clock_clkout_off(port_i2c_t *bus, const port_log_t *log)
{
    const hal_status_t st = pcf8563_clkout(bus, BOARD_RTC_I2C_ADDRESS, false);
    const log_field_t fields[] = {log_i64("status", (int64_t)st)};
    port_log_write(log, (st == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, "main", "rtc clkout off",
                   fields, 1u);
}
