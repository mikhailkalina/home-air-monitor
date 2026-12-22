// SPDX-License-Identifier: Apache-2.0
//
// port_power for this board (ports/port_power.h;
// docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md): the source from
// G1, the owner's divider from VBUS to IO10, read as a digital level; the
// battery's millivolts from a burst of reads of the cell's divider on GPIO14
// (board_battery.h), whose ADC2 Wi-Fi may hold -- a burst refused whole is
// HAL_ERR_BUSY.
//
// Without G1 (BOARD_USB_SENSE_FITTED 0) source() says POWER_SOURCE_UNKNOWN:
// IO10 would float.

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_POWER_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_POWER_H

#include <stdbool.h>
#include <stdint.h>

#include "board_battery.h"
#include "hal_status.h"
#include "port_log.h"
#include "port_power.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: conversions in one burst, one after another: enough that the ADC's
// noise averages out, few enough to be nothing on the event loop beside the
// sensors' transfers. 16 since ADR 0040, about 1.3 ms.
#define ADP_POWER_BURST_READS 16u

typedef struct {
    port_power_t port;
    bool sense_ready;            // IO10 configured as an input
    bool adc_ready;              // board_battery_init() succeeded
    board_battery_burst_t last;  // the last burst, for the minute's log line
} adp_power_t;

// IO10 as an input without pulls -- G1 is the pull-down -- and the battery's
// ADC. Logs what failed; `log` may be NULL. Returns HAL_OK even without the
// ADC: battery_mv() then answers HAL_ERR_NOT_READY.
hal_status_t adp_power_init(adp_power_t *p, const port_log_t *log);

port_power_t *adp_power_port(adp_power_t *p);

// The last burst's details: what the minute's "battery: sample" line logs.
const board_battery_burst_t *adp_power_last_burst(const adp_power_t *p);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_POWER_H
