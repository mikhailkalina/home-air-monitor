// SPDX-License-Identifier: Apache-2.0

#include "setup_server.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "net_settings_writer.h"
#include "text/text_append.h"
#include "ui/setup_form.h"

#define TAG "setup_server"

// CHOICE: connections at once, a phone opening two or three; the oldest makes room for a new one.
#define SOCKETS 3

// CHOICE: twice ESP-IDF's, for a browser that says much of itself; taken only if it does.
#define HEADERS_MAX_BYTES 2048

// Off the event loop's core, and below it, as the station's task (main.c).
#define TASK_PRIORITY 4
#define TASK_CORE 0

// CHOICE: in PSRAM, where there is room. MEASURED, 2026-12-31: 3,176 bytes are left once the page
// has been sent; what the form leaves is not known yet, and the log's lines say it.
#define TASK_STACK_BYTES 6144u

// "http://255.255.255.255/"
#define HOME_MAX 24u

typedef struct {
    setup_server_config_t cfg;
    httpd_handle_t httpd;
    setup_settings_t kept;
    bool given;  // what came is kept: there is nothing more to ask
    setup_typed_t typed;
    setup_settings_t settled;
    char home[HOME_MAX + 1u];
    char body[SETUP_REQUEST_BODY_MAX];
    char page[SETUP_FORM_PAGE_MAX];
} server_t;

static server_t *s_server;

// `value` under `name`, and the least that the server's task has had left of its stack.
static void say(const server_t *s, log_level_t level, const char *what, const char *name,
                int64_t value)
{
    const log_field_t fields[] = {
        log_i64(name, value),
        log_u64("stack_free_min_bytes", uxTaskGetStackHighWaterMark(NULL)),
    };
    port_log_write(s->cfg.log, level, TAG, what, fields, sizeof(fields) / sizeof(fields[0]));
}

static esp_err_t send_page(server_t *s, httpd_req_t *req, size_t len)
{
    (void)httpd_resp_set_type(req, "text/html; charset=utf-8");
    (void)httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, s->page, (ssize_t)len);
}

static esp_err_t send_form(server_t *s, httpd_req_t *req, setup_fault_t fault)
{
    const setup_form_t form = setup_request_form(s->cfg.device, &s->typed, &s->kept, fault);
    return send_page(s, req, setup_form_render(s->page, sizeof(s->page), &form, s->cfg.language));
}

static esp_err_t send_kept(server_t *s, httpd_req_t *req)
{
    return send_page(
        s, req, setup_form_render_kept(s->page, sizeof(s->page), s->cfg.device, s->cfg.language));
}

