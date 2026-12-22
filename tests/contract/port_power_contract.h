// SPDX-License-Identifier: Apache-2.0
//
// Contract that every port_power_t implementation must satisfy
// (ports/port_power.h; docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md):
// source() never waits and names one of the three sources, the same each time
// while nothing changes; battery_mv() takes a few conversions at most,
// answers only with its four statuses, writes the millivolts on HAL_OK alone,
// and those are a node's, not nonsense; and both follow the supply when it
// changes.
//
// The shared body: cmake/sources_contract.cmake compiles this file,
// unmodified, into the host runner (tests/contract/test_port_power_contract.c,
// against adp_power_sim) and into the ESP-IDF hac_contract component, whose
// on-target runner (tests/contract/esp32/test_port_power_contract.c) holds
// adp_power -- G1 on IO10 and the cell's divider on GPIO14 -- to it. No stdio,
// no malloc, no harness.
//
// A runner that cannot change the supply -- the board, on the bench's USB --
// leaves `set` NULL, and the checks that need it are reported as not
// exercised. Plugging and unplugging is the board check
// (docs/hardware/board_notes.md, open item "USB sensed and the rail down").

#ifndef HAC_TESTS_CONTRACT_PORT_POWER_CONTRACT_H
#define HAC_TESTS_CONTRACT_PORT_POWER_CONTRACT_H

#include <stdint.h>

#include "contract_report.h"
#include "port_clock.h"
#include "port_power.h"

#ifdef __cplusplus
extern "C" {
#endif

// How long one source() may take: a pin's level.
#define PORT_POWER_CONTRACT_MAX_SOURCE_MS 2u

// How long one battery_mv() may take: the board's burst is 32 conversions,
// about 1.3 ms (board_notes.md, "The battery gauge on the board").
#define PORT_POWER_CONTRACT_MAX_READ_MS 20u

// The most a node can read through the board's divider, 2 x 3.3 V; a cell
// never holds more than 4.4 V, USB less than 5.5 V.
#define PORT_POWER_CONTRACT_MAX_MV 6600u

// How far a reading may be from the millivolts the runner set: conversions
// round, and the board's divider is 1 %.
#define PORT_POWER_CONTRACT_MV_TOLERANCE 50u

typedef struct {
    // The clock to time the calls against.
    const port_clock_t *clock;

    // The supply made `source` with the node at `mv`. NULL where the runner
    // cannot.
    void (*set)(void *ctx, power_source_t source, uint16_t mv);

    void *ctx;
} port_power_contract_env_t;

// Exercises `p` and reports each check through `report`. Returns the number of
// checks that failed (0 means the implementation satisfies the contract).
unsigned port_power_contract_run(port_power_t *p, const port_power_contract_env_t *env,
                                 contract_report_fn report, void *report_ctx);

#ifdef __cplusplus
}
#endif

#endif  // HAC_TESTS_CONTRACT_PORT_POWER_CONTRACT_H
