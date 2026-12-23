// SPDX-License-Identifier: Apache-2.0
//
// Bring-up diagnostic (CONFIG_HAC_EPD_TEST_PATTERN, main/Kconfig.projbuild),
// run once at startup before the event loop: fill the framebuffer solid black
// and flush it as a full refresh. On this backend that is the vendor's clear --
// the panel visibly cycles to white -- followed by a redraw of the buffer from
// white, so the panel should settle on solid black. That isolates "does the
// panel respond to a drive sequence at all" from "is screen_home's rendering
// correct": a panel that stays blank through this is a driver or wiring
// problem, while one that goes black has been driven correctly and any later
// wrong image is a rendering problem instead. Off by default since phase 2c's
// calibration run drove this panel through every refresh mode; kept for
// bringing up another unit.
//
// Deliberately REFRESH_FULL rather than REFRESH_CLEAR, which is what this
// used while FastEPD was the backend. Under EPDiy, REFRESH_CLEAR is
// the clear alone: a dedicated multi-cycle drive to white that ignores the
// framebuffer by design, which would make a black fill meaningless. Going
// through the ordinary full-refresh path also means this probe exercises the
// same mapping every later frame uses, rather than a path of its own.
//
// ONE whole-panel drive, and then a wait.
// port_display_t::min_full_refresh_interval_ms is what this adapter reports
// to the core as the shortest time the panel tolerates between whole-panel
// refreshes, and core/app/update_policy.c defers every later refresh to
// honour it -- so a boot-time diagnostic that issued two of them two seconds
// apart, and then handed over to a policy that immediately issued a third,
// would be the one place in the firmware contradicting a limit the rest of
// the code treats as the panel's own. The light direction is proved by the
// event loop's own first frame: screen_home renders on a white ground.

#ifndef HAC_APPS_FIRMWARE_ESP32_EPD_TEST_PATTERN_H
#define HAC_APPS_FIRMWARE_ESP32_EPD_TEST_PATTERN_H

#include "port_clock.h"
#include "port_display.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// Flushes the black frame and waits out the panel's minimum full-refresh
// interval.
void epd_test_pattern_run(port_display_t *display, const port_clock_t *clock,
                          const port_log_t *log);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_EPD_TEST_PATTERN_H
