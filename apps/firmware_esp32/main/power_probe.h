// SPDX-License-Identifier: Apache-2.0
//
// The power probe (docs/adr/0042-the-power-probe.md): a bench image that runs
// every state and action the firmware could use, each marked on four GPIOs
// (board_markers.h) and logged, while a Power Profiler Kit II records the
// current. Compiled into every build, called only under
// CONFIG_HAC_POWER_PROBE, as epd_calibration.c is.
//
// main.c calls power_probe_early() first of all, power_probe_log_boot() once
// the log is up, and then, by what the boot decided: the usual firmware with
// power_probe_baseline() at its end (step 0), or power_probe_run() in place
// of the event loop (the program), or neither (every other boot).

#ifndef HAC_APPS_FIRMWARE_ESP32_POWER_PROBE_H
#define HAC_APPS_FIRMWARE_ESP32_POWER_PROBE_H

#include <stdbool.h>

#include "adp_display.h"
#include "adp_i2c.h"
#include "adp_input.h"
#include "adp_net.h"
#include "domain/civil_time.h"
#include "port_clock.h"
#include "port_display.h"
#include "port_log.h"
#include "port_net.h"
#include "power_probe_plan.h"
#include "reporting/reporter.h"
#include "sensing/sensor_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const port_log_t *log;
    const port_clock_t *clock;
    port_display_t *display;
    adp_i2c_t *i2c;
    adp_input_t *touch;
    const time_zone_t *zone;
    sensor_manager_t *sensors;  // composed as the usual firmware's: step 2
    port_net_t *net;            // NULL without a network in this image
    adp_net_t *net_adapter;     // ... its adapter, for its phase
    reporter_t *reporter;       // NULL without a broker
} power_probe_deps_t;

// The first thing app_main() does: the pads a deep sleep held let go, the
// markers set up, and the boot's decision taken (power_probe_plan.h) from the
// reset's reason, RTC memory, NVS and the button. A wake from a deep sleep is
// marked on the step line at once. Logs nothing: there is no log yet.
probe_boot_t power_probe_early(void);

// What power_probe_early() decided and why, and the USB sense's level (G1
// of the bench plan), once the log is up.
void power_probe_log_boot(const port_log_t *log);

// Step 0's window, from the end of the usual firmware's start: the window
// line high, and after CONFIG_HAC_POWER_PROBE_BASELINE_S the card ejected
// and a restart into the program. Returns at once.
void power_probe_baseline(const port_log_t *log);

// The program, on a task of its own from the step the boot found; false when
// the task could not be started. Returns at once.
bool power_probe_run(const power_probe_deps_t *deps);

// Once the bus is up, at every boot of a probe image: an SCD41 the program
// left asleep (program 3's last deep sleep) woken -- on VDD3V3 nothing else
// wakes it, short of taking every supply away.
void power_probe_after_bus(adp_i2c_t *i2c, const port_log_t *log);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_POWER_PROBE_H
