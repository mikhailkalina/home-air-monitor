// SPDX-License-Identifier: Apache-2.0
//
// An app image's headers, laid out as ESP-IDF 5.5's: fw_update.c holds
// fw_image.h's offsets to these at compile time, here as in the firmware.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_APP_FORMAT_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_APP_FORMAT_H

#include <stdint.h>

#define ESP_IMAGE_HEADER_MAGIC 0xE9

typedef struct {
    uint8_t magic;
    uint8_t segment_count;
    uint8_t spi_mode;
    uint8_t spi_speed_and_size;
    uint32_t entry_addr;
    uint8_t pins[4];
    uint16_t chip_id;
    uint8_t rest[10];
} esp_image_header_t;

typedef struct {
    uint32_t load_addr;
    uint32_t data_len;
} esp_image_segment_header_t;

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_APP_FORMAT_H
