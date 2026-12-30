// SPDX-License-Identifier: Apache-2.0
//
// port_flash on a PC, for the simulator and the tests: a piece of memory that behaves as the
// board's flash does. A write over bytes that were not erased leaves the bits that both have, as
// there, and is counted, for on the board nobody would say so. It outlives the simulated device's
// sleeps and restarts, not the process.

#ifndef HAC_PLATFORM_HOST_ADP_FLASH_HOST_H
#define HAC_PLATFORM_HOST_ADP_FLASH_HOST_H

#include <stddef.h>
#include <stdint.h>

#include "port_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADP_FLASH_HOST_SECTOR_BYTES 4096u  // as the board's

typedef struct {
    port_flash_t port;
    uint8_t *bytes;
    uint32_t erasures;
    uint32_t overwrites;  // writes that met a byte not erased: a fault of whoever writes
} adp_flash_host_t;

// Over `bytes`, sectors * ADP_FLASH_HOST_SECTOR_BYTES of them, as they are.
void adp_flash_host_init(adp_flash_host_t *f, uint8_t *bytes, uint32_t sectors);

// As a new chip is.
void adp_flash_host_erase_all(adp_flash_host_t *f);

port_flash_t *adp_flash_host_port(adp_flash_host_t *f);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ADP_FLASH_HOST_H
