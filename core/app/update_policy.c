// SPDX-License-Identifier: Apache-2.0

#include "app/update_policy.h"

#include <stddef.h>
#include <string.h>

update_policy_config_t update_policy_config_default(void)
{
    update_policy_config_t cfg;

    cfg.co2_delta_ppm = UPDATE_POLICY_DEFAULT_CO2_DELTA_PPM;
    cfg.temperature_delta_c = UPDATE_POLICY_DEFAULT_TEMPERATURE_DELTA_C;
    cfg.humidity_delta_rh = UPDATE_POLICY_DEFAULT_HUMIDITY_DELTA_RH;
    cfg.pressure_delta_hpa = UPDATE_POLICY_DEFAULT_PRESSURE_DELTA_HPA;
    cfg.iaq_delta = UPDATE_POLICY_DEFAULT_IAQ_DELTA;
    cfg.battery_delta_percent = UPDATE_POLICY_DEFAULT_BATTERY_DELTA_PERCENT;
    cfg.settle_after_ms = UPDATE_POLICY_DEFAULT_SETTLE_AFTER_MS;
    cfg.min_redraw_interval_ms = UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS;
    return cfg;
}

update_policy_limits_t update_policy_limits_from_display(const port_display_t *display)
{
    update_policy_limits_t limits;

    if (display == NULL) {
        // No panel to ask: permit no partial refreshes and no minimum wait.
        // Erring towards full refreshes costs power; erring the other way
        // damages the glass.
        limits.min_full_refresh_interval_ms = 0u;
        limits.max_partial_refreshes_before_full = 0u;
        return limits;
    }

    limits.min_full_refresh_interval_ms = display->min_full_refresh_interval_ms;
    limits.max_partial_refreshes_before_full = display->max_partial_refreshes_before_full;
    return limits;
}

void update_policy_init(update_policy_t *p, const port_clock_t *clock,
                        const update_policy_config_t *cfg, const update_policy_limits_t *limits)
{
    memset(p, 0, sizeof(*p));

    p->clock = clock;
    p->cfg = *cfg;
    p->limits = *limits;
}

// --- triggers --------------------------------------------------------------

// Whether the bar draws the battery's percentage: not on USB, where a bolt has
// its place (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md).
// The percentage compares only between two frames that both draw it: on USB
// a charging cell moves it with nothing on the glass to show, and a redraw
// for it would find its diff empty.
static bool battery_shown(const air_reading_t *r)
{
    return r->power_source != POWER_SOURCE_USB;
}

static bool batteries_compare(const air_reading_t *a, const air_reading_t *b)
{
    return battery_shown(a) && battery_shown(b);
}

// Whether the screen would draw another status, or another accuracy mark
// (view_model.h): a source's verdict crossing measurement_low_accuracy(). A
// change within one side of it -- BSEC's IAQ between medium and high, which on
// the host it does every few minutes -- draws the same and is no reason to
// spend a partial refresh.
static bool draws_another_status(const measurement_f32_t *a, const measurement_f32_t *b)
{
    return a->status != b->status || measurement_low_accuracy(a) != measurement_low_accuracy(b);
}

// Whether a wall time is known: the bar's "--:--" becomes a time
// of day when the clock is first set -- by SNTP, or at the console -- and the
// screen should say so without waiting for a reading to move.
// Only whether, never the time itself, which changes at every poll.
static bool wall_time_known(const air_reading_t *r)
{
    return r->wall_time_ms != 0u;
}

// A session kept and a report delivered are one picture (core/ui/view_model.h).
static link_status_t drawn_link(const air_reading_t *r)
{
    return (r->link == LINK_ONLINE) ? LINK_SENT : r->link;
}

// The quantities the home screen shows, a bit for each (home_layout_quantities()).
typedef struct {
    uint32_t now;    // with this reading
    uint32_t drawn;  // ... and with the one on the glass
} shown_t;

static shown_t shown_quantities(const update_policy_t *p, const air_reading_t *reading,
                                const home_layout_t *layout)
{
    const shown_t shown = {
        .now = home_layout_quantities(layout, &reading->air),
        .drawn = home_layout_quantities(layout, &p->kept.last_rendered.air),
    };
    return shown;
}

// A quantity compares only between two frames that both show it.
static bool compares(shown_t shown, quantity_t q)
{
    return (shown.now & shown.drawn & (1u << q)) != 0u;
}

