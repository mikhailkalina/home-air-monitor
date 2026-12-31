// SPDX-License-Identifier: Apache-2.0
//
// Firmware over the simulated network (docs/adr/0067-firmware-over-the-network.md): somebody who
// offers a newer one, somebody in Home Assistant who asks for it, and an installation as it looks
// from the screen.
//
//   --firmware-script "<t_s>:offer;<t_s>:install;..."
//
// at t_s seconds (platform/host/host_script.h) it is as the word says: `offer`, a newer firmware
// put out through the broker model; `withdraw`, it is taken back; `install`, Home Assistant's
// command; `broken`, from then on the images' server breaks off half way; `mended`, no longer.
//
// Whatever is offered is "installed", a real broker's offer too: nothing is fetched, no signature
// is checked, and the stages take the time that they are thought to take on the board. As the board
// would restart into it, the run is over. Each change is a [firmware] line.

#ifndef HAC_APPS_SIMULATOR_SIM_FIRMWARE_H
#define HAC_APPS_SIMULATOR_SIM_FIRMWARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adp_telemetry_loopback.h"
#include "app/app_core.h"
#include "domain/firmware.h"
#include "host_script.h"
#include "sim_args.h"
#include "sim_telemetry.h"

#ifdef __cplusplus
extern "C" {
#endif

// What runs, by its own account: no release, so any that is offered is newer.
#define SIM_FIRMWARE_VERSION "simulator"

#define SIM_FIRMWARE_MAX_EVENTS 32u

typedef struct {
    host_script_event_t events[SIM_FIRMWARE_MAX_EVENTS];
    size_t event_count;
    size_t next_event;
    sim_telemetry_t *telemetry;      // NULL without a script
    adp_telemetry_loopback_t other;  // whoever offers and asks: another client of the broker's
    bool broken;

    bool installing;
    bool restarts;
    firmware_offer_t offer;  // the one being installed
    size_t stage;            // the next one to tell of
    uint64_t began_ms;
} sim_firmware_t;

// Reads `args`; false, having said why, when it cannot.
bool sim_firmware_start(sim_firmware_t *f, const sim_args_t *args, sim_telemetry_t *t);

// hooks.firmware_install.
bool sim_firmware_install(sim_firmware_t *f, const firmware_offer_t *offer, uint64_t now_ms);

// What the script brings by `now_ms`, whether or not the device is awake. The broker tells it.
void sim_firmware_script(sim_firmware_t *f, uint64_t now_ms);

// Before each step of the core's: how far an installation is.
void sim_firmware_at(sim_firmware_t *f, app_core_t *core, uint64_t now_ms);

// When the script or an installation next does something; UINT64_MAX for never. And the second
// alone, for which the core steps.
uint64_t sim_firmware_next_ms(const sim_firmware_t *f);
uint64_t sim_firmware_next_stage_ms(const sim_firmware_t *f);

// The board would be restarting: its last screen has been told of.
bool sim_firmware_restarts(const sim_firmware_t *f);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_FIRMWARE_H
