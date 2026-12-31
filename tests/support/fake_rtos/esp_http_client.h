// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's esp_http_client.h, as far as the firmware's fw_fetch.c uses it. The functions are the
// test's (tests/unit/test_fw_fetch.c), which is the server too.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HTTP_CLIENT_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HTTP_CLIENT_H

#include <stdint.h>

#include "esp_err.h"

#define ESP_ERR_HTTP_CONNECT 0x7002
#define ESP_ERR_HTTP_EAGAIN 0x7007

typedef struct esp_http_client *esp_http_client_handle_t;

typedef struct {
    const char *url;
    int timeout_ms;
    int buffer_size;
} esp_http_client_config_t;

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config);
esp_err_t esp_http_client_open(esp_http_client_handle_t client, int write_len);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client);
int esp_http_client_get_status_code(esp_http_client_handle_t client);
int esp_http_client_read(esp_http_client_handle_t client, char *buffer, int len);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HTTP_CLIENT_H