// The bar's signs (core/ui/bar_signs.h): the link, a charging battery's bars, whether touch
// works, what the device does with its card, what it is to a PC.
//
// The link is the held one (core/app/link_hold.h): by the time it changes
// here it has stayed so for a minute, and a link that flaps never does
// (docs/adr/0031-the-network-on-the-screen.md). The power source is drawn:
// on USB a bolt in the battery (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md).
//
// That the numbers are newer than the last report is drawn with them and asks for nothing;
// that it is over does, for nothing else may be redrawn for an hour.
//
// The Wi-Fi's signal is drawn and is not here: it trembles, and would spend the panel's
// partial refreshes. Each redraw for something else brings it up to date.
static bool signs_differ(const air_reading_t *now, const air_reading_t *drawn)
{
    if (batteries_compare(now, drawn) &&
        draws_another_status(&now->battery_percent, &drawn->battery_percent)) {
        return true;
    }
    if (now->power_source == POWER_SOURCE_USB && now->battery_bars != drawn->battery_bars) {
        return true;  // a charge's few steps; on a battery the bars are the percentage's
    }
    return now->power_source != drawn->power_source || drawn_link(now) != drawn_link(drawn) ||
           (drawn->unreported && !now->unreported) || now->touch != drawn->touch ||
           now->card != drawn->card || now->usb != drawn->usb;
}

// Which quantities are shown, and the status of each with its accuracy mark.
static bool states_differ(const air_reading_t *now, const air_reading_t *drawn, shown_t shown)
{
    if (shown.now != shown.drawn) {
        return true;
    }
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (compares(shown, (quantity_t)q) &&
            draws_another_status(&now->air.by_quantity[q], &drawn->air.by_quantity[q])) {
            return true;
        }
    }
    return false;
}

// The same, the bar's signs and whether the wall time is known. Any of them changing must reach
// the glass even when no number moved: docs/requirements.md 15.1 requires a sensor error to be
// visible on screen.
static bool statuses_differ(const air_reading_t *now, const air_reading_t *drawn, shown_t shown)
{
    return states_differ(now, drawn, shown) || signs_differ(now, drawn) ||
           wall_time_known(now) != wall_time_known(drawn);
}

// --- an offset that persists ------------------------------------------------

// A reading with a delta, beside its frame on the glass, and why a redraw for
// it is due.
typedef struct {
    update_reason_t reason;
    const measurement_f32_t *now;
    const measurement_f32_t *drawn;
    float delta;
} delta_field_t;

// The readings with a delta, in a fixed order: the first that has moved gives
// the reason, and the index of each is its slot in offset_held[] and
// offset_since_ms[]. One that the two frames do not both show is the glass's
// against itself: never off.
static void delta_fields(const update_policy_t *p, const air_reading_t *r, shown_t shown,
                         delta_field_t out[UPDATE_POLICY_DELTA_FIELDS])
{
    const struct {
        update_reason_t reason;
        quantity_t quantity;
        float delta;
    } of_the_air[] = {
        {UPDATE_REASON_CO2, QUANTITY_CO2, p->cfg.co2_delta_ppm},
        {UPDATE_REASON_TEMPERATURE, QUANTITY_TEMPERATURE, p->cfg.temperature_delta_c},
        {UPDATE_REASON_HUMIDITY, QUANTITY_HUMIDITY, p->cfg.humidity_delta_rh},
        {UPDATE_REASON_PRESSURE, QUANTITY_PRESSURE, p->cfg.pressure_delta_hpa},
        {UPDATE_REASON_IAQ, QUANTITY_IAQ, p->cfg.iaq_delta},
    };
    enum { BATTERY = sizeof(of_the_air) / sizeof(of_the_air[0]) };  // the last, after them
    _Static_assert(BATTERY + 1u == UPDATE_POLICY_DELTA_FIELDS, "a slot for each delta");

    const air_reading_t *glass = &p->kept.last_rendered;
    for (size_t i = 0u; i < BATTERY; ++i) {
        const quantity_t q = of_the_air[i].quantity;
        const measurement_f32_t *drawn = &glass->air.by_quantity[q];
        out[i].reason = of_the_air[i].reason;
        out[i].now = compares(shown, q) ? &r->air.by_quantity[q] : drawn;
        out[i].drawn = drawn;
        out[i].delta = of_the_air[i].delta;
    }
    out[BATTERY].reason = UPDATE_REASON_BATTERY;
    out[BATTERY].now = batteries_compare(r, glass) ? &r->battery_percent : &glass->battery_percent;
    out[BATTERY].drawn = &glass->battery_percent;
    out[BATTERY].delta = p->cfg.battery_delta_percent;
}

