// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's esp_http_server.h, as far as the firmware's setup_server.c uses it. The functions are
// the test's (tests/unit/test_setup_server.c), which is the phone too.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HTTP_SERVER_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HTTP_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "esp_err.h"

typedef void *httpd_handle_t;

typedef enum { HTTP_GET = 1, HTTP_POST = 3 } httpd_method_t;

typedef enum { HTTPD_408_REQ_TIMEOUT = 408, HTTPD_413_CONTENT_TOO_LARGE = 413 } httpd_err_code_t;

#define HTTPD_RESP_USE_STRLEN (-1)
#define HTTPD_SOCK_ERR_TIMEOUT (-3)

typedef struct httpd_req {
    int method;
    const char *uri;
    size_t content_len;
    void *user_ctx;
} httpd_req_t;

typedef struct {
    const char *uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t *req);
    void *user_ctx;
} httpd_uri_t;

typedef bool (*httpd_uri_match_func_t)(const char *uri_template, const char *uri, size_t len);

typedef struct {
    unsigned task_priority;
    size_t stack_size;
    int core_id;
    uint32_t task_caps;
    size_t max_req_hdr_len;
    uint16_t max_open_sockets;
    bool lru_purge_enable;
    httpd_uri_match_func_t uri_match_fn;
} httpd_config_t;

#define HTTPD_DEFAULT_CONFIG() {.max_open_sockets = 7}

esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config);
esp_err_t httpd_stop(httpd_handle_t handle);
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri_handler);
bool httpd_uri_match_wildcard(const char *uri_template, const char *uri, size_t len);

int httpd_req_recv(httpd_req_t *req, char *buf, size_t buf_len);
esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type);
esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *field, const char *value);
esp_err_t httpd_resp_set_status(httpd_req_t *req, const char *status);
esp_err_t httpd_resp_send(httpd_req_t *req, const char *buf, ssize_t buf_len);
esp_err_t httpd_resp_send_err(httpd_req_t *req, httpd_err_code_t error, const char *msg);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HTTP_SERVER_H
