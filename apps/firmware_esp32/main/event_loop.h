// SPDX-License-Identifier: Apache-2.0
//
// The FreeRTOS task that steps the core (core/app/app_core.h) and waits in
// between: until the deadline the last step returned, or until another task
// posts that something is there to look at. FreeRTOS is named in this file and
// its neighbours that own a task, never in the core. What a step does, and in
// which order, is the core's, the same for the simulator
// (docs/adr/0047-app-core.md).
//
// Beside the waiting it keeps what only a task has: the sign that it still
// turns, at every pass (hang_watch.h, docs/adr/0045-a-hung-firmware-restarts.md),
// its stack's low-water mark in the log, and the handshake with the card's
// task, which waits for the panel to be idle before it writes flash.
//
// Tested on the host over a fake FreeRTOS: tests/unit/test_event_loop.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_EVENT_LOOP_H
#define HAC_APPS_FIRMWARE_ESP32_EVENT_LOOP_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_core.h"
#include "config/settings.h"
#include "port_clock.h"
#include "port_log.h"
#include "ui/screen_firmware_update.h"

#ifdef __cplusplus
extern "C" {
#endif

// The pump waits no longer than this, whatever its deadlines, so that `alive`
// is called at least this often, and a pass's work.
#define EVENT_LOOP_LONGEST_WAIT_MS 10000u

// Called on the pump's task as each pass begins: the composition's sign that
// the pump still turns (hang_watch.h).
typedef void (*event_loop_alive_fn)(void *ctx);

// Called on the pump's task after each pass, unless another task has posted something, with
// how long the pump would now wait: the composition may spend the time in a sleep of its own
// (battery_rest.h). Returns what is left to wait.
typedef uint32_t (*event_loop_rest_fn)(void *ctx, uint32_t wait_ms);

typedef struct {
    app_core_t *core;  // app_core_init()-ed; the pump's alone from here on
    const port_clock_t *clock;
    const port_log_t *log;

    event_loop_alive_fn alive;  // may be NULL
    void *alive_ctx;
    event_loop_rest_fn rest;  // may be NULL
    void *rest_ctx;
} event_loop_deps_t;

// Starts the task: forever, it steps the core and sleeps until the deadline
// that returned, for EVENT_LOOP_LONGEST_WAIT_MS at most.
//
// `deps` is copied; the pointers it carries must outlive the task, which never
// exits. The core, and the sensors with it, are only ever touched from that
// task. Returns false if the queues or the task cannot be created; the caller
// must not start the card's task in that case.
bool event_loop_start(const event_loop_deps_t *deps, uint32_t stack_bytes, int priority,
                      int core_id);

// The card's task reports a milestone of an update, and waits until the pump,
// which alone owns the framebuffer and the panel, has tried to show it: flash
// written while the panel is driven spoils the picture. Whether it is shown
// does not matter to the update (docs/adr/0045-a-hung-firmware-restarts.md),
// nor does a pump that does not answer: it is waited for once, for 15 s, and
// after that every milestone is only left for it, until it answers again.
// Never from the pump itself; the card is started after event_loop_start().
void event_loop_firmware_update(const firmware_update_progress_t *progress);

// From the console's task: one of the owner's settings is to be `text`, as settings_set()
// reads it. The pump, which alone may write the flash (ports/port_storage.h), hands it to the
// core, whose observer logs what came of it. Never waits; those that come before the pump
// looks are taken in order. False: too many wait already, or no setting has a text as long.
bool event_loop_change_setting(setting_t setting, const char *text);

// From the console's task: the settings in force at the pump's last pass, whoever set them.
// False before event_loop_start().
bool event_loop_settings(settings_t *out);

// From another task: input is waiting -- the pump looks now rather than at
// its next deadline. Never waits; a wake that does not fit the queue is
// dropped, since one already queued does the same. Safe before the pump
// runs.
void event_loop_post_input(void);

// From another task: the network or the MQTT session changed, or a message
// arrived -- the reporter looks now. As event_loop_post_input().
void event_loop_post_network(void);

// From another task: the card's disk has come or gone, which the screen shows. As
// event_loop_post_input().
void event_loop_post_usb(void);

// From another task: the network's time arrived, or the RTC was written by
// hand -- the composition's work looks now. As event_loop_post_input().
void event_loop_post_time(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_EVENT_LOOP_H
