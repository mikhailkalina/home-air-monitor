// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/net_settings_writer.c on a fake FreeRTOS in virtual time: the test
// is the console's task, and the task under it stands for the event loop's, which writes when
// it gets round to it.

#include "net_settings_writer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "adp_storage_host.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hac_test.h"
#include "port_log.h"

#define PATIENCE_MS 1000u

static fake_clock_t g_clock;
static adp_storage_host_t g_storage;
static QueueHandle_t g_wake;

// What the event loop does before it looks.
static uint32_t g_busy_ms;

// The storage's answer instead of a write, unless HAL_OK; and who wrote.
static hal_status_t g_refusal;
static uint32_t g_writes;
static bool g_on_loop;
static bool g_written_on_loop;

// Every text that was logged, one after another.
static char g_said[512];

static void log_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                      const log_field_t *fields, size_t field_count)
{
    (void)self;
    (void)level;
    (void)tag;
    strcat(g_said, msg);
    for (size_t i = 0u; i < field_count; ++i) {
        if (fields[i].kind == LOG_FIELD_STR) {
            strcat(strcat(g_said, " "), fields[i].v.str);
        }
    }
    strcat(g_said, "\n");
}

static const port_log_t LOG = {.write = log_write};

static hal_status_t (*g_kv_set)(port_storage_t *self, const char *key, const void *data,
                                size_t size);

static hal_status_t kv_set(port_storage_t *self, const char *key, const void *data, size_t size)
{
    g_writes++;
    g_written_on_loop = g_on_loop;
    return (g_refusal != HAL_OK) ? g_refusal : g_kv_set(self, key, data, size);
}

static void loop_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint8_t woken;
        (void)xQueueReceive(g_wake, &woken, portMAX_DELAY);
        if (g_busy_ms > 0u) {
            const uint32_t ms = g_busy_ms;
            g_busy_ms = 0u;
            vTaskDelay(pdMS_TO_TICKS(ms));
        }
        g_on_loop = true;
        net_settings_writer_step();
        g_on_loop = false;
    }
}

// Another task that wants something kept while the first one waits; none, unless a test says so.
static bool g_another_asks;
static hal_status_t g_told_the_other;

static void wake_loop(void)
{
    if (g_another_asks) {
        g_another_asks = false;
        const net_settings_wifi_t other = {.ssid = "other", .password = "87654321"};
        g_told_the_other = net_settings_writer_wifi(&other, PATIENCE_MS / 4u);
    }
    const uint8_t woken = 1u;
    (void)xQueueSend(g_wake, &woken, 0);
}

static port_storage_t *storage(void)
{
    return adp_storage_host_port(&g_storage);
}

static hal_status_t start(void)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    g_kv_set = storage()->kv_set;
    storage()->kv_set = kv_set;
    g_busy_ms = 0u;
    g_refusal = HAL_OK;
    g_writes = 0u;
    g_written_on_loop = false;
    g_said[0] = '\0';
    g_wake = xQueueCreate(8u, sizeof(uint8_t));
    HAC_CHECK_EQ_INT(xTaskCreatePinnedToCore(loop_task, "loop", 4096u, NULL, 5, NULL, 1), pdPASS);
    const net_settings_writer_deps_t deps = {
        .storage = storage(),
        .clock = fake_clock_port(&g_clock),
        .log = &LOG,
        .due = wake_loop,
    };
    return net_settings_writer_init(&deps);
}

static hal_status_t ask_for_network(const char *ssid)
{
    net_settings_wifi_t wifi;
    HAC_CHECK(net_settings_make_wifi(&wifi, ssid, "12345678") == NULL);
    return net_settings_writer_wifi(&wifi, PATIENCE_MS);
}

static bool network_is(const char *ssid)
{
    net_settings_wifi_t kept;
    return net_settings_load_wifi(storage(), &kept) == HAL_OK && strcmp(kept.ssid, ssid) == 0 &&
           strcmp(kept.password, "12345678") == 0;
}

static void before_there_is_one_nothing_is_kept(void)
{
    const net_settings_wifi_t wifi = {.ssid = "net"};
    const net_settings_mqtt_t mqtt = {.uri = "mqtt://h"};
    HAC_CHECK_EQ_INT(net_settings_writer_wifi(&wifi, PATIENCE_MS), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(net_settings_writer_mqtt(&mqtt, PATIENCE_MS), HAL_ERR_NOT_READY);
    net_settings_writer_step();  // as in a battery's wake, which has no console
}

static void the_event_loop_writes_what_the_console_asks(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    HAC_CHECK_EQ_INT(ask_for_network("net"), HAL_OK);
    HAC_CHECK(g_written_on_loop);
    HAC_CHECK(network_is("net"));

    net_settings_mqtt_t mqtt;
    HAC_CHECK(net_settings_make_mqtt(&mqtt, "mqtt://h", "u", "p") == NULL);
    HAC_CHECK_EQ_INT(net_settings_writer_mqtt(&mqtt, PATIENCE_MS), HAL_OK);
    HAC_CHECK(g_written_on_loop);
    net_settings_mqtt_t kept;
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage(), &kept), HAL_OK);
    HAC_CHECK(memcmp(&kept, &mqtt, sizeof(kept)) == 0);
    HAC_CHECK(network_is("net"));
    HAC_CHECK_EQ_U64(g_writes, 2u);
    fake_rtos_stop();
}

