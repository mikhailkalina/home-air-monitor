// SPDX-License-Identifier: Apache-2.0
//
// The firmware's watch over its event loop, apps/firmware_esp32/main/
// hang_watch.c, over a stand-in for ESP-IDF's task watchdog
// (tests/support/fake_rtos/esp_task_wdt.h): one that writes down what it is
// told, and speaks as ESP-IDF 5.5's esp_task_wdt_print_triggered_tasks() does.
// That the watchdog bites, and what the bootloader then does, is the board's to
// show (docs/hardware/board_log.md, "A hung firmware restarts").

#include "hang_watch.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_system.h"
#include "esp_task_wdt.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hac_test.h"

#define SAID_MAX 8u

// --- ESP-IDF ---------------------------------------------------------------------

struct fake_wdt_user {
    uint32_t resets;
};

static struct {
    esp_err_t answer;
    esp_task_wdt_config_t cfg;
    struct fake_wdt_user user;
    uint32_t users;
    esp_reset_reason_t reset;
    const char *hung[3];  // the tasks that gave no sign; NULL ends them
} g_idf;

esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t *config)
{
    g_idf.cfg = *config;
    return g_idf.answer;
}

esp_err_t esp_task_wdt_add_user(const char *user_name, esp_task_wdt_user_handle_t *user_handle_ret)
{
    HAC_CHECK(strcmp(user_name, "event loop") == 0);
    g_idf.users++;
    *user_handle_ret = &g_idf.user;
    return ESP_OK;
}

esp_err_t esp_task_wdt_reset_user(esp_task_wdt_user_handle_t user_handle)
{
    user_handle->resets++;
    return ESP_OK;
}

esp_err_t esp_task_wdt_print_triggered_tasks(task_wdt_msg_handler msg_handler, void *opaque,
                                             int *cpus_fail)
{
    (void)cpus_fail;
    msg_handler(opaque, "Task watchdog got triggered. "
                        "The following tasks/users did not reset the watchdog in time:");
    for (size_t i = 0u; g_idf.hung[i] != NULL; ++i) {
        msg_handler(opaque, "\n - ");
        msg_handler(opaque, g_idf.hung[i]);
        msg_handler(opaque, " (CPU 0/1)");
    }
    return ESP_OK;
}

esp_reset_reason_t esp_reset_reason(void)
{
    return g_idf.reset;
}

// --- the log ---------------------------------------------------------------------

static struct {
    port_log_t port;
    const char *lines[SAID_MAX];
    char what[SAID_MAX][64];
    size_t count;
} g_said;

static void said_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                       const log_field_t *fields, size_t field_count)
{
    (void)self;
    (void)level;
    (void)tag;
    HAC_CHECK(g_said.count < SAID_MAX);
    g_said.lines[g_said.count] = msg;
    g_said.what[g_said.count][0] = '\0';
    if (field_count == 1u && fields[0].kind == LOG_FIELD_STR) {
        strncpy(g_said.what[g_said.count], fields[0].v.str, sizeof(g_said.what[0]) - 1u);
    }
    g_said.count++;
}

// The line that starts so, or NULL.
static const char *said(const char *start, const char **what)
{
    for (size_t i = 0u; i < g_said.count; ++i) {
        if (strncmp(g_said.lines[i], start, strlen(start)) == 0) {
            *what = g_said.what[i];
            return g_said.lines[i];
        }
    }
    return NULL;
}

static void boot(esp_reset_reason_t reset, bool unconfirmed)
{
    memset(&g_said, 0, sizeof(g_said));
    g_said.port.write = said_write;
    g_idf.reset = reset;
    g_idf.user.resets = 0u;
    g_idf.users = 0u;
    hang_watch_start(&g_said.port, unconfirmed);
}

// --- the event loop, as far as this is concerned ------------------------------------

static fake_clock_t g_clock;
static uint32_t g_passes;

static void loop(void *arg)
{
    (void)arg;
    for (;;) {
        hang_watch_hang_if_asked();
        hang_watch_feed();
        g_passes++;
        vTaskDelay(pdMS_TO_TICKS(1000u));
    }
}

static uint32_t passes_in_a_minute(void)
{
    g_passes = 0u;
    fake_rtos_run_until(g_clock.now_ms + 60000u);
    return g_passes;
}

