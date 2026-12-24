// SPDX-License-Identifier: Apache-2.0
//
// See fake_rtos.h. The part of ESP-IDF 5.5's nvs.h that adp_storage.c uses, its
// errors with ESP-IDF's numbers; test_adp_storage.c has the functions.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_NVS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_NVS_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define ESP_ERR_NVS_NOT_FOUND 0x1102
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE 0x1105
#define ESP_ERR_NVS_INVALID_LENGTH 0x110c

typedef uint32_t nvs_handle_t;

typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t;

esp_err_t nvs_open(const char *namespace_name, nvs_open_mode_t open_mode, nvs_handle_t *out_handle);
esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out_value, size_t *length);
esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length);
esp_err_t nvs_commit(nvs_handle_t handle);
void nvs_close(nvs_handle_t handle);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_NVS_H
