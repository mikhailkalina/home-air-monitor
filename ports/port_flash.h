// SPDX-License-Identifier: Apache-2.0
//
// An area of flash memory of its own, raw: for what is written little by little and for ever,
// and read back in bulk -- the history of the readings (core/history/history_log.h,
// docs/adr/0062-the-history-of-the-readings.md). Small values that are replaced whole are
// port_storage's, files that a person takes away port_files'.
//
// It is what a NOR flash is: an erased byte is 0xFF, a write only clears bits, and only a whole
// sector is erased. So a byte is written once between two erasures, and whoever keeps anything
// here says himself what is whole: a loss of power leaves the write or the erasure that it cut
// short half done, and everything else as it was.
//
// A call takes as long as the medium: some tens of milliseconds for an erasure, and on the board
// everything that runs from the flash stands still meanwhile, a panel being driven too. Whoever
// draws the screen calls it, never a task beside it.

#ifndef HAC_PORTS_PORT_FLASH_H
#define HAC_PORTS_PORT_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_FLASH_ERASED 0xFFu

typedef struct port_flash_s port_flash_t;

struct port_flash_s {
    uint32_t sector_bytes;  // what one erase() clears
    uint32_t sector_count;  // 0: there is no such area, and every call says HAL_ERR_NOT_FOUND

    // `size` bytes from `offset` on, across sectors too. HAL_ERR_INVALID_ARG for no bytes, or for
    // some past the end; HAL_ERR_IO if the medium fails, and `data` then holds nothing of use.
    hal_status_t (*read)(port_flash_t *self, uint32_t offset, void *data, size_t size);

    // The same bytes written, which must have been erased since they were last written: over
    // others the result is neither. On HAL_OK a read() gives them, a loss of power later too.
    hal_status_t (*write)(port_flash_t *self, uint32_t offset, const void *data, size_t size);

    // Every byte of the sector number `sector` is PORT_FLASH_ERASED again.
    hal_status_t (*erase)(port_flash_t *self, uint32_t sector);

    void *impl;
};

// What every implementation answers before it looks at its medium: HAL_OK, or why `size` bytes
// from `offset` on cannot be.
static inline hal_status_t port_flash_check(const port_flash_t *self, uint32_t offset,
                                            const void *data, size_t size)
{
    if (self->sector_count == 0u) {
        return HAL_ERR_NOT_FOUND;
    }
    const uint32_t end = self->sector_bytes * self->sector_count;
    const bool inside = offset < end && size <= end - offset;
    return (data != NULL && size > 0u && inside) ? HAL_OK : HAL_ERR_INVALID_ARG;
}

#ifdef __cplusplus
}
#endif

#endif  // HAC_PORTS_PORT_FLASH_H
