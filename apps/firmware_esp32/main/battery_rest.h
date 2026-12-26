// SPDX-License-Identifier: Apache-2.0
//
// What the board does with the time between two steps of the core when it runs on a battery
// (docs/adr/0053-deep-sleep-on-the-board.md): the deep sleep once the core is ready for one
// and nothing of the board's own is in the way; until then, in a wake that has only its
// sensors to wait for, light sleep; otherwise nothing, and the event loop waits awake.
//
// Whether the core is ready is the core's (app_core_prepare_sleep()), on USB never. The
// order here: the board's own reasons first, since a core that has said yes is not to be
// stepped again; then the core; then everything laid down, which takes its time; then the
// sleep, for what is left until the wake.
//
// Without ESP-IDF, tested on the host (tests/unit/test_battery_rest.c). Everything that
// touches the board is the composition's, handed in.

#ifndef HAC_APPS_FIRMWARE_ESP32_BATTERY_REST_H
#define HAC_APPS_FIRMWARE_ESP32_BATTERY_REST_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_core.h"
#include "app/power_policy.h"
#include "port_clock.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE, the owner's of 2026-12-22 (docs/phase-5-plan.md): how long the board stays awake
// after a press of its button, the screen answering taps. Not on an empty cell, whose screen
// answers none (docs/adr/0054-the-cut-off.md).
#define BATTERY_REST_BUTTON_MS 60000u

// ESTIMATE: a wait shorter than this is waited awake: going into light sleep and back takes
// the chip a few milliseconds of its own. To replace: the battery firmware's recording,
// phase 5e.
#define BATTERY_REST_SHORTEST_LIGHT_MS 20u

// battery_rest_deps_t's deep_sleep, for a sleep the timer does not end.
#define BATTERY_REST_NO_TIMER UINT64_MAX

typedef struct {
    const port_clock_t *clock;
    const port_log_t *log;
    void *ctx;  // of every call below

    // app_core_prepare_sleep(), over the core.
    app_sleep_t (*prepare_core)(void *ctx, uint64_t *wake_ms);
    // Whether something of the board's own keeps it awake: an update that waits for its first
    // frame, the RTC in the middle of being set, a card lent to a PC.
    bool (*kept_awake)(void *ctx);
    // Before the sleep: the card's files closed, the radio off, the touch controller asleep,
    // the rail down. Each wait in it ends.
    void (*lay_down)(void *ctx);
    bool (*button_held)(void *ctx);  // now
    // For `ms`, or BATTERY_REST_NO_TIMER; the button ends it or, if not `button_wakes`, is
    // left out. Does not return on the board.
    void (*deep_sleep)(void *ctx, uint64_t ms, bool button_wakes);
    // For `ms`; false, at once, while something else runs. In a lean wake only.
    bool (*light_sleep)(void *ctx, uint32_t ms);
    // USB has come to a lean wake: the rest is wanted now.
    void (*usb_came)(void *ctx);

    bool lean;                // a wake that set up only what a battery's needs
    bool *button_was_held;    // as the last sleep began: kept through the next, false before any
    uint64_t awake_until_ms;  // on the clock: no deep sleep before; 0 for none
} battery_rest_deps_t;

typedef struct {
    battery_rest_deps_t deps;
    bool not_stored_told;
} battery_rest_t;

// battery_rest_deps_t's awake_until_ms for a boot at `now_ms`, `by_button` or not, with the
// core in `mode`.
uint64_t battery_rest_awake_until(bool by_button, power_mode_t mode, uint64_t now_ms);

// `deps` is copied; what it points at must outlive this.
void battery_rest_init(battery_rest_t *r, const battery_rest_deps_t *deps);

// The event loop's rest hook (event_loop.h), `ctx` a battery_rest_t: after a step, when the
// next is `wait_ms` away. Returns what is left to wait.
uint32_t battery_rest(void *ctx, uint32_t wait_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_BATTERY_REST_H
