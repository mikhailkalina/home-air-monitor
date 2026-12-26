// SPDX-License-Identifier: Apache-2.0

#include "battery_rest.h"

#include <string.h>

#define TAG "battery_rest"

uint64_t battery_rest_awake_until(bool by_button, power_mode_t mode, uint64_t now_ms)
{
    return (by_button && mode != POWER_MODE_CRITICAL) ? now_ms + BATTERY_REST_BUTTON_MS : 0u;
}

void battery_rest_init(battery_rest_t *r, const battery_rest_deps_t *deps)
{
    memset(r, 0, sizeof(*r));
    r->deps = *deps;
}

static uint64_t now_ms(const battery_rest_t *r)
{
    return r->deps.clock->now_ms(r->deps.clock);
}

// From `now` until `then`, and at least a millisecond: the board is laid down by now, and
// only a boot takes it up again.
static uint64_t until(uint64_t then, uint64_t now)
{
    return (then > now) ? then - now : 1u;
}

// Whether the button ends the sleep that begins now. One that is down ends it at once, which
// is how a press in a lean wake gets its answer, the whole boot that follows. One that was
// down for the last sleep too, or for a whole boot, has had it.
static bool button_wakes(const battery_rest_t *r)
{
    const bool held = r->deps.button_held(r->deps.ctx);
    const bool answered = !r->deps.lean || *r->deps.button_was_held;
    *r->deps.button_was_held = held;
    return !held || !answered;
}

static void go_to_sleep(battery_rest_t *r, uint64_t wake_ms)
{
    const bool timed = wake_ms != APP_CORE_NO_DEADLINE;
    // Before the card is put away, so that it is on the card.
    const uint64_t now = now_ms(r);
    const log_field_t fields[] = {
        log_bool("timer", timed),
        log_u64("wake_in_ms", timed ? until(wake_ms, now) : 0u),
    };
    port_log_write(r->deps.log, LOG_LEVEL_INFO, TAG, "to deep sleep", fields,
                   sizeof(fields) / sizeof(fields[0]));
    r->deps.lay_down(r->deps.ctx);
    const bool button = button_wakes(r);
    r->deps.deep_sleep(r->deps.ctx, timed ? until(wake_ms, now_ms(r)) : BATTERY_REST_NO_TIMER,
                       button);
}

// A device that cannot store its state stays awake for good: said once.
static void tell_not_stored(battery_rest_t *r)
{
    if (!r->not_stored_told) {
        r->not_stored_told = true;
        port_log_write(r->deps.log, LOG_LEVEL_ERROR, TAG,
                       "the core's state could not be stored: no deep sleep", NULL, 0u);
    }
}

// Whether the core is to be stepped at once instead.
static bool try_deep_sleep(battery_rest_t *r)
{
    if (now_ms(r) < r->deps.awake_until_ms || r->deps.kept_awake(r->deps.ctx)) {
        return false;
    }
    uint64_t wake_ms = 0u;
    switch (r->deps.prepare_core(r->deps.ctx, &wake_ms)) {
        case APP_SLEEP_READY:
            go_to_sleep(r, wake_ms);
            break;
        case APP_SLEEP_ON_USB:
            if (r->deps.lean) {
                r->deps.usb_came(r->deps.ctx);
            }
            break;
        case APP_SLEEP_NOT_STORED:
            tell_not_stored(r);
            break;
        case APP_SLEEP_TOUCH_SHOWN:
            return true;
        case APP_SLEEP_NO_ROOM:
        case APP_SLEEP_NETWORK:
        case APP_SLEEP_SCREEN:
        case APP_SLEEP_TOO_SOON:
        case APP_SLEEP_MEASURING:
            break;
    }
    return false;
}

uint32_t battery_rest(void *ctx, uint32_t wait_ms)
{
    battery_rest_t *r = ctx;
    const uint64_t due_ms = now_ms(r) + wait_ms;
    if (try_deep_sleep(r)) {
        return 0u;
    }
    if (!r->deps.lean || wait_ms < BATTERY_REST_SHORTEST_LIGHT_MS ||
        !r->deps.light_sleep(r->deps.ctx, wait_ms)) {
        return wait_ms;
    }
    const uint64_t now = now_ms(r);
    return (due_ms > now) ? (uint32_t)(due_ms - now) : 0u;
}