// Notes, per reading with a delta, since when it has been more than
// UPDATE_POLICY_SETTLE_DELTA_FRACTION of its delta from the frame on the
// glass. Without a break: a reading back within it starts over.
static void observe_offsets(update_policy_t *p,
                            const delta_field_t fields[UPDATE_POLICY_DELTA_FIELDS], uint64_t now_ms)
{
    for (size_t i = 0u; i < UPDATE_POLICY_DELTA_FIELDS; ++i) {
        const bool off = p->kept.have_last_rendered &&
                         measurement_moved(fields[i].now, fields[i].drawn,
                                           fields[i].delta * UPDATE_POLICY_SETTLE_DELTA_FRACTION);
        if (!off) {
            p->kept.offset_held[i] = false;
        } else if (!p->kept.offset_held[i] || now_ms < p->kept.offset_since_ms[i]) {
            // A new offset -- or the monotonic clock restarted, and the old
            // stamp means nothing.
            p->kept.offset_held[i] = true;
            p->kept.offset_since_ms[i] = now_ms;
        }
    }
}

// When the first of the offsets held will have held settle_after_ms, or
// UPDATE_POLICY_NO_DEADLINE.
static uint64_t settle_at(const update_policy_t *p)
{
    uint64_t at = UPDATE_POLICY_NO_DEADLINE;
    if (p->cfg.settle_after_ms == 0u) {
        return at;
    }
    for (size_t i = 0u; i < UPDATE_POLICY_DELTA_FIELDS; ++i) {
        if (p->kept.offset_held[i]) {
            const uint64_t due = p->kept.offset_since_ms[i] + (uint64_t)p->cfg.settle_after_ms;
            if (due < at) {
                at = due;
            }
        }
    }
    return at;
}

// The first of them that has moved by more than its delta, or UPDATE_REASON_NONE.
static update_reason_t moved_reason(const delta_field_t fields[UPDATE_POLICY_DELTA_FIELDS])
{
    for (size_t i = 0u; i < UPDATE_POLICY_DELTA_FIELDS; ++i) {
        if (measurement_moved(fields[i].now, fields[i].drawn, fields[i].delta)) {
            return fields[i].reason;
        }
    }
    return UPDATE_REASON_NONE;
}

static update_reason_t due_reason(const update_policy_t *p, const air_reading_t *reading,
                                  shown_t shown,
                                  const delta_field_t fields[UPDATE_POLICY_DELTA_FIELDS],
                                  uint64_t now_ms)
{
    if (!p->kept.have_last_rendered) {
        return UPDATE_REASON_FIRST_FRAME;
    }
    if (p->kept.requested) {
        return UPDATE_REASON_REQUEST;
    }
    const update_reason_t moved = moved_reason(fields);
    if (moved != UPDATE_REASON_NONE) {
        return moved;
    }
    if (statuses_differ(reading, &p->kept.last_rendered, shown)) {
        return UPDATE_REASON_STATUS;
    }
    if (settle_at(p) <= now_ms) {
        return UPDATE_REASON_SETTLE;
    }
    return UPDATE_REASON_NONE;
}

// --- panel constraints -----------------------------------------------------

static bool partial_allowed(const update_policy_t *p)
{
    if (p->limits.max_partial_refreshes_before_full == 0u) {
        return false;  // the panel offers no usable partial mode
    }
    return p->kept.partials_since_full < p->limits.max_partial_refreshes_before_full;
}

// The earliest time at which a full refresh may be issued.
static uint64_t full_allowed_at(const update_policy_t *p, uint64_t now_ms)
{
    if (!p->kept.have_full_refresh) {
        return now_ms;  // never refreshed fully: nothing to wait for
    }
    if (now_ms < p->kept.last_full_refresh_ms) {
        return now_ms;  // the monotonic clock restarted; the old stamp is meaningless
    }
    return p->kept.last_full_refresh_ms + (uint64_t)p->limits.min_full_refresh_interval_ms;
}

// --- evaluation ------------------------------------------------------------

// What a redraw draws, which decides what may hold it back or make it full.
typedef enum {
    REDRAW_READINGS,  // the home screen's: the sensor cycle, the budget, the panel's interval
    REDRAW_CONTENT,   // the menu's and its pages': at once, partial past any count (ADR 0038)
    REDRAW_PROGRESS,  // an update's milestone: as content, and no interval holds it (ADR 0039)
} redraw_kind_t;

