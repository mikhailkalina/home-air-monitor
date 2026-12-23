// SPDX-License-Identifier: Apache-2.0
//
// Small blobs in the flash's NVS partition, kept through every restart, a loss
// of power and an update of the firmware.
//
// The functions have the shape of bme68x_bsec_store_t's (bme68x_bsec_source.h),
// their one user's; `ctx` is the blob's name. Both take the flash away from
// everything that runs from it for as long as they write, some tens of
// milliseconds when NVS has a sector to erase, and so are called from the task
// that also drives the panel, never beside it.

#ifndef HAC_PLATFORM_ESP32_T5S3_BOARD_NVS_H
#define HAC_PLATFORM_ESP32_T5S3_BOARD_NVS_H

#include <stddef.h>

#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *key;  // at most 15 characters, NVS's limit
} board_nvs_blob_t;

// The blob last saved. HAL_ERR_NOT_FOUND if there is none of exactly `size`
// bytes; HAL_ERR_IO, and `data` of no use, if NVS cannot be read.
hal_status_t board_nvs_load(void *ctx, void *data, size_t size);

// Once this returns HAL_OK the blob is in flash; a power cut before that leaves
// the one saved before. HAL_ERR_NO_MEM if the partition is full.
hal_status_t board_nvs_save(void *ctx, const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_BOARD_NVS_H
