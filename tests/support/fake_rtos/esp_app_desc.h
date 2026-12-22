// SPDX-License-Identifier: Apache-2.0
//
// The running image's description, laid out as ESP-IDF 5.5's. The function is
// the test's (tests/unit/test_fw_update.c).

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_APP_DESC_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_APP_DESC_H

#include <stdint.h>

#define ESP_APP_DESC_MAGIC_WORD 0xABCD5432

typedef struct {
    uint32_t magic_word;
    uint32_t secure_version;
    uint32_t reserv1[2];
    char version[32];
    char project_name[32];
    char time[16];
    char date[16];
    char idf_ver[32];
    uint8_t rest[112];
} esp_app_desc_t;

const esp_app_desc_t *esp_app_get_description(void);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_APP_DESC_H
