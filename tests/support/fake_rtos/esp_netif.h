// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's esp_netif.h, as far as the firmware's net_time.c uses it: the event
// that says the station has an address.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_NETIF_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_NETIF_H

#include "esp_event.h"

extern esp_event_base_t const IP_EVENT;  // the test's

typedef enum {
    IP_EVENT_STA_GOT_IP = 0,
} ip_event_t;

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_NETIF_H
