// SPDX-License-Identifier: Apache-2.0
//
// port_storage on the board: the values by key in the flash's NVS partition, the
// retained block in RTC slow memory, which deep sleep leaves powered. ESP-IDF
// loads that memory from the image at every start but a wake from deep sleep, so
// a crash, the RST button and an update leave no block, as a power-on does.
//
// One per image: there is one block.

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_STORAGE_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_STORAGE_H

#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    port_storage_t port;
} adp_storage_t;

// Opens nothing: NVS is opened by the first call that needs it, and never erased.
void adp_storage_init(adp_storage_t *s);

port_storage_t *adp_storage_port(adp_storage_t *s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_STORAGE_H
