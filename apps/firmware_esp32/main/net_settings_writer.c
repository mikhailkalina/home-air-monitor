// SPDX-License-Identifier: Apache-2.0

#include "net_settings_writer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define TAG "net_settings"

typedef enum {
    REQUEST_WIFI = 0,
    REQUEST_MQTT,
} request_kind_t;

typedef struct {
    request_kind_t kind;
    uint32_t ticket;
    union {
        net_settings_wifi_t wifi;
        net_settings_mqtt_t mqtt;
    };
} request_t;

typedef struct {
    uint32_t ticket;
    hal_status_t status;
} answer_t;

static struct {
    net_settings_writer_deps_t deps;
    SemaphoreHandle_t turn;  // to ask: one task at a time
    QueueHandle_t requests;  // one: a newer takes the place of one that was given up on
    QueueHandle_t answers;
    // Whose turn it is, and the event loop's own. Not on their stacks, which a crash's dump
    // would hold.
    uint32_t last_ticket;
    request_t asked;
    request_t taken;
} s_w;

hal_status_t net_settings_writer_init(const net_settings_writer_deps_t *deps)
{
    memset(&s_w, 0, sizeof(s_w));
    s_w.deps = *deps;
    s_w.turn = xSemaphoreCreateMutex();
    s_w.answers = xQueueCreate(1u, sizeof(answer_t));
    s_w.requests =
        (s_w.turn != NULL && s_w.answers != NULL) ? xQueueCreate(1u, sizeof(request_t)) : NULL;
    if (s_w.requests == NULL) {
        port_log_write(deps->log, LOG_LEVEL_ERROR, TAG, "no memory: no settings can be kept", NULL,
                       0u);
        return HAL_ERR_NO_MEM;
    }
    return HAL_OK;
}

static uint64_t now_ms(void)
{
    return s_w.deps.clock->now_ms(s_w.deps.clock);
}

// `s_w.asked` to the event loop, and its answer.
static hal_status_t hand_over(uint64_t deadline)
{
    const uint32_t ticket = ++s_w.last_ticket;
    s_w.asked.ticket = ticket;
    (void)xQueueOverwrite(s_w.requests, &s_w.asked);
    s_w.deps.due();

    answer_t answer;
    // The first may be to an earlier request, one that had timed out.
    do {
        const uint64_t now = now_ms();
        const uint32_t left = (deadline > now) ? (uint32_t)(deadline - now) : 0u;
        if (xQueueReceive(s_w.answers, &answer, pdMS_TO_TICKS(left)) != pdTRUE) {
            return HAL_ERR_TIMEOUT;
        }
    } while (answer.ticket != ticket);
    return answer.status;
}

// One of the two is NULL.
static hal_status_t ask(const net_settings_wifi_t *wifi, const net_settings_mqtt_t *mqtt,
                        uint32_t timeout_ms)
{
    if (s_w.requests == NULL) {
        return HAL_ERR_NOT_READY;
    }
    const uint64_t deadline = now_ms() + timeout_ms;
    if (xSemaphoreTake(s_w.turn, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return HAL_ERR_BUSY;
    }
    if (wifi != NULL) {
        s_w.asked.kind = REQUEST_WIFI;
        s_w.asked.wifi = *wifi;
    } else {
        s_w.asked.kind = REQUEST_MQTT;
        s_w.asked.mqtt = *mqtt;
    }
    const hal_status_t status = hand_over(deadline);
    (void)xSemaphoreGive(s_w.turn);
    return status;
}

hal_status_t net_settings_writer_wifi(const net_settings_wifi_t *wifi, uint32_t timeout_ms)
{
    return ask(wifi, NULL, timeout_ms);
}

hal_status_t net_settings_writer_mqtt(const net_settings_mqtt_t *mqtt, uint32_t timeout_ms)
{
    return ask(NULL, mqtt, timeout_ms);
}

// Whose, never the password: its length says whether there is one.
static void log_kept(const request_t *r, hal_status_t status)
{
    const bool wifi = r->kind == REQUEST_WIFI;
    const char *name = wifi ? r->wifi.ssid : r->mqtt.uri;
    const log_field_t fields[] = {
        log_str("what", wifi ? "wifi" : "mqtt"),
        log_str("name", (name[0] != '\0') ? name : "-"),
        log_u64("password_len", strlen(wifi ? r->wifi.password : r->mqtt.password)),
        log_str("status", hal_status_name(status)),
    };
    port_log_write(s_w.deps.log, (status == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, TAG,
                   (status == HAL_OK) ? "kept, for the next start" : "not kept", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

void net_settings_writer_step(void)
{
    request_t *r = &s_w.taken;
    if (s_w.requests == NULL || xQueueReceive(s_w.requests, r, 0) != pdTRUE) {
        return;
    }
    const answer_t answer = {
        .ticket = r->ticket,
        .status = (r->kind == REQUEST_WIFI) ? net_settings_keep_wifi(s_w.deps.storage, &r->wifi)
                                            : net_settings_keep_mqtt(s_w.deps.storage, &r->mqtt),
    };
    log_kept(r, answer.status);
    (void)xQueueOverwrite(s_w.answers, &answer);
}
