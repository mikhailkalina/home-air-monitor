// SPDX-License-Identifier: Apache-2.0
//
// The network's settings (net_settings.h) from whoever was given them into the flash
// (docs/adr/0065-the-networks-settings-on-the-device.md). The console's task asks and waits, and
// so does the web server's (setup_server.h); the event loop's writes, for a write stops everything
// that runs from the flash, and only the task that drives the panel knows that it is not being
// driven.
//
// What is kept is for the next start: the station and the MQTT client are set up once.
//
// Tested on the host over a fake FreeRTOS: tests/unit/test_net_settings_writer.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_NET_SETTINGS_WRITER_H
#define HAC_APPS_FIRMWARE_ESP32_NET_SETTINGS_WRITER_H

#include <stdint.h>

#include "hal_status.h"
#include "net_settings.h"
#include "port_clock.h"
#include "port_log.h"
#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: how long whoever asks waits for the event loop: as long as an update's milestone does,
// which waits for the same two full refreshes (event_loop.c).
#define NET_SETTINGS_WRITER_PATIENCE_MS 15000u

typedef struct {
    port_storage_t *storage;
    const port_clock_t *clock;
    const port_log_t *log;
    void (*due)(void);  // wakes the event loop for net_settings_writer_step()
} net_settings_writer_deps_t;

// Once, before the event loop starts. `deps` is copied, what it points to borrowed.
// HAL_ERR_NO_MEM: nothing can be kept, and every request says HAL_ERR_NOT_READY.
hal_status_t net_settings_writer_init(const net_settings_writer_deps_t *deps);

// From any task but the event loop's: have `wifi` or `mqtt` kept, as net_settings_make_*()
// has filled it, or, all "", none. The storage's answer; HAL_ERR_TIMEOUT if the event loop has
// not given it within `timeout_ms`, when it may be kept yet; HAL_ERR_BUSY if another task's was
// not over by then, and this one not begun; HAL_ERR_NOT_READY before net_settings_writer_init().
hal_status_t net_settings_writer_wifi(const net_settings_wifi_t *wifi, uint32_t timeout_ms);
hal_status_t net_settings_writer_mqtt(const net_settings_mqtt_t *mqtt, uint32_t timeout_ms);

// On the event loop's task, between two redraws, at any time: writes what is asked for.
void net_settings_writer_step(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_NET_SETTINGS_WRITER_H
