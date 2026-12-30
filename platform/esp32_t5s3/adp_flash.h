// SPDX-License-Identifier: Apache-2.0
//
// port_flash on the board: a data partition of apps/firmware_esp32/partitions.csv, by its label.
// A board whose partition table is older than the label has no such area, which is a normal state:
// an update from the card brings an app and no table (docs/adr/0062).

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_FLASH_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_FLASH_H

#include "hal_status.h"
#include "port_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    port_flash_t port;
    const void *partition;  // an esp_partition_t
} adp_flash_t;

// HAL_ERR_NOT_FOUND without such a partition: the port then has no sectors.
hal_status_t adp_flash_init(adp_flash_t *f, const char *label);

port_flash_t *adp_flash_port(adp_flash_t *f);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_FLASH_H
