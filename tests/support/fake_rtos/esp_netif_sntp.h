// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's esp_netif_sntp.h, as far as the firmware's net_time.c uses it, with
// its own defaults. The function is the test's (tests/unit/test_net_time.c).

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_NETIF_SNTP_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_NETIF_SNTP_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

typedef struct {
    bool wait_for_sync;
    bool start;
    size_t num_of_servers;
    const char *servers[1];
} esp_sntp_config_t;

#define ESP_NETIF_SNTP_DEFAULT_CONFIG(server)                                             \
    {                                                                                     \
        .wait_for_sync = true, .start = true, .num_of_servers = 1u, .servers = { server } \
    }

esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_NETIF_SNTP_H
