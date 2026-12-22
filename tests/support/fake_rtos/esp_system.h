// SPDX-License-Identifier: Apache-2.0
//
// See fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_SYSTEM_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_SYSTEM_H

typedef enum {
    ESP_RST_POWERON = 1,
    ESP_RST_SW = 3,
    ESP_RST_TASK_WDT = 6,
} esp_reset_reason_t;

esp_reset_reason_t esp_reset_reason(void);  // the test's
_Noreturn void esp_restart(void);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_SYSTEM_H
