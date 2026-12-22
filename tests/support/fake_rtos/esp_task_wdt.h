// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's task watchdog, as far as the firmware's hang_watch.c uses it. The
// functions are the test's (tests/unit/test_hang_watch.c).

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_TASK_WDT_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_TASK_WDT_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    uint32_t timeout_ms;
    uint32_t idle_core_mask;
    bool trigger_panic;
} esp_task_wdt_config_t;

typedef struct fake_wdt_user *esp_task_wdt_user_handle_t;
typedef void (*task_wdt_msg_handler)(void *opaque, const char *msg);

esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t *config);
esp_err_t esp_task_wdt_add_user(const char *user_name, esp_task_wdt_user_handle_t *user_handle_ret);
esp_err_t esp_task_wdt_reset_user(esp_task_wdt_user_handle_t user_handle);
esp_err_t esp_task_wdt_print_triggered_tasks(task_wdt_msg_handler msg_handler, void *opaque,
                                             int *cpus_fail);

void esp_task_wdt_isr_user_handler(void);  // hang_watch.c's

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_TASK_WDT_H
