// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's default event loop, as far as the firmware's net_time.c uses it.
// The function is the test's (tests/unit/test_net_time.c).

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_EVENT_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_EVENT_H

#include <stdint.h>

#include "esp_err.h"

typedef const char *esp_event_base_t;
typedef void *esp_event_handler_instance_t;
typedef void (*esp_event_handler_t)(void *event_handler_arg, esp_event_base_t event_base,
                                    int32_t event_id, void *event_data);

esp_err_t esp_event_handler_instance_register(esp_event_base_t event_base, int32_t event_id,
                                              esp_event_handler_t event_handler,
                                              void *event_handler_arg,
                                              esp_event_handler_instance_t *instance);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_EVENT_H
