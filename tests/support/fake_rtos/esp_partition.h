// SPDX-License-Identifier: Apache-2.0
//
// See fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_PARTITION_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_PARTITION_H

#include <stdint.h>

typedef struct {
    uint32_t size;
    char label[17];
} esp_partition_t;

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_PARTITION_H
