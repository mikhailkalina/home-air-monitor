// SPDX-License-Identifier: Apache-2.0

#include "fw_fetch.h"

#include <stddef.h>
#include <string.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "image_signature.h"
#include "reporting/firmware_offers.h"

#define TAG "fw_fetch"

// CHOICE: what is taken off the link at a time: a packet of an Ethernet's length.
#define HTTP_BUFFER_BYTES 1460

#define HTTP_OK 200

// CHOICE: how much is asked of the client at a time. It comes back only with all of that, so this
// is how often the time is looked at, and how far the image is.
#define READ_BYTES 4096u

// CHOICE: how long the screen is left as it is at the least, for the image waits while it is drawn,
// 0.5 s (MEASURED, 2026-12-31). One of six seconds shows five steps, a slow one all of them.
#define SHOWN_FOR_MS 1000u

// CHOICE: how often the network is looked at that is not there yet.
#define NETWORK_LOOK_MS 100u

static struct {
    fw_fetch_config_t cfg;
    firmware_offer_t offer;
    esp_http_client_handle_t client;
    uint8_t *image;     // all of it, in PSRAM
    uint32_t fetched;   // of it, from the server
    uint32_t given;     // and to the installer
    uint64_t until_ms;  // the image is given up on
    uint32_t shown;     // the steps of it that the screen has said
    uint64_t shown_ms;  // and since when
} s_f;

static uint64_t now_ms(void)
{
    return s_f.cfg.clock->now_ms(s_f.cfg.clock);
}

// --- the offer as fw_update.h's source -------------------------------------------------------

static fw_update_verdict_t signed_by_the_owner(void *ctx)
{
    (void)ctx;
    char text[FIRMWARE_SIGNED_TEXT_MAX];
    const size_t len = firmware_offer_signed_text(text, sizeof(text), &s_f.offer);
    return image_signature_ok(s_f.cfg.owner_key, text, len, s_f.offer.signature)
               ? FW_UPDATE_INSTALL
               : FW_UPDATE_REFUSE_SIGNATURE;
}

static bool wait_for_the_network(void)
{
    const port_net_t *net = s_f.cfg.net;
    const uint64_t until_ms = now_ms() + FW_FETCH_NETWORK_WAIT_MS;
    while (net->state(net) != NET_UP && now_ms() < until_ms) {
        vTaskDelay(pdMS_TO_TICKS(NETWORK_LOOK_MS));
    }
    return net->state(net) == NET_UP;
}

static void log_answer(log_level_t level, const char *what, int status, int64_t length)
{
    const log_field_t fields[] = {
        log_str("url", s_f.offer.url),
        log_i64("status", status),
        log_i64("length", length),
        log_u64("offered", s_f.offer.bytes),
    };
    port_log_write(s_f.cfg.log, level, TAG, what, fields, sizeof(fields) / sizeof(fields[0]));
}

// The request, and an answer that is the image by its length.
static esp_err_t ask(void)
{
    const esp_err_t err = esp_http_client_open(s_f.client, 0);
    if (err != ESP_OK) {
        return err;
    }
    const int64_t length = esp_http_client_fetch_headers(s_f.client);
    if (length < 0) {
        return ESP_ERR_TIMEOUT;
    }
    const int status = esp_http_client_get_status_code(s_f.client);
    const bool found = status == HTTP_OK;
    if (!found || length != (int64_t)s_f.offer.bytes) {
        log_answer(LOG_LEVEL_ERROR, "the server does not have what was offered", status, length);
        return found ? ESP_ERR_INVALID_SIZE : ESP_ERR_NOT_FOUND;
    }
    log_answer(LOG_LEVEL_INFO, "fetching a firmware", status, length);
    return ESP_OK;
}

// How far the image is, if that is news and the screen has had its time. Nothing is fetched until
// it is drawn: the PSRAM that the image goes to is left alone while the panel's supply rises
// (board_config.h, BOARD_SWITCHED_3V3_INRUSH_MS).
static void show_how_far(void)
{
    const firmware_update_progress_t progress = {.stage = FIRMWARE_UPDATE_FETCHING,
                                                 .done_bytes = s_f.fetched,
                                                 .total_bytes = s_f.offer.bytes};
    const uint32_t steps = firmware_update_percent(&progress) / FW_UPDATE_PROGRESS_STEP_PERCENT;
    if (steps > s_f.shown && now_ms() - s_f.shown_ms >= SHOWN_FOR_MS) {
        s_f.cfg.progress(s_f.cfg.ctx, &progress);
        s_f.shown = steps;
        s_f.shown_ms = now_ms();
    }
}

