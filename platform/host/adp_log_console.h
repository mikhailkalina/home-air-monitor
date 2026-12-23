// SPDX-License-Identifier: Apache-2.0
//
// The host port_log implementation: one line per call, to stdout for
// LOG_LEVEL_INFO/DEBUG and stderr for LOG_LEVEL_WARN/ERROR, with fields
// rendered as "key=value" pairs after the message.
//
// The simulator's modules log through it, and tests/contract/
// test_port_log_contract.c holds it to the contract the board's
// (platform/esp32_t5s3/adp_log.c, over ESP_LOG) keeps.

#ifndef HAC_PLATFORM_HOST_ADP_LOG_CONSOLE_H
#define HAC_PLATFORM_HOST_ADP_LOG_CONSOLE_H

#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    port_log_t port;
} adp_log_console_t;

void adp_log_console_init(adp_log_console_t *l);

const port_log_t *adp_log_console_port(const adp_log_console_t *l);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ADP_LOG_CONSOLE_H