static void none_is_kept_like_any_other(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    HAC_CHECK_EQ_INT(ask_for_network("net"), HAL_OK);
    const net_settings_wifi_t no_network = {.ssid = ""};
    HAC_CHECK_EQ_INT(net_settings_writer_wifi(&no_network, PATIENCE_MS), HAL_OK);
    net_settings_wifi_t kept;
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage(), &kept), HAL_ERR_NOT_FOUND);
    fake_rtos_stop();
}

static void a_storage_that_refuses_is_said(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    HAC_CHECK_EQ_INT(ask_for_network("net"), HAL_OK);
    g_refusal = HAL_ERR_NO_MEM;
    HAC_CHECK_EQ_INT(ask_for_network("other"), HAL_ERR_NO_MEM);
    HAC_CHECK(network_is("net"));
    fake_rtos_stop();
}

// A redraw is under way: the answer comes when it is over.
static void a_busy_loop_is_waited_for(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    g_busy_ms = PATIENCE_MS / 2u;
    HAC_CHECK_EQ_INT(ask_for_network("net"), HAL_OK);
    HAC_CHECK_EQ_U64(g_clock.now_ms, PATIENCE_MS / 2u);
    fake_rtos_stop();
}

// ... but not for ever, and the answer that comes after all is not the next request's.
static void a_late_answer_is_not_taken_for_the_next_ones(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    g_busy_ms = 3u * PATIENCE_MS;
    const uint64_t asked_ms = g_clock.now_ms;
    HAC_CHECK_EQ_INT(ask_for_network("first"), HAL_ERR_TIMEOUT);
    HAC_CHECK_EQ_U64(g_clock.now_ms - asked_ms, PATIENCE_MS);
    fake_rtos_run_until(asked_ms + 4u * PATIENCE_MS);
    HAC_CHECK(network_is("first"));  // it "may be kept yet"

    g_refusal = HAL_ERR_IO;
    HAC_CHECK_EQ_INT(ask_for_network("second"), HAL_ERR_IO);
    HAC_CHECK(network_is("first"));
    fake_rtos_stop();
}

// One given up on that the loop has not come for: the newer takes its place.
static void only_the_last_request_is_written(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    g_busy_ms = PATIENCE_MS + PATIENCE_MS / 2u;
    HAC_CHECK_EQ_INT(ask_for_network("first"), HAL_ERR_TIMEOUT);
    HAC_CHECK_EQ_INT(ask_for_network("second"), HAL_OK);
    HAC_CHECK_EQ_U64(g_writes, 1u);
    HAC_CHECK(network_is("second"));
    fake_rtos_stop();
}

// The console's task and the web server's at once: the second waits for its turn, and what the
// first one asked is not mixed with it.
static void two_that_ask_take_turns(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    g_another_asks = true;
    HAC_CHECK_EQ_INT(ask_for_network("net"), HAL_OK);
    HAC_CHECK_EQ_INT(g_told_the_other, HAL_ERR_BUSY);
    HAC_CHECK(network_is("net"));
    HAC_CHECK_EQ_U64(g_writes, 1u);
    HAC_CHECK_EQ_INT(ask_for_network("later"), HAL_OK);  // the turn is given back
    HAC_CHECK(network_is("later"));

    g_busy_ms = 3u * PATIENCE_MS;
    HAC_CHECK_EQ_INT(ask_for_network("late"), HAL_ERR_TIMEOUT);
    fake_rtos_run_until(g_clock.now_ms + 3u * PATIENCE_MS);
    HAC_CHECK_EQ_INT(ask_for_network("net"), HAL_OK);  // ... after a timeout too
    fake_rtos_stop();
}

// Kept or refused, a line says of which network and never its password.
static void the_log_has_the_name_and_not_the_password(void)
{
    HAC_CHECK_EQ_INT(start(), HAL_OK);
    HAC_CHECK_EQ_INT(ask_for_network("net-a"), HAL_OK);
    g_refusal = HAL_ERR_IO;
    HAC_CHECK_EQ_INT(ask_for_network("net-b"), HAL_ERR_IO);
    net_settings_mqtt_t mqtt;
    HAC_CHECK(net_settings_make_mqtt(&mqtt, "mqtt://broker", "user-c", "secret-c") == NULL);
    HAC_CHECK_EQ_INT(net_settings_writer_mqtt(&mqtt, PATIENCE_MS), HAL_ERR_IO);
    HAC_CHECK(strstr(g_said, "net-a") != NULL && strstr(g_said, "net-b") != NULL);
    HAC_CHECK(strstr(g_said, "mqtt://broker") != NULL);
    HAC_CHECK(strstr(g_said, "12345678") == NULL && strstr(g_said, "secret-c") == NULL);
    fake_rtos_stop();
}

int main(void)
{
    HAC_RUN(before_there_is_one_nothing_is_kept);
    HAC_RUN(the_event_loop_writes_what_the_console_asks);
    HAC_RUN(none_is_kept_like_any_other);
    HAC_RUN(a_storage_that_refuses_is_said);
    HAC_RUN(a_busy_loop_is_waited_for);
    HAC_RUN(a_late_answer_is_not_taken_for_the_next_ones);
    HAC_RUN(only_the_last_request_is_written);
    HAC_RUN(two_that_ask_take_turns);
    HAC_RUN(the_log_has_the_name_and_not_the_password);
    return hac_test_summary();
}
