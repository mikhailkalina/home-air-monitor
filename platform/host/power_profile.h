// SPDX-License-Identifier: Apache-2.0
//
// A supply over time, from a file: the cell running down, and USB plugged in and pulled
// out (scenarios/battery_drain.csv). The columns, all of them, in this order:
//
//   t_offset_s,battery_percent,battery_mv,charging,status
//
// `charging` is 1 while USB is in. The cell's millivolts go in a line from one row to the
// next, and stay at the last one's after it. `battery_percent` is the file's own remark:
// the device's gauge works the percentage out itself. `status` is not used.

#ifndef HAC_PLATFORM_HOST_POWER_PROFILE_H
#define HAC_PLATFORM_HOST_POWER_PROFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/measurement.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POWER_PROFILE_MAX_ROWS 256u
#define POWER_PROFILE_NEVER UINT64_MAX

typedef struct {
    uint64_t at_ms;
    uint16_t mv;
    bool usb;
} power_profile_row_t;

typedef struct {
    power_profile_row_t rows[POWER_PROFILE_MAX_ROWS];
    size_t count;
} power_profile_t;

// False, with a sentence in `err` saying what is wrong and on which line, for a file that
// cannot be read, another header, a row that is not such, a time that does not go
// forward, or more rows than fit.
bool power_profile_load(power_profile_t *p, const char *path, char *err, size_t err_cap);

power_source_t power_profile_source(const power_profile_t *p, uint64_t now_ms);
uint16_t power_profile_mv(const power_profile_t *p, uint64_t now_ms);

// When USB comes next, after `now_ms`: what wakes a device that sleeps on its battery.
uint64_t power_profile_next_usb_ms(const power_profile_t *p, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_POWER_PROFILE_H
