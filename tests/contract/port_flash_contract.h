// SPDX-License-Identifier: Apache-2.0
//
// Contract that every port_flash_t implementation must satisfy (ports/port_flash.h,
// docs/adr/0062-the-history-of-the-readings.md): an erased byte is PORT_FLASH_ERASED, what was
// written is read back, across the end of a sector too, a byte at a time as well as a sector, one
// sector's erasure leaves the others alone, and what cannot be is refused.
//
// The shared body: cmake/sources_contract.cmake compiles this file, unmodified, into the host
// runner (tests/contract/test_port_flash_contract.c, against adp_flash_host) and into the ESP-IDF
// hac_contract component, whose on-target runner (tests/contract/esp32/test_port_flash_contract.c)
// holds adp_flash to it. No stdio, no malloc, no harness.
//
// It erases the area's first two sectors and its last one: run it on nothing that anybody needs.

#ifndef HAC_TESTS_CONTRACT_PORT_FLASH_CONTRACT_H
#define HAC_TESTS_CONTRACT_PORT_FLASH_CONTRACT_H

#include "contract_report.h"
#include "port_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

// Exercises `f`, an area of three sectors or more, and reports each check through `report`.
// Returns the number of checks that failed (0 means the implementation satisfies the contract).
unsigned port_flash_contract_run(port_flash_t *f, contract_report_fn report, void *report_ctx);

#ifdef __cplusplus
}
#endif

#endif  // HAC_TESTS_CONTRACT_PORT_FLASH_CONTRACT_H
