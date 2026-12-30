// SPDX-License-Identifier: Apache-2.0
//
// The web server of the device's own network (docs/adr/0066-the-network-set-up-from-a-phone.md):
// one page, at "/", with the form of core/ui/setup_form.h. What it brings back is read by
// setup_request.h and kept through net_settings_writer.h. Every other address leads to that page,
// which is how a phone notices it by itself.
//
// ESP-IDF's server, with a task of its own whose stack is in PSRAM, as is all that this keeps: the
// form's texts, passwords among them, are wiped when it stops. Nothing here logs one.
//
// Tested on the host over a stand-in for ESP-IDF's server: tests/unit/test_setup_server.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_SETUP_SERVER_H
#define HAC_APPS_FIRMWARE_ESP32_SETUP_SERVER_H

#include <stdint.h>

#include "hal_status.h"
#include "port_log.h"
#include "setup_request.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const port_log_t *log;
    const language_t *language;    // of the pages
    const char *device;            // the network's name, their heading; borrowed until the stop
    const uint8_t *address;        // of the board there, four octets; copied
    const setup_settings_t *kept;  // copied
    void (*on_kept)(void *ctx);    // on the server's task: what came is kept, and the page says so
    void *ctx;
} setup_server_config_t;

// HAL_ERR_NO_MEM, HAL_ERR_IO: it does not run. One at a time: HAL_ERR_BUSY for a second.
hal_status_t setup_server_start(const setup_server_config_t *cfg);

// Waits for a request under way: up to some ten seconds for a phone that has gone in the middle of
// one. Nothing if it does not run.
void setup_server_stop(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SETUP_SERVER_H
