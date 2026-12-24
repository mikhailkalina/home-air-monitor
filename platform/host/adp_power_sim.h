// SPDX-License-Identifier: Apache-2.0
//
// port_power for the simulator and the tests
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md): the source and
// the battery's millivolts are what the command line or a test sets, and stay
// so until set again. The simulator's form:
//
//   --power usb            USB, the node at the charger's float (4,220 mV)
//   --power battery:<mv>   no USB, a cell at <mv> millivolts
//
// and profile:<file>, power_profile.h's, which moves them in time by
// adp_power_sim_set(). Without --power the simulator composes no power port,
// and its bar keeps the "Battery n/a" it always had. A reading can also be
// refused, as the board's ADC2 is while Wi-Fi holds it (adp_power_sim_refuse()).

#ifndef HAC_PLATFORM_HOST_ADP_POWER_SIM_H
#define HAC_PLATFORM_HOST_ADP_POWER_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_status.h"
#include "port_power.h"

#ifdef __cplusplus
extern "C" {
#endif

// The node on USB with no cell, or a full one: the charger's float, as the
// board reads it (docs/hardware/board_log.md, "The battery gauge on the
// board", 2026-11-22).
#define ADP_POWER_SIM_USB_MV 4220u

typedef struct {
    port_power_t port;
    power_source_t source;
    uint16_t battery_mv;
    bool refuse;     // every reading HAL_ERR_BUSY until cleared
    uint32_t reads;  // battery_mv() calls, refused ones included
} adp_power_sim_t;

void adp_power_sim_init(adp_power_sim_t *sim, power_source_t source, uint16_t battery_mv);

port_power_t *adp_power_sim_port(adp_power_sim_t *sim);

void adp_power_sim_set(adp_power_sim_t *sim, power_source_t source, uint16_t battery_mv);

void adp_power_sim_refuse(adp_power_sim_t *sim, bool refuse);

// The command line's value: "usb" or "battery:<mv>", <mv> 1 to 9999. False
// for anything else, the state untouched.
bool adp_power_sim_parse(adp_power_sim_t *sim, const char *arg);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ADP_POWER_SIM_H
