// SPDX-License-Identifier: Apache-2.0

#include "loop_log.h"

#include <stddef.h>
#include <string.h>

#include "app/battery_gauge.h"
#include "app/power_policy.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "hal_status.h"
#include "history/history_log.h"
#include "port_input.h"
#include "port_sensor.h"
#include "reporting/publish_policy.h"
#include "reporting/reporter.h"

#define LOOP_TAG "event_loop"
#define BATTERY_TAG "battery"

// CHOICE: how often each source's latest sample is logged, besides what the
// sensor manager logs on every change of state -- often enough to compare
// the BME68x's temperature with the SCD41's and a reference thermometer
// (docs/requirements.md 13.2), seldom enough not to bury the rest.
#define SAMPLE_INTERVAL_MS 60000u

// CHOICE: how often the reporter's counts go to the log, as the hour's: the
// state messages one by one are DEBUG lines, which the card's log does not hold
// at its default level, and a day's publishing is read from these -- 24 lines
// a day.
#define HOUR_MS 3600000u

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

void loop_log_init(loop_log_t *l, const port_log_t *log, const sensor_manager_t *sensors,
                   const power_status_t *power, const board_battery_burst_t *burst, uint64_t now_ms)
{
    memset(l, 0, sizeof(*l));
    l->log = log;
    l->sensors = sensors;
    l->power = power;
    l->burst = burst;
    l->source = POWER_SOURCE_UNKNOWN;
    l->booted_ms = now_ms;
    for (size_t i = 0u; i < COUNT_OF(l->logged_ms); ++i) {
        l->logged_ms[i] = now_ms;
    }
}

static const char *status_text(value_status_t status)
{
    switch (status) {
        case VAL_OK:
            return "ok";
        case VAL_WARMUP:
            return "warmup";
        case VAL_STALE:
            return "stale";
        case VAL_ERROR:
            return "error";
        case VAL_UNAVAILABLE:
        default:
            return "n/a";
    }
}

// A value if it is VAL_OK, else its status, under one key.
static log_field_t value_field(const char *key, const measurement_f32_t *m)
{
    return (m->status == VAL_OK) ? log_f32(key, m->value) : log_str(key, status_text(m->status));
}

// --- what the core tells ---------------------------------------------------------

static void tapped(void *ctx, const input_event_t *up, screen_id_t next)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("next", screen_controller_screen_name(next)),
        log_u64("x", up->x),
        log_u64("y", up->y),
        log_u64("up_ms", up->ts_ms),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "tap", fields, COUNT_OF(fields));
}

static loop_log_counts_t counts_of(const reporter_t *r)
{
    const loop_log_counts_t c = {
        .state = r->state_messages,
        .heartbeats = r->state_by_reason[PUBLISH_REASON_HEARTBEAT],
        .discovery = r->discovery_messages,
        .sessions = r->sessions,
        .lost = r->sessions_lost,
        .refused = r->refusals,
    };
    return c;
}

// The hour's publishing: state messages, of them heartbeats, discovery configs,
// sessions begun and lost, messages the adapter refused. The first line comes
// an hour after boot, so a battery's boots, each a wake, have none: there every
// report has its own "published" line.
static void log_hour(loop_log_t *l, const reporter_t *r, uint64_t now_ms)
{
    const loop_log_counts_t now = counts_of(r);
    if (l->next_hour_ms == 0u) {
        l->next_hour_ms = now_ms + HOUR_MS;
        l->counted = now;
        return;
    }
    if (now_ms < l->next_hour_ms) {
        return;
    }
    const loop_log_counts_t *c = &l->counted;
    const log_field_t fields[] = {
        log_u64("state", now.state - c->state),
        log_u64("heartbeats", now.heartbeats - c->heartbeats),
        log_u64("discovery", now.discovery - c->discovery),
        log_u64("sessions", now.sessions - c->sessions),
        log_u64("lost", now.lost - c->lost),
        log_u64("refused", now.refused - c->refused),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "published in the hour", fields,
                   COUNT_OF(fields));
    l->counted = now;
    l->next_hour_ms += HOUR_MS;
    if (l->next_hour_ms <= now_ms) {
        l->next_hour_ms = now_ms + HOUR_MS;
    }
}

