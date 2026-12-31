// SPDX-License-Identifier: Apache-2.0

#include "app/app_core.h"

#include <string.h>

#include "recording/card_status.h"

// CHOICE: the wait after a redraw that failed. Without one a failing panel is
// driven again at every step: the redraw stays due, since nothing reached the
// glass. That is what the board's first flash with EPDiy did, several hundred
// failing full refreshes a minute. Doubling from a second to a minute: a
// failure that clears itself is over within a second, and one that does not
// leaves the sensors and the reporter their time -- it is a point before which
// no redraw is tried, not a longer sleep.
#define BACKOFF_FIRST_MS 1000u
#define BACKOFF_MAX_MS 60000u

// CHOICE: on a battery, up to an hour, as for a report without a network
// (REPORT_BATTERY_RETRY_MAX_MS). There every try is a wake of its own and a
// drive of the panel: one a minute halved the cell's life.
#define BACKOFF_MAX_ON_BATTERY_MS 3600000u

app_core_config_t app_core_config_default(void)
{
    const app_core_config_t cfg = {
        .policy = update_policy_config_default(),
        .screens = screen_controller_config_default(),
        .link = link_hold_config_default(),
        .shortest_sleep_ms = APP_CORE_DEFAULT_SHORTEST_SLEEP_MS,
    };
    return cfg;
}

// Whether it may ever be put to sleep on a battery.
static bool can_sleep(const app_core_t *c)
{
    return c->deps.sleep_room != NULL;
}

// The state the last deep sleep left, if one did, into the modules just set up.
static void go_on_after_a_sleep(app_core_t *c)
{
    port_storage_t *storage = c->deps.storage;
    const persisted_state_t *was = c->deps.sleep_room;
    if (!can_sleep(c) ||
        storage->retained_get(storage, c->deps.sleep_room, sizeof(*was)) != HAL_OK ||
        !persisted_state_valid(was, c->deps.clock->now_ms(c->deps.clock))) {
        return;
    }
    sensor_manager_resume(c->deps.sensors, &was->sensors);
    if (c->deps.power != NULL) {
        power_status_resume(c->deps.power, &was->power);
    }
    if (c->deps.reporter != NULL) {
        reporter_resume(c->deps.reporter, &was->reporter);
    }
    if (c->deps.history != NULL) {
        history_resume(c->deps.history, &was->history);
        c->history_told = true;
    }
    duty_cycle_resume(&c->duty, &was->duty);
    screen_controller_resume(&c->screens, was->duty.policy.mode == POWER_MODE_CRITICAL);
    link_hold_resume(&c->link, was->link_shown);
    c->reading.link = was->link_shown;
    c->reading.unreported = was->policy.last_rendered.unreported;
    c->reading.wifi_rssi_dbm = was->reporter.last_rssi_dbm;
    c->reading.card = was->policy.last_rendered.card;
    c->look = was->look;
    c->policy.kept = was->policy;
    c->watch = was->watch;
    c->rendered_ms = was->rendered_ms;
    c->failures = was->failures;
    c->redraw_not_before_ms = was->redraw_not_before_ms;
    c->frame_shown = was->frame_shown;
    c->redraw_over = was->redraw_over;
    c->sleeps = was->sleeps;
}

