// SPDX-License-Identifier: Apache-2.0

#include "hang_watch.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "text/text_append.h"

#include "esp_attr.h"
#include "esp_err.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "hang_watch"

// What the watchdog calls the event loop, and app_main() before it.
#define WATCHED_NAME "event loop"

#define ALL_CORES ((1u << portNUM_PROCESSORS) - 1u)

#define NAMES_BYTES 48u
#define RECORD_MAGIC 0x48414E47u  // "HANG"

// RTC memory: kept through a restart, anything at all after a power-on.
static RTC_NOINIT_ATTR char s_hung[NAMES_BYTES];
static RTC_NOINIT_ATTR uint32_t s_hung_magic;
static RTC_NOINIT_ATTR uint32_t s_hang_update_magic;

static const port_log_t *s_log;
static esp_task_wdt_user_handle_t s_watched;
static volatile bool s_hang;

typedef struct {
    size_t len;
    bool next_is_name;
} names_t;

// ESP-IDF hands out its message in pieces: a heading, then for each task that
// gave no sign "\n - ", its name and its core.
static void collect_name(void *ctx, const char *piece)
{
    names_t *n = (names_t *)ctx;
    if (n->next_is_name) {
        if (n->len > 0u) {
            n->len = text_append_str(s_hung, sizeof(s_hung), n->len, ", ");
        }
        n->len = text_append_str(s_hung, sizeof(s_hung), n->len, piece);
    }
    n->next_is_name = strcmp(piece, "\n - ") == 0;
}

// ESP-IDF's hook, in the watchdog's interrupt just before the panic: who stood
// still, for the next boot's log. The panic's own lines reach only a terminal.
void esp_task_wdt_isr_user_handler(void)
{
    names_t names = {0};
    s_hung[0] = '\0';
    (void)esp_task_wdt_print_triggered_tasks(collect_name, &names, NULL);
    s_hung_magic = RECORD_MAGIC;
}

static void log_last_hang(void)
{
    if (esp_reset_reason() == ESP_RST_TASK_WDT) {
        const bool known = s_hung_magic == RECORD_MAGIC;
        const log_field_t fields[] = {log_str("what", known ? s_hung : "?")};
        port_log_write(s_log, LOG_LEVEL_WARN, TAG,
                       "the last run stood still: restarted by the watchdog", fields, 1u);
    }
    s_hung_magic = 0u;
}

void hang_watch_start(const port_log_t *log, bool unconfirmed)
{
    s_log = log;
    log_last_hang();
    if (unconfirmed && s_hang_update_magic == RECORD_MAGIC) {
        s_hang_update_magic = 0u;
        s_hang = true;
    }

    // Set here rather than in sdkconfig.defaults, which every image of this
    // repository shares: the others have no event loop to watch.
    const esp_task_wdt_config_t cfg = {
        .timeout_ms = HANG_WATCH_TIMEOUT_MS,
        .idle_core_mask = ALL_CORES,
        .trigger_panic = true,
    };
    esp_err_t err = esp_task_wdt_reconfigure(&cfg);
    if (err == ESP_OK) {
        err = esp_task_wdt_add_user(WATCHED_NAME, &s_watched);
    }
    const log_field_t fields[] = {
        log_u64("timeout_ms", HANG_WATCH_TIMEOUT_MS),
        log_i64("esp_err", (int64_t)err),
    };
    port_log_write(log, err == ESP_OK ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, TAG,
                   err == ESP_OK ? "watching the event loop"
                                 : "no watchdog: a firmware that hangs will stay so",
                   fields, sizeof(fields) / sizeof(fields[0]));
}

void hang_watch_feed(void)
{
    if (s_watched != NULL) {
        (void)esp_task_wdt_reset_user(s_watched);
    }
}

void hang_watch_hang(bool at_next_update)
{
    if (at_next_update) {
        s_hang_update_magic = RECORD_MAGIC;
    } else {
        s_hang = true;
    }
}

void hang_watch_hang_if_asked(void)
{
    if (!s_hang) {
        return;
    }
    port_log_write(s_log, LOG_LEVEL_WARN, TAG, "the event loop stops here, as asked", NULL, 0u);
    for (;;) {
        // Asleep, not spinning: the hang that a watch over the idle tasks
        // alone does not see.
        vTaskDelay(portMAX_DELAY);
    }
}
