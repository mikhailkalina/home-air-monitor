// SPDX-License-Identifier: Apache-2.0
//
// The power port: what powers the device, and the battery's voltage
// (docs/architecture.md 5.6; docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md).
//
// On the board the source is VBUS through the owner's divider G1 on IO10 and
// the voltage a burst of ADC reads of the cell's divider on GPIO14
// (platform/esp32_t5s3/adp_power.c); in the simulator both are what its
// command line or a test sets (platform/host/adp_power_sim.c). The core turns
// the voltage into a percentage itself (core/app/battery_gauge.h,
// core/app/power_status.h): the table is the cell's, not the port's.
//
// Putting the device to sleep is not here: the core only says whether it may
// (core/app/app_core.h, app_core_prepare_sleep()), and the platform does it
// (docs/adr/0051-what-survives-a-deep-sleep.md).

#ifndef HAC_PORTS_PORT_POWER_H
#define HAC_PORTS_PORT_POWER_H

#include <stdint.h>

#include "domain/measurement.h"
#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct port_power_s port_power_t;

struct port_power_s {
    // What powers the device now. Never waits, never fails: a board that
    // cannot tell -- no sense line fitted -- says POWER_SOURCE_UNKNOWN, and
    // says it every time.
    power_source_t (*source)(const port_power_t *self);

    // The battery's node, read now, in millivolts at the cell: HAL_OK and *mv.
    // HAL_ERR_BUSY when the converter is someone else's for the moment -- on
    // the board Wi-Fi holds ADC2 -- and nothing was read; HAL_ERR_NOT_READY
    // with no converter at all; HAL_ERR_INVALID_ARG for a NULL `mv`. Only
    // HAL_OK writes *mv. A few conversions, never a wait on another task.
    //
    // What it reads is the node, not a state of charge: with USB in and no
    // cell it is the charger's float, about 4.22 V on this board, which a full
    // cell reads too. Telling them apart is source()'s, and the gauge's.
    hal_status_t (*battery_mv)(port_power_t *self, uint16_t *mv);

    void *impl;
};

#ifdef __cplusplus
}
#endif

#endif  // HAC_PORTS_PORT_POWER_H