static esp_err_t take_the_answer(void)
{
    while (s_f.fetched < s_f.offer.bytes) {
        if (now_ms() >= s_f.until_ms) {
            return ESP_ERR_TIMEOUT;
        }
        show_how_far();
        const uint32_t left = s_f.offer.bytes - s_f.fetched;
        const int wanted = (int)((left < READ_BYTES) ? left : READ_BYTES);
        const int n = esp_http_client_read(s_f.client, (char *)s_f.image + s_f.fetched, wanted);
        s_f.fetched += (n > 0) ? (uint32_t)n : 0u;
        if (n != wanted) {  // it broke off, or fell silent
            return (n == -ESP_ERR_HTTP_EAGAIN) ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_SIZE;
        }
    }
    return ESP_OK;
}

static void log_fetched(uint64_t began_ms, esp_err_t err)
{
    const log_field_t fields[] = {
        log_u64("bytes", s_f.fetched),
        log_u64("took_ms", now_ms() - began_ms),
        log_i64("err", err),
    };
    port_log_write(s_f.cfg.log, (err == ESP_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, TAG,
                   (err == ESP_OK) ? "fetched" : "not fetched", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

// The connection and its memory last as long as this.
static esp_err_t fetch_image(void)
{
    const uint64_t began_ms = now_ms();
    s_f.until_ms = began_ms + FW_FETCH_LONGEST_MS;
    s_f.shown = 0u;
    s_f.shown_ms = began_ms;
    const esp_http_client_config_t http = {
        .url = s_f.offer.url,
        .timeout_ms = (int)FW_FETCH_SILENCE_MS,
        .buffer_size = HTTP_BUFFER_BYTES,
    };
    s_f.client = esp_http_client_init(&http);
    if (s_f.client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = ask();
    if (err == ESP_OK) {
        err = take_the_answer();
    }
    (void)esp_http_client_cleanup(s_f.client);
    s_f.client = NULL;
    log_fetched(began_ms, err);
    return err;
}

// All of the image, into PSRAM, before the installer writes the first of it: while a sector of the
// flash is erased no packet is taken off the radio, and an image written as it came took minutes
// or never came to its end, where alone it takes five seconds.
static esp_err_t open_image(void *ctx)
{
    (void)ctx;
    s_f.fetched = 0u;
    s_f.given = 0u;
    s_f.image = heap_caps_malloc(s_f.offer.bytes, MALLOC_CAP_SPIRAM);
    if (s_f.image == NULL) {
        return ESP_ERR_NO_MEM;
    }
    return wait_for_the_network() ? fetch_image() : ESP_ERR_TIMEOUT;
}

static int read_image(void *ctx, uint8_t *dst, size_t cap, esp_err_t *err)
{
    (void)ctx;
    (void)err;  // memory does not fail
    const size_t left = s_f.offer.bytes - s_f.given;
    const size_t n = (left < cap) ? left : cap;
    memcpy(dst, s_f.image + s_f.given, n);
    s_f.given += (uint32_t)n;
    return (int)n;
}

static void close_image(void *ctx)
{
    (void)ctx;
    heap_caps_free(s_f.image);
    s_f.image = NULL;
}

// --- the task --------------------------------------------------------------------------------

static void log_what_is_left(void)
{
    const log_field_t fields[] = {
        log_u64("stack_free_min_bytes", uxTaskGetStackHighWaterMark(NULL)),
        log_u64("min_free_internal", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
    };
    port_log_write(s_f.cfg.log, LOG_LEVEL_INFO, TAG, "memory after a fetch", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

static void fetch_task(void *arg)
{
    (void)arg;
    const fw_source_t source = {
        .name = "network",
        .first_stage = FIRMWARE_UPDATE_FETCHING,
        .bytes = s_f.offer.bytes,
        .sha256 = s_f.offer.sha256,
        .allowed = signed_by_the_owner,
        .open = open_image,
        .read = read_image,
        .close = close_image,
    };
    const fw_update_result_t result = fw_update_install(&source, s_f.cfg.progress, s_f.cfg.ctx);
    log_what_is_left();
    if (result == FW_UPDATE_RESULT_INSTALLED) {
        s_f.cfg.restart(s_f.cfg.ctx);
    }
    fw_update_release();
    vTaskDelete(NULL);
}

void fw_fetch_init(const fw_fetch_config_t *cfg)
{
    s_f.cfg = *cfg;
}

bool fw_fetch_begin(const firmware_offer_t *offer)
{
    if (!fw_update_claim()) {
        return false;
    }
    s_f.offer = *offer;
    if (xTaskCreatePinnedToCore(fetch_task, "hac_fetch", s_f.cfg.task_stack_bytes, NULL,
                                (UBaseType_t)s_f.cfg.task_priority, NULL,
                                (BaseType_t)s_f.cfg.task_core) != pdPASS) {
        port_log_write(s_f.cfg.log, LOG_LEVEL_ERROR, TAG, "no memory for the task that fetches",
                       NULL, 0u);
        fw_update_release();
        return false;
    }
    return true;
}
