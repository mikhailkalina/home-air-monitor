// SPDX-License-Identifier: Apache-2.0
//
// The switched 3V3 rail, raised without EPDiy.
//
// PWR_EN -- output QP5 of the 74HCT4094 that also carries the panel's control
// lines -- switches it, for the panel and for the white 4-pin connectors, from
// which a board as sold feeds its sensors (docs/hardware/board_notes.md, "The
// sensor wiring this implies"). EPDiy's init raises it in the normal firmware.
// Two builds never run EPDiy's init and so never raise it:
// CONFIG_HAC_DISPLAY_NULL, and the on-target test app. Sensors on a rail that
// is down sit on the bus unpowered and hold both lines low, which takes the
// RTC and the touch controller down with them -- so those builds call this
// before anything touches the bus. This unit's sensors run from VDD3V3
// (BOARD_SENSORS_ON_VDD3V3); the order serves both.
//
// What it latches is the state EPDiy's epd_poweroff() leaves the register in
// (epd_board_lilygo_t5_47_s3.c): PWR_EN set, the panel's output enable, mode
// and start pulse low, and EPDiy's three rail bits as it leaves them -- which
// drive nothing on this revision. With output enable and the start pulse low
// nothing reaches the glass, though the panel's high-voltage boost runs while
// PWR_EN is up.
//
// Not for a build that runs EPDiy: EPDiy owns the register there, and its
// next write would replace this one anyway.

#ifndef HAC_PLATFORM_ESP32_T5S3_BOARD_POWER_H
#define HAC_PLATFORM_ESP32_T5S3_BOARD_POWER_H

#include <stdbool.h>

#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// Shifts the register out with PWR_EN set and latches it. The rail then
// rises; the caller waits BOARD_SWITCHED_3V3_SETTLE_MS before touching the
// bus, as after EPDiy's init. `log` may be NULL.
void board_power_switched_3v3_on(const port_log_t *log);

// For a build that runs EPDiy and steps the rail itself between EPDiy's
// drives: the display adapter (docs/adr/0043) and the power probe (0042). The
// register as epd_poweroff() leaves it, PWR_EN as asked, the strobe left high
// as EPDiy leaves it. EPDiy's own state still has PWR_EN set, so its next
// epd_poweron() raises the rail if it is down: whoever lowered it raises it
// again first, the log held off PSRAM (log_tee_hold()) and
// BOARD_SWITCHED_3V3_SETTLE_MS waited, before the next flush or anything on
// the bus. Logs nothing: it runs in the rail's inrush.
void board_power_switched_3v3(bool on);

// The register's three lines kept as they are through a sleep -- with
// gpio_deep_sleep_hold_en() a deep one too; they are RTC GPIOs -- so that no
// edge on its clock moves PWR_EN or the panel's lines while the chip sleeps;
// or let go again, which a pad held through a deep sleep needs before
// anything drives it.
void board_power_hold(bool hold);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_BOARD_POWER_H
