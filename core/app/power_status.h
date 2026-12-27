// SPDX-License-Identifier: Apache-2.0
//
// The power port turned into the reading's four power fields
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md): the source as it
// is now, the battery gauge's percentage and millivolts from a reading
// of the cell when the gauge wants one (core/app/battery_gauge.h), and the
// bars of the battery's icon.
//
// The bars on USB (docs/adr/0057-the-home-screen-in-icons.md). The node then reads the
// charger, and no percentage; but its voltage creeps up as a cell fills. So the bars start
// from the last percentage before the plug, where there was one, and that voltage only
// raises them: while USB stays in they never fall, at most BATTERY_BARS redraws a charge.
// A node without a cell reads as a full one.
//
// Both event loops call power_status_step() after each poll, as they did the
// composition's battery hook (docs/adr/0040): the sensors wake them every few
// seconds, so the gauge's pace needs no deadline of its own.
//
// Pure but for the port's two calls: no clock, no allocation, every time from
// the caller.

#ifndef HAC_CORE_APP_POWER_STATUS_H
#define HAC_CORE_APP_POWER_STATUS_H

#include <stdint.h>

#include "app/battery_gauge.h"
#include "domain/measurement.h"
#include "hal_status.h"
#include "port_power.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    port_power_t *power;
    battery_gauge_t gauge;
    hal_status_t last_status;  // the last reading's; HAL_ERR_NOT_READY before one
    uint16_t last_mv;          // ... its millivolts, when it was HAL_OK
    power_source_t source;     // the last step's, to see the supply change
    uint8_t usb_bars;          // on USB: the most so far
} power_status_t;

// What it goes on with after a deep sleep.
typedef struct {
    battery_gauge_kept_t gauge;
    power_source_t source;
} power_status_kept_t;

// `power` must not be NULL: a composition without a power port calls none of
// this, and its reading keeps POWER_SOURCE_UNKNOWN and the battery unavailable.
void power_status_init(power_status_t *ps, port_power_t *power, const battery_gauge_config_t *cfg);

// The source now; a reading of the cell when the gauge is due for one -- a
// refused one (HAL_ERR_BUSY) counts as a failed burst, as before; and the
// reading's power_source, battery_percent, battery_mv and battery_bars filled.
//
// A change of source starts the gauge over, and so reads the cell in the same
// step: what the gauge held was read on the other supply -- on USB the
// charger's float, about 4.22 V, which a cell just unplugged does not hold --
// and its median would have shown it for most of a minute (seen on the board,
// 2026-12-22: "Battery 100 %" after an unplug, then a step down).
void power_status_step(power_status_t *ps, uint64_t now_ms, air_reading_t *reading);

// The two halves of a deep sleep: what to keep, and a status just set up going on
// with it. A supply that changed during the sleep starts the gauge over at the next
// step, as above.
void power_status_keep(const power_status_t *ps, power_status_kept_t *out);
void power_status_resume(power_status_t *ps, const power_status_kept_t *kept);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_POWER_STATUS_H