// A state message at DEBUG -- one a minute at least, which the card's log need
// not hold -- and a session's announcements at INFO. The reporter logs its
// sessions itself.
static void reported(void *ctx, const reporter_t *r, const reporter_note_t *note, uint64_t now_ms)
{
    loop_log_t *l = ctx;
    if (note->online_published || note->discovery_published > 0u) {
        const log_field_t fields[] = {
            log_bool("online", note->online_published),
            log_u64("discovery", note->discovery_published),
            log_u64("session", note->session),
            log_u64("now_ms", now_ms),
        };
        port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "published", fields, COUNT_OF(fields));
    }
    if (note->state_published) {
        const log_field_t fields[] = {
            log_str("reason", publish_policy_reason_name(note->reason)),
            log_u64("session", note->session),
            log_u64("now_ms", now_ms),
        };
        port_log_write(l->log, LOG_LEVEL_DEBUG, LOOP_TAG, "state published", fields,
                       COUNT_OF(fields));
    }
    log_hour(l, r, now_ms);
}

// What the supply asks of the device, decided by the gauge's median.
static void mode_changed(void *ctx, power_mode_t mode, const measurement_f32_t *battery_mv,
                         uint64_t now_ms)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("mode", power_mode_name(mode)),
        value_field("median_mv", battery_mv),
        log_u64("now_ms", now_ms),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, BATTERY_TAG, "power mode", fields, COUNT_OF(fields));
}

// At the menu. Anything but `ok`: in force until the next restart only.
static void look_chosen(void *ctx, look_item_t item, uint8_t option, hal_status_t stored)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("item", look_item_name(item)),
        log_str("option", look_option_name(item, option)),
        log_str("stored", hal_status_name(stored)),
    };
    port_log_write(l->log, (stored == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, LOOP_TAG,
                   "look chosen", fields, COUNT_OF(fields));
}

// A battery's extra measurement, or a look at the SCD41's temperature and humidity and
// what came of it: `moved` calls for a measurement (core/app/duty_cycle.h).
static void paced(void *ctx, const duty_cycle_note_t *note, uint64_t now_ms)
{
    const loop_log_t *l = ctx;
    if (note->extra != POWER_EXTRA_LOOK) {
        const log_field_t fields[] = {log_u64("now_ms", now_ms)};
        port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "CO2 on the move: measuring again", fields,
                       COUNT_OF(fields));
        return;
    }
    const log_field_t fields[] = {
        log_str("status", hal_status_name(note->status)),
        value_field("t_c", &note->seen.temperature_c),
        value_field("rh", &note->seen.humidity_rh),
        log_bool("moved", note->moved),
        log_u64("now_ms", now_ms),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "a look", fields, COUNT_OF(fields));
}

// Once a start, which says where the ring over the flash goes on, and at a failure and its end.
static void history_status(void *ctx, hal_status_t status, const history_log_kept_t *end,
                           uint64_t now_ms)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("status", hal_status_name(status)),
        log_u64("sector", end->sector),
        log_u64("slot", end->used),
        log_u64("now_ms", now_ms),
    };
    port_log_write(l->log, (status == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, LOOP_TAG,
                   "history", fields, COUNT_OF(fields));
}

static void link_changed(void *ctx, link_status_t shown, uint32_t changes, uint64_t now_ms)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("shown", link_status_name(shown)),
        log_u64("changes", changes),
        log_u64("now_ms", now_ms),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "link on the screen", fields,
                   COUNT_OF(fields));
}

// One line per redraw. No deadline field: it is due now. past_budget marks a
// partial refresh that goes past the panel's budget while the full one waits
// for its minimum interval (docs/adr/0019-partials-past-the-budget.md).
static void redraw_begins(void *ctx, const update_decision_t *d, uint32_t partials, bool unreported,
                          uint64_t now_ms)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("action", update_policy_action_name(d->action)),
        log_str("reason", update_policy_reason_name(d->reason)),
        log_u64("partials", partials),
        log_bool("forced_full", d->full_forced_by_budget),
        log_bool("past_budget", d->partial_past_budget),
        log_bool("unreported", unreported),
        log_u64("now_ms", now_ms),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "decision", fields, COUNT_OF(fields));
}

// A redraw that put a new screen on the glass: which, and, for a tap, how
// long from the finger's lift to the end of the flush -- the latency a
// person sees, measured on port_clock across the whole synchronous flush.
static void log_screen(const loop_log_t *l, const app_redraw_t *r)
{
    const screen_redraw_note_t *n = &r->screen;
    if (!n->screen_changed) {
        return;
    }
    const log_field_t fields[] = {
        log_str("screen", screen_controller_screen_name(n->screen)),
        log_str("by", screen_controller_cause_name(n->by)),
        log_u64("latency_ms", (n->by == SCREEN_BY_TAP) ? n->latency_ms : 0u),
        log_str("action", update_policy_action_name(r->decision->action)),
        log_u64("partials", r->partials),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "screen changed", fields, COUNT_OF(fields));
}

