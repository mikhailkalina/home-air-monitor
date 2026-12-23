// SPDX-License-Identifier: Apache-2.0
//
// lwIP's SNTP in ESP-IDF's hands, as far as the firmware's net_time.c uses it.
// The functions are the test's (tests/unit/test_net_time.c), but for
// sntp_sync_time(), which is net_time.c's: lwIP calls it with each answer.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_SNTP_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_SNTP_H

#include <stdint.h>
#include <sys/time.h>

typedef enum {
    SNTP_SYNC_STATUS_RESET = 0,
    SNTP_SYNC_STATUS_COMPLETED,
} sntp_sync_status_t;

void esp_sntp_set_sync_interval(uint32_t interval_ms);
void sntp_set_sync_status(sntp_sync_status_t sync_status);
void sntp_sync_time(struct timeval *tv);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_SNTP_H