// A phone that asks its maker's server whether there is an internet gets this, which says that
// somebody wants something of its owner; iOS looks for a body in it.
static esp_err_t lead_home(server_t *s, httpd_req_t *req)
{
    (void)httpd_resp_set_status(req, "302 Found");
    (void)httpd_resp_set_hdr(req, "Location", s->home);
    return httpd_resp_send(req, s->home, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t on_get(httpd_req_t *req)
{
    server_t *s = req->user_ctx;
    if (strcmp(req->uri, "/") != 0) {
        return lead_home(s, req);
    }
    setup_request_show(&s->typed, &s->kept);
    const esp_err_t sent = s->given ? send_kept(s, req) : send_form(s, req, SETUP_FAULT_NONE);
    say(s, (sent == ESP_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, "a phone asked for the page",
        "esp_err", (int64_t)sent);
    return sent;
}

// All of the body, or an answer that says why not; the connection is closed after that one.
static esp_err_t receive(server_t *s, httpd_req_t *req)
{
    if (req->content_len > sizeof(s->body)) {
        (void)httpd_resp_send_err(req, HTTPD_413_CONTENT_TOO_LARGE, NULL);
        return ESP_FAIL;
    }
    size_t have = 0u;
    while (have < req->content_len) {
        const int got = httpd_req_recv(req, s->body + have, req->content_len - have);
        if (got <= 0) {
            if (got == HTTPD_SOCK_ERR_TIMEOUT) {
                (void)httpd_resp_send_err(req, HTTPD_408_REQ_TIMEOUT, NULL);
            }
            return ESP_FAIL;
        }
        have += (size_t)got;
    }
    return ESP_OK;
}

static hal_status_t keep(const setup_settings_t *settings)
{
    const hal_status_t status =
        net_settings_writer_wifi(&settings->wifi, NET_SETTINGS_WRITER_PATIENCE_MS);
    return (status != HAL_OK)
               ? status
               : net_settings_writer_mqtt(&settings->mqtt, NET_SETTINGS_WRITER_PATIENCE_MS);
}

static setup_fault_t take(server_t *s, size_t len)
{
    setup_request_read(&s->typed, s->body, len);
    const setup_fault_t fault = setup_request_settle(&s->settled, &s->typed, &s->kept);
    if (fault != SETUP_FAULT_NONE) {
        return fault;
    }
    return (keep(&s->settled) == HAL_OK) ? SETUP_FAULT_NONE : SETUP_FAULT_NOT_KEPT;
}

static esp_err_t on_post(httpd_req_t *req)
{
    server_t *s = req->user_ctx;
    if (s->given) {
        return send_kept(s, req);  // sent twice
    }
    const esp_err_t err = receive(s, req);
    if (err != ESP_OK) {
        return err;
    }
    const setup_fault_t fault = take(s, req->content_len);
    say(s, LOG_LEVEL_INFO, "a phone sent the form", "fault", (int64_t)fault);
    if (fault != SETUP_FAULT_NONE) {
        return send_form(s, req, fault);
    }
    s->given = true;
    const esp_err_t sent = send_kept(s, req);
    s->cfg.on_kept(s->cfg.ctx);
    return sent;
}

static esp_err_t start_httpd(server_t *s)
{
    // Every page that a phone looks for in vain is a warning of these.
    esp_log_level_set("httpd_uri", ESP_LOG_ERROR);
    esp_log_level_set("httpd_txrx", ESP_LOG_ERROR);
    esp_log_level_set("httpd_parse", ESP_LOG_ERROR);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_open_sockets = SOCKETS;
    cfg.lru_purge_enable = true;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.max_req_hdr_len = HEADERS_MAX_BYTES;
    cfg.stack_size = TASK_STACK_BYTES;
    cfg.task_priority = TASK_PRIORITY;
    cfg.core_id = TASK_CORE;
    cfg.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    esp_err_t err = httpd_start(&s->httpd, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t get = {.uri = "/*", .method = HTTP_GET, .handler = on_get, .user_ctx = s};
    const httpd_uri_t post = {.uri = "/", .method = HTTP_POST, .handler = on_post, .user_ctx = s};
    err = httpd_register_uri_handler(s->httpd, &get);
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(s->httpd, &post);
    }
    if (err != ESP_OK) {
        (void)httpd_stop(s->httpd);
    }
    return err;
}

static void forget(server_t *s)
{
    memset(s, 0, sizeof(*s));
    heap_caps_free(s);
}

hal_status_t setup_server_start(const setup_server_config_t *cfg)
{
    if (s_server != NULL) {
        return HAL_ERR_BUSY;
    }
    server_t *s = heap_caps_malloc(sizeof(*s), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s == NULL) {
        return HAL_ERR_NO_MEM;
    }
    memset(s, 0, sizeof(*s));
    s->cfg = *cfg;
    s->kept = *cfg->kept;
    size_t len = text_append_str(s->home, sizeof(s->home), 0u, "http://");
    len = text_append_ipv4(s->home, sizeof(s->home), len, cfg->address);
    (void)text_append_char(s->home, sizeof(s->home), len, '/');
    if (start_httpd(s) != ESP_OK) {
        forget(s);
        return HAL_ERR_IO;
    }
    s_server = s;
    return HAL_OK;
}

void setup_server_stop(void)
{
    server_t *s = s_server;
    if (s != NULL) {
        s_server = NULL;
        (void)httpd_stop(s->httpd);
        forget(s);
    }
}