static void redraw_ended(void *ctx, const app_redraw_t *r)
{
    const loop_log_t *l = ctx;
    if (r->no_framebuffer) {
        port_log_write(l->log, LOG_LEVEL_ERROR, LOOP_TAG,
                       "get_framebuffer returned NULL; skipping redraw", NULL, 0u);
        return;
    }
    if (r->result == APP_REDRAW_FAILED) {
        const log_field_t fields[] = {
            log_i64("status", (int64_t)r->status),
            log_u64("consecutive_failures", r->failures),
        };
        port_log_write(l->log, LOG_LEVEL_ERROR, LOOP_TAG, "flush failed", fields, COUNT_OF(fields));
        return;
    }
    if (r->result == APP_REDRAW_ALREADY_SHOWN) {
        port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG,
                       "redraw skipped: the glass shows this frame already", NULL, 0u);
    }
    log_screen(l, r);
}

// Only on a panel with no partial mode (ADR 0019). Unlike a decision's, this
// deadline is a real future point, the panel's minimum full-refresh interval
// elapsing, so next_deadline_in_ms says how long the deferral will last.
static void redraw_deferred(void *ctx, const update_decision_t *d, uint64_t now_ms)
{
    const loop_log_t *l = ctx;
    const log_field_t fields[] = {
        log_str("reason", update_policy_reason_name(d->reason)),
        log_u64("now_ms", now_ms),
        log_u64("next_deadline_abs_ms", d->next_deadline_ms),
        log_u64("next_deadline_in_ms", d->next_deadline_ms - now_ms),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG,
                   "deferred: panel minimum full-refresh interval not elapsed", fields,
                   COUNT_OF(fields));
}

app_observer_t loop_log_observer(loop_log_t *l)
{
    const app_observer_t o = {
        .ctx = l,
        .tapped = tapped,
        .reported = reported,
        .mode_changed = mode_changed,
        .look_chosen = look_chosen,
        .paced = paced,
        .history_status = history_status,
        .link_changed = link_changed,
        .redraw_begins = redraw_begins,
        .redraw_ended = redraw_ended,
        .redraw_deferred = redraw_deferred,
    };
    return o;
}

// --- the readings ------------------------------------------------------------------

// What a sample's line says, in its order and by its short names.
static const struct {
    quantity_t quantity;
    const char *key;
} LOGGED[] = {
    {QUANTITY_CO2, "co2_ppm"},    {QUANTITY_TEMPERATURE, "t_c"},        {QUANTITY_HUMIDITY, "rh"},
    {QUANTITY_PRESSURE, "p_hpa"}, {QUANTITY_GAS_RESISTANCE, "gas_ohm"}, {QUANTITY_IAQ, "iaq"},
};

// When `slot` was read last, or failed; 0 for never.
static uint64_t taken_ms(const sensor_manager_slot_t *slot)
{
    uint64_t newest_ms = 0u;
    for (size_t q = 0u; q < (size_t)QUANTITY_COUNT; ++q) {
        const uint64_t ts_ms = slot->sample.by_quantity[q].ts_ms;
        newest_ms = (ts_ms > newest_ms) ? ts_ms : newest_ms;
    }
    return newest_ms;
}

// Whether the source's sample has a line now. On USB every minute, whatever it says, but not
// one from before the deep sleep that this boot ended: it would pass for a reading of now.
// On a battery, where a wake is seconds, each one as it comes and once.
static bool sample_due(const loop_log_t *l, size_t index, uint64_t at_ms, bool minute_over)
{
    if (l->source == POWER_SOURCE_BATTERY) {
        return at_ms > l->logged_ms[index];
    }
    return minute_over && (at_ms == 0u || at_ms >= l->booted_ms);
}

static void log_sample(const loop_log_t *l, const sensor_manager_slot_t *slot)
{
    log_field_t fields[LOG_FIELDS_MAX];
    size_t n = 0u;
    fields[n++] = log_str("state", sensor_manager_slot_state_name(slot->state));
    for (size_t v = 0u; v < COUNT_OF(LOGGED) && n < LOG_FIELDS_MAX; ++v) {
        const quantity_t q = LOGGED[v].quantity;
        if (sensor_caps_have(slot->source->caps, q)) {
            fields[n++] = value_field(LOGGED[v].key, &slot->sample.by_quantity[q]);
        }
    }
    port_log_write(l->log, LOG_LEVEL_INFO, slot->source->name, "sample", fields, n);
}