// One redraw per sensor cycle: one that comes due sooner after the last waits,
// and takes whatever else changes meanwhile with it. Not across a clock
// restart, where the old stamp means nothing.
static bool held_for_the_cycle(const update_policy_t *p, uint64_t now_ms, update_decision_t *out)
{
    const uint64_t redraw_at = p->kept.last_refresh_ms + (uint64_t)p->cfg.min_redraw_interval_ms;
    if (now_ms < p->kept.last_refresh_ms || now_ms >= redraw_at) {
        return false;
    }
    out->held_for_redraw_interval = true;
    out->next_deadline_ms = redraw_at;
    return true;
}

// A full refresh is wanted: the first frame, or the budget is spent.
static void decide_full(const update_policy_t *p, redraw_kind_t kind, uint64_t now_ms,
                        update_decision_t *out)
{
    out->full_forced_by_budget = (out->reason != UPDATE_REASON_FIRST_FRAME);
    const uint64_t allowed_at = (kind == REDRAW_PROGRESS) ? now_ms : full_allowed_at(p, now_ms);
    if (now_ms >= allowed_at) {
        out->action = UPDATE_FULL;
        return;
    }
    const uint64_t most_partials = (uint64_t)p->limits.max_partial_refreshes_before_full *
                                   UPDATE_POLICY_MOST_PARTIALS_PER_BUDGET;
    if (p->kept.partials_since_full < most_partials) {
        // Past the budget, before a full refresh is allowed: keep the screen
        // current with a partial one. The first redraw that is due once the
        // interval has elapsed is full, since partial_allowed() stays false
        // until a full refresh resets the count. Nothing is redrawn only
        // because the interval elapsed (docs/adr/0019-partials-past-the-budget.md).
        out->action = UPDATE_PARTIAL;
        out->full_forced_by_budget = false;
        out->partial_past_budget = true;
        return;
    }
    // A panel with no partial mode has nothing to keep the screen current
    // with, and one past the budget by the budget again has had what it may
    // take: the redraw waits for the full refresh.
    out->deferred_by_min_interval = true;
    out->next_deadline_ms = allowed_at;
}

// What the panel allows for a redraw due for `reason`, at the clock's time.
static void decide(const update_policy_t *p, update_reason_t reason, redraw_kind_t kind,
                   update_decision_t *out)
{
    const uint64_t now_ms = p->clock->now_ms(p->clock);

    memset(out, 0, sizeof(*out));
    out->action = UPDATE_NONE;
    out->reason = reason;
    if (reason == UPDATE_REASON_NONE) {
        out->next_deadline_ms = UPDATE_POLICY_NO_DEADLINE;  // nothing changes with time alone
        return;
    }
    out->next_deadline_ms = now_ms;  // due now, unless something below holds it

    // To the home screen and from it is a full refresh, at once, whatever the
    // budget and the panel's interval; and so is a page of the menu's where
    // there is no partial one. The interval is a guard against the flashing
    // refresh coming at the sensors' pace, not a measured limit
    // (board_config.h); a person's taps are paced by the time the refresh
    // itself takes (docs/adr/0034-a-change-of-screen-is-a-full-refresh.md).
    const bool has_partial = p->limits.max_partial_refreshes_before_full > 0u;
    if (reason == UPDATE_REASON_REQUEST || (reason == UPDATE_REASON_PAGE && !has_partial)) {
        out->action = UPDATE_FULL;
        return;
    }

    // The first frame is always full: there is no previous image for a partial
    // refresh to build on.
    if (reason == UPDATE_REASON_FIRST_FRAME) {
        decide_full(p, kind, now_ms, out);
        return;
    }

    if (kind == REDRAW_READINGS && held_for_the_cycle(p, now_ms, out)) {
        return;
    }

    // Content is partial for as long as the panel has a partial mode at all.
    // Without one it falls through to a full refresh, which the panel's
    // interval holds as it does any other.
    const bool content = kind != REDRAW_READINGS && has_partial;
    if (content || partial_allowed(p)) {
        out->action = UPDATE_PARTIAL;
        out->partial_past_budget = !partial_allowed(p);
        return;
    }
    decide_full(p, kind, now_ms, out);
}

void update_policy_evaluate(update_policy_t *p, const air_reading_t *reading,
                            const home_layout_t *layout, update_decision_t *out)
{
    const uint64_t now_ms = p->clock->now_ms(p->clock);
    const shown_t shown = shown_quantities(p, reading, layout);
    delta_field_t fields[UPDATE_POLICY_DELTA_FIELDS];
    delta_fields(p, reading, shown, fields);
    observe_offsets(p, fields, now_ms);
    decide(p, due_reason(p, reading, shown, fields, now_ms), REDRAW_READINGS, out);

    // Nothing due: the next thing that can change the answer without new data
    // is an offset reaching settle_after_ms.
    if (out->reason == UPDATE_REASON_NONE) {
        out->next_deadline_ms = settle_at(p);
    }
}

