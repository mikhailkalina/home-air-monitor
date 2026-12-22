// SPDX-License-Identifier: Apache-2.0
//
// A firmware that stands still restarts itself
// (docs/adr/0045-a-hung-firmware-restarts.md): ESP-IDF's task watchdog, told
// to panic, waits for a sign of life from the event loop. The watch begins in
// app_main(), before the panel, the bus and the sensors, so a boot that never
// gets as far as the event loop ends the same way. The restart is one like any
// other: an update from the card that has not confirmed itself is rolled back
// by it (docs/adr/0037-firmware-from-the-card.md).
//
// The idle tasks stay watched, as ESP-IDF sets them up: a task that never
// yields is a hang too.
//
// Not watched: the card's, the touch, the Wi-Fi and the MQTT tasks. The device
// measures and shows without them, and a card that takes seconds over every
// access is no reason to restart it twice a minute.

#ifndef HAC_APPS_FIRMWARE_ESP32_HANG_WATCH_H
#define HAC_APPS_FIRMWARE_ESP32_HANG_WATCH_H

#include <stdbool.h>

#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: how long without a sign of life is a hang. The event loop gives one
// at every pass, at most EVENT_LOOP_LONGEST_WAIT_MS and a pass's work apart;
// the longest work seen in one is a full refresh during an update, 3.9 s
// (2026-10-23). What it costs is the time a hung device stands still.
#define HANG_WATCH_TIMEOUT_MS 30000u

// Once, from app_main(), in a boot that goes on to the event loop. Logs what
// stood still if the last run ended so. `unconfirmed`: this image is an update
// on its first run (fw_update_unconfirmed()), which hang_watch_hang() may have
// been asked to stop. Without a watchdog, which is logged, the rest runs.
void hang_watch_start(const port_log_t *log, bool unconfirmed);

// A sign of life; from any task.
void hang_watch_feed(void);

// For the console's `hang`: the event loop stops, for ever, at its next pass
// -- or, with `at_next_update`, before the first frame of the next update from
// the card, once, for the bootloader to roll back. That survives a restart, in
// RTC memory, where another build may keep something else: install the same
// image again to try it.
void hang_watch_hang(bool at_next_update);

// On the event loop's task: does not return if it has been asked to stop.
void hang_watch_hang_if_asked(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_HANG_WATCH_H
