// SPDX-License-Identifier: Apache-2.0
//
// The simulated device's supply (--power), and what a battery's day costs it: the port
// the core reads, a cell and USB that stay as they are or follow a file
// (platform/host/power_profile.h), and the count that the summary's days are predicted
// from (platform/host/energy_model.h, an ESTIMATE).

#ifndef HAC_APPS_SIMULATOR_SIM_POWER_H
#define HAC_APPS_SIMULATOR_SIM_POWER_H

#include <stdbool.h>
#include <stdint.h>

#include "adp_power_sim.h"
#include "app/power_policy.h"
#include "app/power_status.h"
#include "energy_meter.h"
#include "power_profile.h"
#include "sim_args.h"

#ifdef __cplusplus
extern "C" {
#endif

// What fills the RAM of a chip that is off in a deep sleep. Not zeros: whatever would go
// on reading it is to be seen.
#define SIM_LOST_MEMORY 0xA5

typedef struct {
    adp_power_sim_t port;
    bool follows_a_file;
    power_profile_t profile;
    energy_meter_t meter;
    power_mode_t mode_shown;  // the last printed
} sim_power_t;

// Reads `args`; false, having said why, when it cannot. `co2_id`: the SCD41's.
bool sim_power_start(sim_power_t *p, const sim_args_t *args, uint8_t co2_id);

// The battery's gauge, in the chip's RAM: at every boot.
void sim_power_set_up(sim_power_t *p, power_status_t *status);

// The supply as it is at `now_ms`, `passed_ms` after the last call.
void sim_power_at(sim_power_t *p, uint64_t now_ms, uint64_t passed_ms);

// When USB comes and wakes a device that sleeps; UINT64_MAX for never.
uint64_t sim_power_next_usb_ms(const sim_power_t *p, uint64_t now_ms);

// A [power] line when the core has gone into another mode.
void sim_power_show_mode(sim_power_t *p, power_mode_t mode, uint64_t now_ms);

// What was done on the battery, what it cost, and for how long a cell would last so.
void sim_power_summary(const sim_power_t *p);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_POWER_H