bool update_policy_readings_moved(const update_policy_t *p, const air_reading_t *reading,
                                  const home_layout_t *layout)
{
    const shown_t shown = shown_quantities(p, reading, layout);
    delta_field_t fields[UPDATE_POLICY_DELTA_FIELDS];
    delta_fields(p, reading, shown, fields);
    return moved_reason(fields) != UPDATE_REASON_NONE ||
           states_differ(reading, &p->kept.last_rendered, shown);
}

static update_reason_t content_reason(const update_policy_t *p, update_content_t content)
{
    if (!p->kept.have_last_rendered) {
        return UPDATE_REASON_FIRST_FRAME;
    }
    if (p->kept.requested) {
        return UPDATE_REASON_REQUEST;
    }
    switch (content) {
        case UPDATE_CONTENT_CHANGED:
            return UPDATE_REASON_STATUS;
        case UPDATE_CONTENT_PAGE:
            return UPDATE_REASON_PAGE;
        case UPDATE_CONTENT_SAME:
        default:
            return UPDATE_REASON_NONE;
    }
}

void update_policy_evaluate_partial_content(const update_policy_t *p, update_content_t content,
                                            update_decision_t *out)
{
    decide(p, content_reason(p, content), REDRAW_CONTENT, out);
}

void update_policy_evaluate_progress(const update_policy_t *p, bool changed, update_decision_t *out)
{
    // Paced by the updater, which waits for the flush: the milestone must be
    // visible before the next stage.
    const update_content_t content = changed ? UPDATE_CONTENT_CHANGED : UPDATE_CONTENT_SAME;
    decide(p, content_reason(p, content), REDRAW_PROGRESS, out);
}

void update_policy_request(update_policy_t *p)
{
    p->kept.requested = true;
}

// `rendered` is what the glass shows: deltas, statuses and offsets are
// measured from it now.
static void set_baseline(update_policy_t *p, const air_reading_t *rendered)
{
    p->kept.last_rendered = *rendered;
    p->kept.have_last_rendered = true;
    memset(p->kept.offset_held, 0, sizeof(p->kept.offset_held));
}

void update_policy_commit(update_policy_t *p, const air_reading_t *rendered,
                          const update_decision_t *decision)
{
    if (decision->action == UPDATE_NONE) {
        return;
    }

    const uint64_t now_ms = p->clock->now_ms(p->clock);

    set_baseline(p, rendered);
    p->kept.last_refresh_ms = now_ms;
    p->kept.requested = false;  // whatever was asked for is what this redraw drew

    if (decision->action == UPDATE_FULL) {
        p->kept.last_full_refresh_ms = now_ms;
        p->kept.have_full_refresh = true;
        p->kept.partials_since_full = 0u;
    } else {
        p->kept.partials_since_full++;
    }
}

void update_policy_already_shown(update_policy_t *p, const air_reading_t *rendered)
{
    set_baseline(p, rendered);
}

uint32_t update_policy_partials_since_full(const update_policy_t *p)
{
    return p->kept.partials_since_full;
}

const char *update_policy_action_name(update_action_t action)
{
    switch (action) {
        case UPDATE_NONE:
            return "none";
        case UPDATE_PARTIAL:
            return "partial";
        case UPDATE_FULL:
            return "full";
    }
    return "?";
}

const char *update_policy_reason_name(update_reason_t reason)
{
    switch (reason) {
        case UPDATE_REASON_NONE:
            return "none";
        case UPDATE_REASON_FIRST_FRAME:
            return "first-frame";
        case UPDATE_REASON_CO2:
            return "co2";
        case UPDATE_REASON_TEMPERATURE:
            return "temperature";
        case UPDATE_REASON_HUMIDITY:
            return "humidity";
        case UPDATE_REASON_PRESSURE:
            return "pressure";
        case UPDATE_REASON_IAQ:
            return "iaq";
        case UPDATE_REASON_BATTERY:
            return "battery";
        case UPDATE_REASON_SETTLE:
            return "settle";
        case UPDATE_REASON_STATUS:
            return "status";
        case UPDATE_REASON_REQUEST:
            return "request";
        case UPDATE_REASON_PAGE:
            return "page";
    }
    return "?";
}