static void start_loop(void)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    HAC_CHECK(xTaskCreatePinnedToCore(loop, "loop", 4096u, NULL, 5u, NULL, 1) == pdPASS);
}

// --- the tests -----------------------------------------------------------------------

static void it_watches_the_loop_and_both_idle_tasks_and_restarts(void)
{
    boot(ESP_RST_POWERON, false);
    HAC_CHECK_EQ_U64(g_idf.cfg.timeout_ms, HANG_WATCH_TIMEOUT_MS);
    HAC_CHECK_EQ_U64(g_idf.cfg.idle_core_mask, 3u);
    HAC_CHECK(g_idf.cfg.trigger_panic);
    HAC_CHECK_EQ_U64(g_idf.users, 1u);
    hang_watch_feed();
    hang_watch_feed();
    HAC_CHECK_EQ_U64(g_idf.user.resets, 2u);
    const char *what = NULL;
    HAC_CHECK(said("watching the event loop", &what) != NULL);
    HAC_CHECK(said("the last run stood still", &what) == NULL);
}

static void the_next_boot_says_what_stood_still_and_only_that_one(void)
{
    boot(ESP_RST_POWERON, false);
    g_idf.hung[0] = "event loop";
    g_idf.hung[1] = "IDLE1";
    g_idf.hung[2] = NULL;
    esp_task_wdt_isr_user_handler();
    boot(ESP_RST_TASK_WDT, false);
    const char *what = "";
    HAC_CHECK(said("the last run stood still", &what) != NULL);
    HAC_CHECK(strcmp(what, "event loop, IDLE1") == 0);

    // Its record is used up: a restart after it is no hang, and a hang whose
    // record did not make it is not given the old one's names.
    boot(ESP_RST_SW, false);
    HAC_CHECK(said("the last run stood still", &what) == NULL);
    boot(ESP_RST_TASK_WDT, false);
    HAC_CHECK(said("the last run stood still", &what) != NULL);
    HAC_CHECK(strcmp(what, "?") == 0);
}

static void names_that_do_not_fit_are_cut_not_overrun(void)
{
    g_idf.hung[0] = "a task with quite a long name for FreeRTOS";
    g_idf.hung[1] = "and another one";
    g_idf.hung[2] = NULL;
    esp_task_wdt_isr_user_handler();
    boot(ESP_RST_TASK_WDT, false);
    const char *what = "";
    HAC_CHECK(said("the last run stood still", &what) != NULL);
    HAC_CHECK(strncmp(what, g_idf.hung[0], strlen(g_idf.hung[0])) == 0);
    HAC_CHECK(strlen(what) < 48u);
}

static void without_a_watchdog_it_says_so_and_the_rest_runs(void)
{
    g_idf.answer = ESP_FAIL;
    boot(ESP_RST_POWERON, false);
    g_idf.answer = ESP_OK;
    const char *what = NULL;
    HAC_CHECK(said("no watchdog", &what) != NULL);
    HAC_CHECK(said("watching", &what) == NULL);
    hang_watch_feed();
}

// The order matters: hang_watch_hang() cannot be taken back within a run, so
// the hang asked for at once comes last.
static void a_hang_asked_for_stops_the_loop(void)
{
    // For the next update: not this run, nor a boot of a confirmed image.
    hang_watch_hang(true);
    start_loop();
    HAC_CHECK_EQ_U64(passes_in_a_minute(), 61u);
    boot(ESP_RST_SW, false);
    HAC_CHECK(passes_in_a_minute() >= 60u);

    // The update's first run, before it has given one sign of life.
    boot(ESP_RST_SW, true);
    HAC_CHECK_EQ_U64(passes_in_a_minute(), 0u);
    HAC_CHECK_EQ_U64(g_idf.user.resets, 0u);
    const char *what = NULL;
    HAC_CHECK(said("the event loop stops here", &what) != NULL);
    fake_rtos_stop();
}

int main(void)
{
    HAC_RUN(it_watches_the_loop_and_both_idle_tasks_and_restarts);
    HAC_RUN(the_next_boot_says_what_stood_still_and_only_that_one);
    HAC_RUN(names_that_do_not_fit_are_cut_not_overrun);
    HAC_RUN(without_a_watchdog_it_says_so_and_the_rest_runs);
    HAC_RUN(a_hang_asked_for_stops_the_loop);
    return hac_test_summary();
}