// One line per source: its own latest sample, whichever field the merge took
// from it -- so the SCD41's temperature shows beside the BME68x's even while
// the BME68x's is the one on the screen. True if there was one.
static bool log_samples(loop_log_t *l, bool minute_over)
{
    bool any = false;
    for (size_t i = 0u; i < SENSOR_MANAGER_MAX_SOURCES; ++i) {
        const sensor_manager_slot_t *slot = sensor_manager_slot(l->sensors, i);
        if (slot == NULL) {
            break;
        }
        const uint64_t at_ms = taken_ms(slot);
        if (sample_due(l, i, at_ms, minute_over)) {
            log_sample(l, slot);
            l->logged_ms[i] = at_ms;
            any = true;
        }
    }
    return any;
}

static const char *source_name(const loop_log_t *l, uint8_t id)
{
    for (size_t i = 0u; i < SENSOR_MANAGER_MAX_SOURCES; ++i) {
        const sensor_manager_slot_t *slot = sensor_manager_slot(l->sensors, i);
        if (slot != NULL && slot->source->id == id) {
            return slot->source->name;
        }
    }
    return "-";
}

static loop_log_origin_t origin_of(const loop_log_t *l, const air_reading_t *reading, quantity_t q)
{
    const loop_log_origin_t o = {
        .source_id = reading->air.by_quantity[q].source_id,
        .follow = l->sensors->follows[q].how,
    };
    return o;
}

static bool same_origin(const loop_log_origin_t *a, const loop_log_origin_t *b)
{
    return a->source_id == b->source_id && a->follow == b->follow;
}

// The two numbers that are not one sensor's sample: with BSEC, the BME680's of up to five
// minutes ago, moved by the SCD41's. A line when it is `due`, each minute and with a sample, and at
// every change of whose they are or how they go on: on USB two at each reading of the BME680's.
static void log_shown(loop_log_t *l, const air_reading_t *reading, bool due)
{
    const loop_log_origin_t t = origin_of(l, reading, QUANTITY_TEMPERATURE);
    const loop_log_origin_t rh = origin_of(l, reading, QUANTITY_HUMIDITY);
    if (!due && same_origin(&t, &l->temperature) && same_origin(&rh, &l->humidity)) {
        return;
    }
    l->temperature = t;
    l->humidity = rh;
    const log_field_t fields[] = {
        value_field("t_c", &reading->air.temperature_c),
        log_str("t_from", source_name(l, t.source_id)),
        log_str("t_follow", measurement_follow_name(t.follow)),
        value_field("rh", &reading->air.humidity_rh),
        log_str("rh_from", source_name(l, rh.source_id)),
        log_str("rh_follow", measurement_follow_name(rh.follow)),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "shown", fields, COUNT_OF(fields));
}

static void log_supply(loop_log_t *l, power_source_t source)
{
    if (source == l->source) {
        return;
    }
    const log_field_t fields[] = {
        log_str("from", power_source_name(l->source)),
        log_str("to", power_source_name(source)),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, BATTERY_TAG, "power source", fields, COUNT_OF(fields));
    l->source = source;
}

// A discharge's curve is read back from these on the card, with the battery the
// only supply and no terminal to watch it
// (docs/adr/0040-a-battery-gauge-from-the-voltage.md).
static void log_battery(const loop_log_t *l, const air_reading_t *reading)
{
    const log_field_t fields[] = {
        log_str("source", power_source_name(reading->power_source)),
        log_str("state", battery_gauge_state_name(battery_gauge_state(&l->power->gauge))),
        value_field("percent", &reading->battery_percent),
        value_field("median_mv", &reading->battery_mv),
        log_u64("burst_mv", l->burst->battery_mv),
        log_u64("refused", l->burst->refused),
        log_u64("took_us", l->burst->took_us),
    };
    port_log_write(l->log, LOG_LEVEL_INFO, BATTERY_TAG, "sample", fields, COUNT_OF(fields));
}

void loop_log_reading(loop_log_t *l, const air_reading_t *reading, uint64_t now_ms)
{
    log_supply(l, reading->power_source);
    const bool minute_over = now_ms >= l->next_sample_ms;
    if (minute_over) {
        l->next_sample_ms = now_ms + SAMPLE_INTERVAL_MS;
        log_battery(l, reading);
    }
    const bool sampled = log_samples(l, minute_over);
    log_shown(l, reading, minute_over || sampled);
}

void loop_log_first_frame(const loop_log_t *l, bool shown, uint64_t now_ms)
{
    const log_field_t fields[] = {log_u64("now_ms", now_ms), log_bool("shown", shown)};
    port_log_write(l->log, LOG_LEVEL_INFO, LOOP_TAG, "first frame over", fields, COUNT_OF(fields));
}