hal_status_t app_core_init(app_core_t *c, const app_core_deps_t *deps, const app_core_config_t *cfg)
{
    if (c == NULL || deps == NULL || cfg == NULL || deps->clock == NULL || deps->display == NULL ||
        deps->zone == NULL || deps->sensors == NULL || deps->glass_pixels == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    const port_display_t *d = deps->display;
    if (deps->glass_pixels_size < framebuffer_required_size(d->width, d->height, d->format) ||
        (deps->sleep_room != NULL && deps->storage == NULL)) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(c, 0, sizeof(*c));
    c->deps = *deps;
    framebuffer_init(&c->glass, deps->glass_pixels, deps->glass_pixels_size, d->width, d->height,
                     d->format);

    air_reading_init(&c->reading);
    const update_policy_limits_t limits = update_policy_limits_from_display(d);
    update_policy_init(&c->policy, deps->clock, &cfg->policy, &limits);
    screen_controller_init(&c->screens, &cfg->screens);
    link_hold_init(&c->link, &cfg->link);
    // On a battery the first redraw comes before the reporter's first step.
    c->reading.link = (deps->reporter != NULL) ? LINK_UNKNOWN : LINK_OFF;
    recorder_watch_init(&c->watch);
    c->shortest_sleep_ms = cfg->shortest_sleep_ms;
    duty_cycle_init(&c->duty, deps->sensors);
    c->look = (deps->storage != NULL) ? look_load(deps->storage) : look_default();
    go_on_after_a_sleep(c);
    return HAL_OK;
}

static uint64_t earlier(uint64_t a, uint64_t b)
{
    return (a < b) ? a : b;
}

// Whether the battery's pace applies now, sleeps and reports included. Never without
// `sleep_room`: step_supply() leaves the mode at USB's then.
static bool on_battery(const app_core_t *c)
{
    return c->duty.policy.kept.mode != POWER_MODE_USB;
}

// Whether the cell is not to be drained any further.
static bool on_an_empty_cell(const app_core_t *c)
{
    return c->duty.policy.kept.mode == POWER_MODE_CRITICAL;
}

// --- input ---------------------------------------------------------------------

// A choice in the menu. One that cannot be stored is in force all the same, for whoever made
// it sees it. False if it was chosen already.
static bool choose_one(app_core_t *c, look_choice_t choice)
{
    if (c->look.chosen[choice.item] == choice.option) {
        return false;
    }
    c->look.chosen[choice.item] = choice.option;
    const hal_status_t stored = (c->deps.storage != NULL)
                                    ? look_save(c->deps.storage, &c->look, choice.item)
                                    : HAL_ERR_UNSUPPORTED;
    if (c->deps.observer.look_chosen != NULL) {
        c->deps.observer.look_chosen(c->deps.observer.ctx, choice.item, choice.option, stored);
    }
    return true;
}

// All that one tap chose. False if nothing of it is new.
static bool choose(app_core_t *c, const look_choices_t *choices)
{
    bool changes = false;
    for (size_t i = 0u; i < choices->count; ++i) {
        changes = choose_one(c, choices->of[i]) || changes;
    }
    return changes;
}

static void tell_tapped(const app_core_t *c, const input_event_t *up)
{
    if (c->deps.observer.tapped != NULL) {
        c->deps.observer.tapped(c->deps.observer.ctx, up, screen_controller_screen(&c->screens));
    }
}

// An update has got to `progress`, or could not begin: to the screen, and to Home Assistant.
static void show_update(app_core_t *c, const firmware_update_progress_t *progress)
{
    screen_controller_firmware_update(&c->screens, &c->policy, progress,
                                      c->deps.clock->now_ms(c->deps.clock));
    c->update_pending = true;
    c->installing = c->installing && firmware_update_active(progress);
    reporter_set_installing(c->deps.reporter, c->installing);
}

// Somebody wants the firmware that is offered. False if nothing comes of it: there is none, an
// update is under way, or the cell is empty.
static bool install_firmware(app_core_t *c)
{
    const app_hooks_t *h = &c->deps.hooks;
    const firmware_offer_t *offer = reporter_offer(c->deps.reporter);
    if (offer == NULL || h->firmware_install == NULL || on_an_empty_cell(c) ||
        screen_controller_updating(&c->screens)) {
        return false;
    }
    c->installing = h->firmware_install(h->ctx, offer);
    const firmware_update_progress_t progress = {
        .stage = c->installing ? FIRMWARE_UPDATE_FETCHING : FIRMWARE_UPDATE_FAILED,
        .total_bytes = offer->bytes,
    };
    show_update(c, &progress);
    return true;
}

// A tap on the offer that the glass shows, which may be another one by now: then nothing.
static bool install_what_was_shown(app_core_t *c, const char *version)
{
    const firmware_offer_t *offer = reporter_offer(c->deps.reporter);
    return offer != NULL && strcmp(offer->version, version) == 0 && install_firmware(c);
}

// What a tap asks for. True if it has made a redraw due.
static bool answer_tap(app_core_t *c, const screen_tap_t *tap, const input_event_t *up)
{
    if (tap->kind == SCREEN_TAP_CHOOSES) {
        return choose(c, &tap->choices);
    }
    if (tap->kind == SCREEN_TAP_NOTHING ||
        (tap->kind == SCREEN_TAP_INSTALLS && !install_what_was_shown(c, tap->version))) {
        return false;
    }
    tell_tapped(c, up);
    c->about_to_sleep = false;  // there is somebody again
    if (tap->kind == SCREEN_TAP_ASKS_CARD && c->deps.hooks.card != NULL) {
        c->deps.hooks.card(c->deps.hooks.ctx, tap->work);
    }
    return true;
}

bool app_core_take_input(app_core_t *c)
{
    if (c->deps.input == NULL) {
        return false;
    }
    bool due = false;
    input_event_t ev;
    while (c->deps.input->poll(c->deps.input, &ev)) {
        const screen_tap_t tap = screen_controller_input(&c->screens, &c->policy, &ev);
        due = answer_tap(c, &tap, &ev) || due;
    }
    return due;
}

void app_core_firmware_update(app_core_t *c, const firmware_update_progress_t *progress)
{
    show_update(c, progress);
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
    in.look = &c->look;
    in.sensors = c->deps.sensors;
    in.network = (c->deps.reporter != NULL) ? &c->network : NULL;
    in.history = c->deps.history;
    in.firmware.news = reporter_firmware_news(c->deps.reporter);
    in.firmware.offer = reporter_offer(c->deps.reporter);
    if (c->deps.hooks.facts != NULL) {
        c->deps.hooks.facts(c->deps.hooks.ctx, &in);
    }
    return in;
}

// What was put on the glass before a deep sleep, drawn again: the same reading at the
// same time gives the same frame. For what is to be compared with it, here and in the
// display's driver.
static void draw_the_glass_again(app_core_t *c, framebuffer_t *fb)
{
    screen_inputs_t in = screen_inputs(c, c->rendered_ms);
    in.reading = &c->policy.kept.last_rendered;
    screen_controller_render(&c->screens, fb, &in);
    memcpy(c->glass.pixels, fb->pixels, fb->pixels_size);
    c->deps.display->assume_shown(c->deps.display);
    c->glass_known = true;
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
    // A full refresh repaints the whole panel (NULL); a partial one only what
    // differs from the glass.
    const bool full = (d->action == UPDATE_FULL);
    if (!full && !c->glass_known) {
        draw_the_glass_again(c, fb);
    }
    const screen_inputs_t in = screen_inputs(c, now_ms);
    screen_controller_render(&c->screens, fb, &in);

    rect_t changed;
    if (!full && !framebuffer_diff_dirty_rect(fb, &c->glass, &changed)) {
        // Due, and it draws what is there: humidity gone from 45.6 to 46.3 is
        // due as a held offset and still says "46 %". That is done, not
        // failed. Taken for a failure it was tried again and again, the
        // backoff holding a tap for up to a minute; flushed, it would spend a
        // partial refresh on nothing.
        update_policy_already_shown(&c->policy, &c->reading);
        c->rendered_ms = now_ms;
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
    c->glass_known = true;
    c->rendered_ms = now_ms;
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
        const uint64_t shown_ms = c->deps.clock->now_ms(c->deps.clock);
        screen_controller_committed(&c->screens, shown_ms, &r.screen);
        if (r.screen.screen_changed && r.screen.by == SCREEN_BY_TAP &&
            r.screen.screen == SCREEN_HOME) {
            c->person_until_ms = shown_ms + APP_CORE_AFTER_A_PERSON_MS;
        }
    }
    r.failures = c->failures;
    r.partials = update_policy_partials_since_full(&c->policy);
    if (c->deps.observer.redraw_ended != NULL) {
        c->deps.observer.redraw_ended(c->deps.observer.ctx, &r);
    }
    return r.result;
}

// 0 while things are working, then BACKOFF_FIRST_MS doubling to `max_ms`.
static uint32_t backoff_ms(uint32_t failures, uint32_t max_ms)
{
    if (failures == 0u) {
        return 0u;
    }
    uint32_t ms = BACKOFF_FIRST_MS;
    for (uint32_t i = 1u; i < failures && ms < max_ms; ++i) {
        ms *= 2u;
    }
    return (ms < max_ms) ? ms : max_ms;
}

// The panel is to be tried at once again, whatever it did before: there is somebody to see
// it, or another supply to drive it with.
static void start_the_tries_over(app_core_t *c)
{
    c->failures = 0u;
    c->redraw_not_before_ms = 0u;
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

// Whether the numbers are newer than what the last report carried, as the screen tells them
// apart. Not said on USB, whose session has them within the minute.
static bool numbers_unreported(const app_core_t *c)
{
    const air_sample_t *sent = on_battery(c) ? reporter_last_sent(c->deps.reporter) : NULL;
    return sent != NULL && !view_model_same_numbers(&c->reading.air, sent, &c->look);
}

static void redraw(app_core_t *c, const update_decision_t *d, uint64_t now_ms)
{
    // A report that follows at once carries what is drawn here.
    c->reading.unreported = !c->report_follows && numbers_unreported(c);
    if (c->deps.observer.redraw_begins != NULL) {
        c->deps.observer.redraw_begins(c->deps.observer.ctx, d,
                                       update_policy_partials_since_full(&c->policy),
                                       c->reading.unreported, now_ms);
    }
    const app_hooks_t *h = &c->deps.hooks;
    if (h->around_redraw != NULL) {
        h->around_redraw(h->ctx, true);
    }
    const app_redraw_result_t result = draw_and_tell(c, d, now_ms);
    if (h->around_redraw != NULL) {
        h->around_redraw(h->ctx, false);
    }
    const uint32_t max_ms = on_battery(c) ? BACKOFF_MAX_ON_BATTERY_MS : BACKOFF_MAX_MS;
    c->redraw_not_before_ms = (result == APP_REDRAW_FAILED) ? c->deps.clock->now_ms(c->deps.clock) +
                                                                  backoff_ms(c->failures, max_ms)
                                                            : 0u;
    tell_first_redraw(c, result);
}

// Asks the policy whether a redraw is due, makes it unless the last one failed
// just now, and returns when to ask again.
static uint64_t step_redraw(app_core_t *c, uint64_t now_ms)
{
    const screen_inputs_t in = screen_inputs(c, now_ms);
    update_decision_t d;
    screen_controller_evaluate(&c->screens, &c->policy, &in, &d);

    // An update's milestone waits for nothing: the updater does not write on
    // until it has been tried.
    const bool milestone = c->update_pending;
    c->update_pending = false;
    const bool may_redraw = milestone || now_ms >= c->redraw_not_before_ms;

    if (d.action != UPDATE_NONE && may_redraw) {
        redraw(c, &d, now_ms);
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

static reporter_pace_t reports_at(power_mode_t mode)
{
    switch (mode) {
        case POWER_MODE_USB:
            return REPORTER_CONTINUOUS;
        case POWER_MODE_BATTERY:
            return REPORTER_ON_CHANGE;
        case POWER_MODE_LOW:
        case POWER_MODE_CRITICAL:
        default:
            return REPORTER_SELDOM;
    }
}

// The supply, and what the pace of the sensors and of the reports is on it, a battery's
// extra measurements and looks among it.
static void step_supply(app_core_t *c)
{
    if (c->deps.power == NULL) {
        return;
    }
    const uint64_t now_ms = c->deps.clock->now_ms(c->deps.clock);
    power_status_step(c->deps.power, now_ms, &c->reading);
    if (!can_sleep(c)) {
        return;
    }
    const app_observer_t *o = &c->deps.observer;
    const power_mode_t was = c->duty.policy.kept.mode;
    const power_mode_t mode =
        duty_cycle_supply(&c->duty, c->reading.power_source, &c->reading.battery_mv, now_ms);
    if (mode != was) {
        start_the_tries_over(c);
        if (o->mode_changed != NULL) {
            o->mode_changed(o->ctx, mode, &c->reading.battery_mv, now_ms);
        }
    }
    if (c->deps.reporter != NULL) {
        // What fetches a firmware wants the network for longer than a report has it.
        reporter_set_pace(c->deps.reporter, c->installing ? REPORTER_CONTINUOUS : reports_at(mode),
                          now_ms);
    }
    screen_controller_cell_empty(&c->screens, &c->policy, on_an_empty_cell(c), now_ms);
    duty_cycle_note_t note;
    duty_cycle_extras(&c->duty, now_ms, &note);
    if (note.extra != POWER_EXTRA_NONE && o->paced != NULL) {
        o->paced(o->ctx, &note, now_ms);
    }
}

// The poll. An empty cell starts no measurement, but one under way is collected: the
// sleep waits for it.
static uint64_t step_sensors(app_core_t *c)
{
    sensor_manager_t *m = c->deps.sensors;
    if (on_an_empty_cell(c) &&
        !sensor_manager_measuring(m, c->deps.clock->now_ms(c->deps.clock), UINT32_MAX)) {
        return APP_CORE_NO_DEADLINE;
    }
    return sensor_manager_poll(m, &c->reading.air);
}

// A report is over, and the glass may still say that its numbers are newer than the last
// one's. After one that failed it says that alone.
static uint64_t show_report_over(app_core_t *c, uint64_t now_ms)
{
    const bool said = c->reading.unreported;
    c->reading.unreported = numbers_unreported(c);
    return (said && !c->reading.unreported) ? now_ms : APP_CORE_NO_DEADLINE;
}

// The link as it is now, or how far a battery's last report got, to the screen.
static uint64_t show_link(app_core_t *c, uint64_t now_ms)
{
    const app_observer_t *o = &c->deps.observer;
    uint64_t due = APP_CORE_NO_DEADLINE;
    bool changed = false;
    if (c->deps.reporter != NULL && on_battery(c)) {
        link_hold_report(&c->link, c->network.link, &changed);
        due = changed ? now_ms : APP_CORE_NO_DEADLINE;  // the redraw came first
    } else {
        due = link_hold_step(&c->link, c->network.link, now_ms, &changed);
    }
    c->reading.link = link_hold_shown(&c->link);
    c->reading.wifi_rssi_dbm = c->network.last_rssi_dbm;
    if (changed && o->link_changed != NULL) {
        o->link_changed(o->ctx, c->reading.link, c->link.changes, now_ms);
    }
    return due;
}

// The reporter, and the link as it is after its step. Without a reporter there is no
// link to show.
static uint64_t step_network(app_core_t *c, uint64_t now_ms)
{
    const app_observer_t *o = &c->deps.observer;
    uint64_t due = APP_CORE_NO_DEADLINE;
    c->report_due_ms = APP_CORE_NO_DEADLINE;
    if (c->deps.reporter != NULL) {
        reporter_note_t note;
        c->report_due_ms = reporter_step(c->deps.reporter, &c->reading, now_ms, &note);
        if (o->reported != NULL) {
            o->reported(o->ctx, c->deps.reporter, &note, now_ms);
        }
        due = note.report_ended ? show_report_over(c, now_ms) : APP_CORE_NO_DEADLINE;
        if (note.install && install_firmware(c)) {
            due = now_ms;  // on a battery the redraw came first
        }
    }
    reporter_status(c->deps.reporter, &c->network);
    return earlier(due, show_link(c, now_ms));
}

// What the glass was last made to say about touch; nothing before there is a frame.
static touch_status_t touch_on_the_glass(const app_core_t *c)
{
    return c->policy.kept.have_last_rendered ? c->policy.kept.last_rendered.touch : TOUCH_OFF;
}

// What the glass is to say about touch. That it works: while the controller answers, but not on
// into a deep sleep, in which the device hears nothing and the glass goes on showing it: a
// screen that nobody closed gives way to one without it, and the sleep needs no redraw more.
// An empty cell answers none. That it failed: until it answers again, through every sleep and
// every wake that does not ask it.
static touch_status_t touch_to_show(app_core_t *c, diag_device_state_t state)
{
    if (!on_battery(c)) {
        c->about_to_sleep = false;
    } else if (screen_controller_left_alone(&c->screens)) {
        c->about_to_sleep = true;
    }
    if (state == DIAG_DEVICE_RUNNING) {
        return (c->about_to_sleep || on_an_empty_cell(c)) ? TOUCH_OFF : TOUCH_WORKS;
    }
    const bool failed = state == DIAG_DEVICE_MISSING || touch_on_the_glass(c) == TOUCH_FAILED;
    return failed ? TOUCH_FAILED : TOUCH_OFF;
}

// What the device is to a PC, `now`, to the screen: at once, but for a PC that is gone,
// which has APP_CORE_PC_GONE_AFTER_MS to come back while there is a cable. Returns when that
// is over.
static uint64_t show_usb(app_core_t *c, usb_link_t now, uint64_t now_ms)
{
    const bool cable = c->reading.power_source != POWER_SOURCE_BATTERY;
    const bool gone = cable && now == USB_LINK_NONE && c->reading.usb != USB_LINK_NONE;
    if (gone && !c->pc_gone) {
        c->pc_gone_since_ms = now_ms;
    }
    c->pc_gone = gone;
    if (gone && now_ms < c->pc_gone_since_ms + APP_CORE_PC_GONE_AFTER_MS) {
        return c->pc_gone_since_ms + APP_CORE_PC_GONE_AFTER_MS;
    }
    c->reading.usb = cable ? now : USB_LINK_NONE;
    return APP_CORE_NO_DEADLINE;
}

// What the device does with the card, to the bar's sign.
static void show_card(app_core_t *c, const screen_inputs_t *in)
{
    const recorder_state_t recorder = in->recorder.present ? in->recorder.state : RECORDER_WAITING;
    c->reading.card = card_status(c->reading.card, &in->card, recorder);
}

// The rest of the reading after the poll, and the composition's look at it. Returns when
// something of it changes with time alone.
static uint64_t complete_reading(app_core_t *c, uint64_t now_ms)
{
    const screen_inputs_t in = screen_inputs(c, now_ms);
    const uint64_t due = show_usb(c, in.usb, now_ms);
    show_card(c, &in);
    const touch_status_t touch_was = c->reading.touch;
    c->reading.touch = touch_to_show(c, in.touch.state);
    if (on_battery(c) && c->reading.touch == TOUCH_WORKS && touch_was != TOUCH_WORKS) {
        start_the_tries_over(c);  // on a battery touch works for whoever pressed the button
    }
    // The wall clock at the same moment, so that a value's wall time is the
    // reading's minus its age (view_model_build()).
    c->reading.wall_time_ms = c->deps.clock->wall_ms(c->deps.clock);

    const app_hooks_t *h = &c->deps.hooks;
    if (h->on_reading != NULL) {
        const size_t n = recorder_watch(&c->watch, c->deps.sensors, now_ms, c->reading.wall_time_ms,
                                        c->events, RECORDER_MAX_SOURCES);
        h->on_reading(h->ctx, &c->reading, c->events, n, now_ms);
    }
    return due;
}

// Whether a battery's wake is still at its measurements: what it woke with is not what it is
// to show, send and record.
static bool gathering(const app_core_t *c, uint64_t sensors_due_ms, uint64_t now_ms)
{
    return on_battery(c) &&
           (sensors_due_ms <= now_ms ||
            sensor_manager_measuring(c->deps.sensors, now_ms, DUTY_CYCLE_GATHER_MS));
}

// The history's record of what was measured, once the wake has it all.
static void step_history(app_core_t *c, uint64_t sensors_due_ms, uint64_t now_ms)
{
    history_t *h = c->deps.history;
    if (h == NULL || gathering(c, sensors_due_ms, now_ms) ||
        history_step(h, &c->reading.air, now_ms, c->reading.wall_time_ms) == HISTORY_NOT_DUE) {
        return;
    }
    const app_observer_t *o = &c->deps.observer;
    if ((!c->history_told || h->status != c->history_status) && o->history_status != NULL) {
        o->history_status(o->ctx, h->status, &h->log.end, now_ms);
    }
    c->history_told = true;
    c->history_status = h->status;
}

// Whether a redraw and a report are to wait for a reading that is only seconds away, so that
// there is one of each. Somebody who looks at the screen, and a firmware update, wait for
// nothing.
static bool waits_for_a_reading(const app_core_t *c, uint64_t sensors_due_ms, uint64_t now_ms)
{
    return screen_controller_at_rest(&c->screens) && gathering(c, sensors_due_ms, now_ms);
}

// The redraw first, then the report: the panel and the radio each draw the cell's most,
// and the screen need not wait for the network. Nor does the sign that touch works, or that
// it failed, wait for a reading: it is the button's answer to whoever pressed it.
static uint64_t step_outputs_on_battery(app_core_t *c, uint64_t sensors_due_ms, uint64_t now_ms)
{
    const bool wait = waits_for_a_reading(c, sensors_due_ms, now_ms);
    const bool sign = c->policy.kept.have_last_rendered && c->reading.touch != TOUCH_OFF &&
                      c->reading.touch != touch_on_the_glass(c);
    const bool network = reporter_busy(c->deps.reporter) || (!wait && !c->setup_open);
    if (c->deps.reporter != NULL) {
        reporter_wait_until(c->deps.reporter, duty_cycle_co2_awaited_ms(&c->duty, now_ms));
    }
    c->report_follows = reporter_sends(c->deps.reporter, &c->reading.air, now_ms);
    c->report_due_ms = APP_CORE_NO_DEADLINE;  // while it waits, its time is the reading's
    uint64_t due = (wait && !sign) ? APP_CORE_NO_DEADLINE : step_redraw(c, now_ms);
    c->report_follows = false;
    if (network) {
        due = earlier(due, step_network(c, now_ms));
    }
    return due;
}

// On an empty cell: a report under way ends, none begins, and then the last frame, so that
// the panel and the radio do not draw from it at once.
static uint64_t step_outputs_on_an_empty_cell(app_core_t *c, uint64_t now_ms)
{
    uint64_t due = APP_CORE_NO_DEADLINE;
    if (reporter_busy(c->deps.reporter)) {
        due = step_network(c, now_ms);
    }
    if (reporter_busy(c->deps.reporter)) {
        return due;
    }
    c->report_due_ms = APP_CORE_NO_DEADLINE;
    return step_redraw(c, now_ms);
}

// Everything that goes out of the device, in the order that its supply asks for.
static uint64_t step_outputs(app_core_t *c, uint64_t sensors_due_ms, uint64_t now_ms)
{
    if (on_an_empty_cell(c)) {
        return step_outputs_on_an_empty_cell(c, now_ms);
    }
    return on_battery(c) ? step_outputs_on_battery(c, sensors_due_ms, now_ms)
                         : step_redraw(c, now_ms);
}

// When a battery's device may sleep though somebody has just closed a screen.
static uint64_t person_gone_at(const app_core_t *c, uint64_t now_ms)
{
    return (on_battery(c) && now_ms < c->person_until_ms) ? c->person_until_ms
                                                          : APP_CORE_NO_DEADLINE;
}

// The network's setup opens once its page is on the glass, and is over with it, whatever took it
// away.
static void step_network_setup(app_core_t *c)
{
    const bool open = screen_controller_setup_shown(&c->screens);
    if (open == c->setup_open) {
        return;
    }
    c->setup_open = open;
    const app_hooks_t *hooks = &c->deps.hooks;
    if (hooks->network_setup != NULL) {
        hooks->network_setup(hooks->ctx, open);
    }
}

uint64_t app_core_step(app_core_t *c)
{
    (void)app_core_take_input(c);

    step_supply(c);
    uint64_t sensors_due = step_sensors(c);
    // The time after the poll, not before it: the drivers wait out their
    // sensors' command times inside it, and a reading stamped later than the
    // time it is held against is of unknown age (sensor_manager_poll()).
    const uint64_t now_ms = c->deps.clock->now_ms(c->deps.clock);
    uint64_t due = screen_controller_tick(&c->screens, &c->policy, now_ms);
    due = earlier(due, complete_reading(c, now_ms));  // after it: whether anybody is there
    sensors_due = earlier(sensors_due, duty_cycle_next_ms(&c->duty, now_ms));

    if (!on_battery(c)) {
        due = earlier(due, step_network(c, now_ms));
    }
    if (c->deps.hooks.work != NULL) {
        due = earlier(due, c->deps.hooks.work(c->deps.hooks.ctx, now_ms));
    }
    step_history(c, sensors_due, now_ms);  // before a redraw, which may be of it
    due = earlier(due, step_outputs(c, sensors_due, now_ms));
    step_network_setup(c);
    c->others_due_ms = earlier(due, person_gone_at(c, now_ms));
    return earlier(earlier(sensors_due, c->others_due_ms), c->report_due_ms);
}

// --- deep sleep ----------------------------------------------------------------

// When to wake: for the sensors, or for what else is due. A report waits for either,
// but no longer than an interval: a device whose sensors all failed still reports.
static uint64_t wake_for(const app_core_t *c, uint64_t now_ms)
{
    if (on_an_empty_cell(c)) {
        return APP_CORE_NO_DEADLINE;
    }
    const uint64_t report_ms = (c->report_due_ms == APP_CORE_NO_DEADLINE)
                                   ? APP_CORE_NO_DEADLINE
                                   : c->report_due_ms + DUTY_CYCLE_BATTERY_MS;
    return earlier(earlier(duty_cycle_wake_ms(&c->duty, now_ms), report_ms), c->others_due_ms);
}

// The way back to the screen that a sleep leaves on the glass: the cell matters more.
bool app_core_panel_given_up(const app_core_t *c)
{
    const screen_id_t screen = screen_controller_screen(&c->screens);
    return (screen == SCREEN_HOME || screen == SCREEN_BATTERY_EMPTY) &&
           c->failures >= APP_CORE_FRAME_TRIES;
}

// Whether anything but the sensors and the storage is in the way.
static app_sleep_t may_sleep(const app_core_t *c, uint64_t now_ms, uint64_t wake_ms)
{
    if (!can_sleep(c)) {
        return APP_SLEEP_NO_ROOM;
    }
    if (c->duty.policy.kept.mode == POWER_MODE_USB) {
        return APP_SLEEP_ON_USB;
    }
    if (reporter_busy(c->deps.reporter)) {
        return APP_SLEEP_NETWORK;
    }
    if (!screen_controller_at_rest(&c->screens) && !app_core_panel_given_up(c)) {
        return APP_SLEEP_SCREEN;
    }
    if (now_ms < c->person_until_ms) {
        return APP_SLEEP_SCREEN;
    }
    if (wake_ms < now_ms + c->shortest_sleep_ms) {
        return APP_SLEEP_TOO_SOON;
    }
    return APP_SLEEP_READY;
}

static void keep(const app_core_t *c, persisted_state_t *s)
{
    s->sleeps = c->sleeps + 1u;
    s->look = c->look;
    s->policy = c->policy.kept;
    s->rendered_ms = c->rendered_ms;
    s->failures = c->failures;
    s->redraw_not_before_ms = c->redraw_not_before_ms;
    s->frame_shown = c->frame_shown;
    s->redraw_over = c->redraw_over;
    s->watch = c->watch;
    duty_cycle_keep(&c->duty, &s->duty);
    s->link_shown = link_hold_shown(&c->link);
    if (c->deps.power != NULL) {
        power_status_keep(c->deps.power, &s->power);
    }
    if (c->deps.reporter != NULL) {
        reporter_keep(c->deps.reporter, &s->reporter);
    }
    if (c->deps.history != NULL) {
        history_keep(c->deps.history, &s->history);
    }
}

app_sleep_t app_core_prepare_sleep(app_core_t *c, uint64_t *wake_ms)
{
    const uint64_t now_ms = c->deps.clock->now_ms(c->deps.clock);
    const uint64_t until_ms = wake_for(c, now_ms);
    const app_sleep_t verdict = may_sleep(c, now_ms, until_ms);
    if (verdict != APP_SLEEP_READY) {
        return verdict;
    }
    if (touch_on_the_glass(c) == TOUCH_WORKS && !c->about_to_sleep) {
        // Once: a panel that will not take it off is no reason to stay awake.
        c->about_to_sleep = true;
        return APP_SLEEP_TOUCH_SHOWN;
    }
    persisted_state_t *s = c->deps.sleep_room;
    memset(s, 0, sizeof(*s));
    if (sensor_manager_suspend(c->deps.sensors, &s->sensors) != HAL_OK) {
        return APP_SLEEP_MEASURING;
    }
    if (on_an_empty_cell(c)) {
        sensor_manager_power_down(c->deps.sensors, &s->sensors);
    }
    keep(c, s);
    persisted_state_seal(s, c->deps.clock->now_ms(c->deps.clock));
    port_storage_t *storage = c->deps.storage;
    if (storage->retained_set(storage, s, sizeof(*s)) != HAL_OK) {
        sensor_manager_stay_awake(c->deps.sensors);
        return APP_SLEEP_NOT_STORED;
    }
    *wake_ms = until_ms;
    return APP_SLEEP_READY;
}

const char *app_sleep_name(app_sleep_t sleep)
{
    switch (sleep) {
        case APP_SLEEP_READY:
            return "ready";
        case APP_SLEEP_NO_ROOM:
            return "no_room";
        case APP_SLEEP_ON_USB:
            return "on_usb";
        case APP_SLEEP_NETWORK:
            return "network";
        case APP_SLEEP_SCREEN:
            return "screen";
        case APP_SLEEP_TOO_SOON:
            return "too_soon";
        case APP_SLEEP_MEASURING:
            return "measuring";
        case APP_SLEEP_TOUCH_SHOWN:
            return "touch_shown";
        case APP_SLEEP_NOT_STORED:
            return "not_stored";
    }
    return "?";
}
