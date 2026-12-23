// SPDX-License-Identifier: Apache-2.0

#include "app/app_core.h"

#include <string.h>

// The wait after a redraw that failed. Without one a failing panel is driven
// again at every step: the redraw stays due, since nothing reached the glass.
// That is what the board's first flash with EPDiy did, several hundred failing
// full refreshes a minute. Doubling from a second to a minute: a failure that
// clears itself is over within a second, and one that does not leaves the
// sensors and the reporter their time -- it is a point before which no redraw
// is tried, not a longer sleep.
#define BACKOFF_FIRST_MS 1000u
#define BACKOFF_MAX_MS 60000u
#define BACKOFF_MAX_SHIFT 6u

app_core_config_t app_core_config_default(void)
{
    const app_core_config_t cfg = {
        .policy = update_policy_config_default(),
        .screens = screen_controller_config_default(),
        .link = link_hold_config_default(),
        .redraw_hold_ms = 0u,
    };
    return cfg;
}

hal_status_t app_core_init(app_core_t *c, const app_core_deps_t *deps, const app_core_config_t *cfg)
{
    if (c == NULL || deps == NULL || cfg == NULL || deps->clock == NULL || deps->display == NULL ||
        deps->zone == NULL || deps->sensors == NULL || deps->glass_pixels == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    const port_display_t *d = deps->display;
    if (deps->glass_pixels_size < framebuffer_required_size(d->width, d->height, d->format)) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(c, 0, sizeof(*c));
    c->deps = *deps;
    c->redraw_hold_ms = cfg->redraw_hold_ms;
    framebuffer_init(&c->glass, deps->glass_pixels, deps->glass_pixels_size, d->width, d->height,
                     d->format);

    air_reading_init(&c->reading);
    const update_policy_limits_t limits = update_policy_limits_from_display(d);
    update_policy_init(&c->policy, deps->clock, &cfg->policy, &limits);
    screen_controller_init(&c->screens, &cfg->screens);
    link_hold_init(&c->link, &cfg->link);
    recorder_watch_init(&c->watch);
    return HAL_OK;
}

static uint64_t earlier(uint64_t a, uint64_t b)
{
    return (a < b) ? a : b;
}

// --- input ---------------------------------------------------------------------

bool app_core_take_input(app_core_t *c)
{
    if (c->deps.input == NULL) {
        return false;
    }
    bool due = false;
    input_event_t ev;
    while (c->deps.input->poll(c->deps.input, &ev)) {
        if (!screen_controller_input(&c->screens, &c->policy, &ev)) {
            continue;
        }
        due = true;
        if (c->deps.observer.tapped != NULL) {
            c->deps.observer.tapped(c->deps.observer.ctx, &ev,
                                    screen_controller_screen(&c->screens));
        }
    }
    return due;
}

void app_core_firmware_update(app_core_t *c, const firmware_update_progress_t *progress)
{
    screen_controller_firmware_update(&c->screens, &c->policy, progress,
                                      c->deps.clock->now_ms(c->deps.clock));
    c->update_pending = true;
}

// --- the redraw ----------------------------------------------------------------

// What the screens draw from, at `now_ms`, the time the reading's wall time was
// read at (view_model_build()).
static screen_inputs_t screen_inputs(const app_core_t *c, uint64_t now_ms)
{
    screen_inputs_t in;
    memset(&in, 0, sizeof(in));
    in.reading = &c->reading;
    in.now_ms = now_ms;
    in.zone = c->deps.zone;
    in.sensors = c->deps.sensors;
    in.network = (c->deps.reporter != NULL) ? &c->network : NULL;
    if (c->deps.hooks.facts != NULL) {
        c->deps.hooks.facts(c->deps.hooks.ctx, &in);
    }
    return in;
}

// Draws the frame and brings it to the glass. The policy is told only what
// happened there (docs/adr/0044-how-a-redraw-ends.md).
static app_redraw_result_t draw(app_core_t *c, const update_decision_t *d, uint64_t now_ms,
                                app_redraw_t *r)
{
    port_display_t *display = c->deps.display;
    framebuffer_t *fb = display->get_framebuffer(display);
    if (fb == NULL) {
        r->no_framebuffer = true;
        return APP_REDRAW_FAILED;
    }
    const screen_inputs_t in = screen_inputs(c, now_ms);
    screen_controller_render(&c->screens, fb, &in);

    // A full refresh repaints the whole panel (NULL); a partial one only what
    // differs from the glass.
    const bool full = (d->action == UPDATE_FULL);
    rect_t changed;
    if (!full && !framebuffer_diff_dirty_rect(fb, &c->glass, &changed)) {
        // Due, and it draws what is there: humidity gone from 45.6 to 46.3 is
        // due as a held offset and still says "46 %". That is done, not
        // failed. Taken for a failure it was tried again and again, the
        // backoff holding a tap for up to a minute; flushed, it would spend a
        // partial refresh on nothing.
        update_policy_already_shown(&c->policy, &c->reading);
        return APP_REDRAW_ALREADY_SHOWN;
    }

    r->status =
        display->flush(display, full ? NULL : &changed, full ? REFRESH_FULL : REFRESH_PARTIAL);
    if (r->status != HAL_OK) {
        // The next one is to be full. A driver may take a frame into its model
        // of the glass although it failed to drive it (EPDiy does), so that
        // the same partial refresh again would find nothing to do and report
        // success over the old picture.
        update_policy_request(&c->policy);
        return APP_REDRAW_FAILED;
    }
    update_policy_commit(&c->policy, &c->reading, d);
    memcpy(c->glass.pixels, fb->pixels, fb->pixels_size);
    return APP_REDRAW_SHOWN;
}

// draw(), what it carried to the glass, and the log told.
static app_redraw_result_t draw_and_tell(app_core_t *c, const update_decision_t *d, uint64_t now_ms)
{
    app_redraw_t r;
    memset(&r, 0, sizeof(r));
    r.decision = d;
    r.result = draw(c, d, now_ms, &r);
    if (r.result == APP_REDRAW_FAILED) {
        if (c->failures < UINT32_MAX) {
            c->failures++;
        }
    } else {
        c->failures = 0u;
        c->deferral_told = false;
        screen_controller_committed(&c->screens, c->deps.clock->now_ms(c->deps.clock), &r.screen);
    }
    r.failures = c->failures;
    r.partials = update_policy_partials_since_full(&c->policy);
    if (c->deps.observer.redraw_ended != NULL) {
        c->deps.observer.redraw_ended(c->deps.observer.ctx, &r);
    }
    return r.result;
}

// 0 while things are working, then BACKOFF_FIRST_MS doubling to BACKOFF_MAX_MS.
static uint32_t backoff_ms(uint32_t failures)
{
    if (failures == 0u) {
        return 0u;
    }
    const uint32_t shift =
        ((failures - 1u) < BACKOFF_MAX_SHIFT) ? (failures - 1u) : BACKOFF_MAX_SHIFT;
    const uint32_t ms = BACKOFF_FIRST_MS << shift;
    return (ms < BACKOFF_MAX_MS) ? ms : BACKOFF_MAX_MS;
}

// The composition's two once-only hooks, after a redraw and with the panel idle.
static void tell_first_redraw(app_core_t *c, app_redraw_result_t result)
{
    const app_hooks_t *h = &c->deps.hooks;
    if (result == APP_REDRAW_SHOWN && !c->frame_shown) {
        c->frame_shown = true;
        if (h->first_frame_shown != NULL) {
            h->first_frame_shown(h->ctx);
        }
    }
    if (!c->redraw_over) {
        c->redraw_over = true;
        if (h->first_redraw_over != NULL) {
            h->first_redraw_over(h->ctx, c->frame_shown);
        }
    }
}

static void redraw(app_core_t *c, const update_decision_t *d, uint32_t held_ms, uint64_t now_ms)
{
    if (c->deps.observer.redraw_begins != NULL) {
        c->deps.observer.redraw_begins(c->deps.observer.ctx, d,
                                       update_policy_partials_since_full(&c->policy), held_ms,
                                       now_ms);
    }
    const app_hooks_t *h = &c->deps.hooks;
    if (h->around_redraw != NULL) {
        h->around_redraw(h->ctx, true);
    }
    const app_redraw_result_t result = draw_and_tell(c, d, now_ms);
    if (h->around_redraw != NULL) {
        h->around_redraw(h->ctx, false);
    }
    c->redraw_not_before_ms = (result == APP_REDRAW_FAILED)
                                  ? c->deps.clock->now_ms(c->deps.clock) + backoff_ms(c->failures)
                                  : 0u;
    tell_first_redraw(c, result);
}

// Asks the policy whether a redraw is due, makes it unless it must wait, and
// returns when to ask again.
static uint64_t step_redraw(app_core_t *c, uint64_t now_ms, uint64_t sensors_due)
{
    const screen_inputs_t in = screen_inputs(c, now_ms);
    update_decision_t d;
    screen_controller_evaluate(&c->screens, &c->policy, &in, &d);

    // An update's milestone waits for nothing: the updater does not write on
    // until it has been tried.
    const bool milestone = c->update_pending;
    c->update_pending = false;
    const bool may_redraw = milestone || now_ms >= c->redraw_not_before_ms;

    // A partial redraw lets a sensor due during it go first: that sensor is
    // polled at the top of a step, on this thread, which the flush holds. Asked
    // at every step, so that one a little before the deadline -- a FreeRTOS
    // wait is rounded down to ticks -- waits on instead of redrawing.
    const bool held = may_redraw && !milestone && d.action == UPDATE_PARTIAL &&
                      redraw_hold_step(&c->hold, now_ms, sensors_due, c->redraw_hold_ms);
    if (held) {
        const uint64_t until = redraw_hold_until(&c->hold, c->redraw_hold_ms);
        return (d.next_deadline_ms > until) ? d.next_deadline_ms : until;
    }
    const uint32_t held_ms = redraw_hold_end(&c->hold, now_ms);

    if (d.action != UPDATE_NONE && may_redraw) {
        redraw(c, &d, held_ms, now_ms);
        // What is due now that it is over -- or still due, if it failed.
        screen_controller_evaluate(&c->screens, &c->policy, &in, &d);
    } else if (d.action == UPDATE_NONE && d.deferred_by_min_interval && !c->deferral_told) {
        c->deferral_told = true;
        if (c->deps.observer.redraw_deferred != NULL) {
            c->deps.observer.redraw_deferred(c->deps.observer.ctx, &d, now_ms);
        }
    }
    if (d.action != UPDATE_NONE && d.next_deadline_ms < c->redraw_not_before_ms) {
        return c->redraw_not_before_ms;
    }
    return d.next_deadline_ms;
}

// --- the step ------------------------------------------------------------------

// The reporter, and the link as it is after its step, held before the screen
// shows it. Without a reporter there is no link to show.
static uint64_t step_network(app_core_t *c, uint64_t now_ms)
{
    const app_observer_t *o = &c->deps.observer;
    uint64_t due = APP_CORE_NO_DEADLINE;
    if (c->deps.reporter != NULL) {
        reporter_note_t note;
        due = reporter_step(c->deps.reporter, &c->reading, now_ms, &note);
        if (o->reported != NULL) {
            o->reported(o->ctx, c->deps.reporter, &note, now_ms);
        }
    }
    reporter_status(c->deps.reporter, &c->network);
    bool changed = false;
    due = earlier(due, link_hold_step(&c->link, c->network.link, now_ms, &changed));
    c->reading.link = link_hold_shown(&c->link);
    if (changed && o->link_changed != NULL) {
        o->link_changed(o->ctx, c->reading.link, c->link.changes, now_ms);
    }
    return due;
}

// The rest of the reading after the poll, and the composition's look at it.
static void complete_reading(app_core_t *c, uint64_t now_ms)
{
    // The wall clock at the same moment, so that a value's wall time is the
    // reading's minus its age (view_model_build()).
    c->reading.wall_time_ms = c->deps.clock->wall_ms(c->deps.clock);
    c->reading.uptime_s = (uint32_t)(now_ms / 1000u);
    if (c->deps.power != NULL) {
        power_status_step(c->deps.power, now_ms, &c->reading);
    }
    air_reading_apply_age(&c->reading, now_ms, c->deps.sensors->cfg.max_age_ms);

    const app_hooks_t *h = &c->deps.hooks;
    if (h->on_reading != NULL) {
        const size_t n = recorder_watch(&c->watch, c->deps.sensors, now_ms, c->reading.wall_time_ms,
                                        c->events, RECORDER_MAX_SOURCES);
        h->on_reading(h->ctx, &c->reading, c->events, n, now_ms);
    }
}

uint64_t app_core_step(app_core_t *c)
{
    (void)app_core_take_input(c);

    const uint64_t sensors_due = sensor_manager_poll(c->deps.sensors, &c->reading);
    // The time after the poll, not before it: the drivers wait out their
    // sensors' command times inside it, and a reading stamped later than the
    // time it is aged against counts as stale (sensor_manager_poll()).
    const uint64_t now_ms = c->deps.clock->now_ms(c->deps.clock);
    complete_reading(c, now_ms);

    uint64_t due = earlier(sensors_due, step_network(c, now_ms));
    if (c->deps.hooks.work != NULL) {
        due = earlier(due, c->deps.hooks.work(c->deps.hooks.ctx, now_ms));
    }
    due = earlier(due, screen_controller_tick(&c->screens, &c->policy, now_ms));
    return earlier(due, step_redraw(c, now_ms, sensors_due));
}
