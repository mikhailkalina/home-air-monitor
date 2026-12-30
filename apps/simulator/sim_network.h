// SPDX-License-Identifier: Apache-2.0
//
// What the simulated device's screens say of its network and its broker, and its setup from a
// phone (docs/adr/0066-the-network-set-up-from-a-phone.md). The network is --telemetry's; without
// it none is set up. The setup opens as the board's does, by name and password, and takes the
// network away for as long; there is no phone that could join it, so nothing ever comes back.
// Each change is a [setup] line.

#ifndef HAC_APPS_SIMULATOR_SIM_NETWORK_H
#define HAC_APPS_SIMULATOR_SIM_NETWORK_H

#include <stdint.h>

#include "domain/network.h"
#include "sim_telemetry.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    network_setup_state_t setup;
    uint64_t open_at_ms;  // while it is opening
} sim_network_t;

// Somebody opens the setup, or it is over. `t` is NULL without telemetry.
void sim_network_set_up(sim_network_t *n, sim_telemetry_t *t, bool open, uint64_t now_ms);

// Before each step of the core's.
void sim_network_at(sim_network_t *n, uint64_t now_ms);

// When it next does something by itself; UINT64_MAX for never.
uint64_t sim_network_next_ms(const sim_network_t *n);

network_facts_t sim_network_facts(const sim_network_t *n, const sim_telemetry_t *t);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_NETWORK_H
