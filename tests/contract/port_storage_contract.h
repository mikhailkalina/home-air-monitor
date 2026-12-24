// SPDX-License-Identifier: Apache-2.0
//
// Contract that every port_storage_t implementation must satisfy
// (ports/port_storage.h; docs/adr/0051-what-survives-a-deep-sleep.md): a value or
// the retained block is read back as it was set, replaced whole, none at another
// size, and left alone by a call that was refused; the same keys and sizes are
// refused everywhere; and each kind outlives what the port says it does.
//
// The shared body: cmake/sources_contract.cmake compiles this file, unmodified,
// into the host runner (tests/contract/test_port_storage_contract.c, against
// adp_storage_host) and into the ESP-IDF hac_contract component, whose on-target
// runner (tests/contract/esp32/test_port_storage_contract.c) holds adp_storage --
// NVS and RTC slow memory -- to it. No stdio, no malloc, no harness.
//
// It leaves its keys behind, "ct_" and what follows, each a byte long.
//
// A runner that cannot cut the power -- the board, in one boot -- leaves
// `power_cut` NULL, and the check that needs it is reported as not exercised.

#ifndef HAC_TESTS_CONTRACT_PORT_STORAGE_CONTRACT_H
#define HAC_TESTS_CONTRACT_PORT_STORAGE_CONTRACT_H

#include "contract_report.h"
#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // The device loses its power, and starts again: the same port, on what is left.
    void (*power_cut)(void *ctx);
    void *ctx;
} port_storage_contract_env_t;

// Exercises `s` and reports each check through `report`. Returns the number of
// checks that failed (0 means the implementation satisfies the contract).
unsigned port_storage_contract_run(port_storage_t *s, const port_storage_contract_env_t *env,
                                   contract_report_fn report, void *report_ctx);

#ifdef __cplusplus
}
#endif

#endif  // HAC_TESTS_CONTRACT_PORT_STORAGE_CONTRACT_H
