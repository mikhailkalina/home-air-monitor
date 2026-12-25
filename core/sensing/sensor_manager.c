// SPDX-License-Identifier: Apache-2.0

#include "sensing/sensor_manager.h"

#include <math.h>
#include <string.h>

#define LOG_TAG "sensor_manager"

// sensor_manager_slot_t::alike_from_ms between a new interval and the source's hearing of it.
#define NOT_YET_MS UINT64_MAX

// The most calls one slot gets in one poll: init(), start() and read() when
// each is due the moment the one before returns -- a replay source, ready as
// soon as it starts. A bound, so no source can keep a poll from returning.
#define STEPS_PER_POLL 3u

// The merge's order of preference among statuses (sensor_manager.h).
#define RANK_UNAVAILABLE 0
#define RANK_ERROR 1
#define RANK_WARMUP 2
#define RANK_STALE 3
#define RANK_OK 4

// The ends of relative humidity's scale. A sum of two sensors' numbers could
// leave it.
#define HUMIDITY_MIN_RH 0.0f
#define HUMIDITY_MAX_RH 100.0f

const char *sensor_manager_slot_state_name(sensor_slot_state_t state)
{
    switch (state) {
        case SENSOR_SLOT_UNINIT:
            return "uninit";
        case SENSOR_SLOT_IDLE:
            return "idle";
        case SENSOR_SLOT_MEASURING:
            return "measuring";
        case SENSOR_SLOT_BACKOFF:
            return "backoff";
        default:
            return "?";
    }
}

sensor_manager_config_t sensor_manager_config_default(void)
{
    const sensor_manager_config_t cfg = {
        .max_age_ms = SENSOR_MANAGER_DEFAULT_MAX_AGE_MS,
        .stall_timeout_ms = SENSOR_MANAGER_DEFAULT_STALL_TIMEOUT_MS,
        .failures_before_reinit = SENSOR_MANAGER_DEFAULT_FAILURES_BEFORE_REINIT,
        .failure_retry_ms = SENSOR_MANAGER_DEFAULT_FAILURE_RETRY_MS,
        .backoff_first_ms = SENSOR_MANAGER_DEFAULT_BACKOFF_FIRST_MS,
        .backoff_max_ms = SENSOR_MANAGER_DEFAULT_BACKOFF_MAX_MS,
        .retry_ms = SENSOR_MANAGER_DEFAULT_RETRY_MS,
        .pressure_delta_hpa = SENSOR_MANAGER_DEFAULT_PRESSURE_DELTA_HPA,
    };
    return cfg;
}

void sensor_manager_init(sensor_manager_t *m, const port_clock_t *clock, const port_log_t *log,
                         const sensor_manager_config_t *cfg)
{
    memset(m, 0, sizeof(*m));
    m->clock = clock;
    m->log = log;
    m->cfg = *cfg;
    if (m->cfg.failures_before_reinit == 0u) {
        m->cfg.failures_before_reinit = 1u;  // 0 would re-init before the first failure
    }
    if (m->cfg.retry_ms == 0u) {
        m->cfg.retry_ms = 1u;  // the floor that keeps a "not yet" from spinning
    }
}

// The index of `id`'s slot, or `count` for none.
static size_t index_of(const sensor_manager_t *m, uint8_t id)
{
    size_t i = 0u;
    while (i < m->count && m->slots[i].source->id != id) {
        ++i;
    }
    return i;
}

static const sensor_manager_slot_t *slot_by_id(const sensor_manager_t *m, uint8_t id)
{
    return sensor_manager_slot(m, index_of(m, id));
}

hal_status_t sensor_manager_add(sensor_manager_t *m, sensor_source_t *source, uint32_t interval_ms)
{
    if (source == NULL || source->id == 0u || interval_ms == 0u ||
        slot_by_id(m, source->id) != NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (m->count >= SENSOR_MANAGER_MAX_SOURCES) {
        return HAL_ERR_NO_MEM;
    }

    sensor_manager_slot_t *slot = &m->slots[m->count++];
    memset(slot, 0, sizeof(*slot));  // everything VAL_UNAVAILABLE, due at once
    slot->source = source;
    slot->interval_ms = interval_ms;
    slot->state = SENSOR_SLOT_UNINIT;
    return HAL_OK;
}

hal_status_t sensor_manager_set_priority(sensor_manager_t *m, quantity_t quantity,
                                         const uint8_t *ids, size_t count)
{
    if ((unsigned)quantity >= (unsigned)QUANTITY_COUNT || count > SENSOR_MANAGER_MAX_SOURCES ||
        (count > 0u && ids == NULL)) {
        return HAL_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < count; ++i) {
        if (ids[i] == 0u) {
            return HAL_ERR_INVALID_ARG;
        }
    }
    memset(m->priority[quantity], 0, sizeof(m->priority[quantity]));
    for (size_t i = 0u; i < count; ++i) {
        m->priority[quantity][i] = ids[i];
    }
    return HAL_OK;
}

// --- logging -----------------------------------------------------------------

static void log_slot(const sensor_manager_t *m, log_level_t level, const char *msg,
                     const sensor_manager_slot_t *slot, const log_field_t *extra,
                     size_t extra_count)
{
    log_field_t fields[LOG_FIELDS_MAX];
    size_t n = 0u;
    fields[n++] = log_str("source", slot->source->name != NULL ? slot->source->name : "?");
    fields[n++] = log_u64("id", slot->source->id);
    for (size_t i = 0u; i < extra_count && n < LOG_FIELDS_MAX; ++i) {
        fields[n++] = extra[i];
    }
    port_log_write(m->log, level, LOG_TAG, msg, fields, n);
}

// --- what the sources say ----------------------------------------------------

// How long to be patient with `slot`, where `limit_ms` is configured: that, or
// two of the source's own intervals if they are longer.
static uint32_t patience_ms(const sensor_manager_slot_t *slot, uint32_t limit_ms)
{
    const uint32_t two_intervals =
        (slot->interval_ms > UINT32_MAX / 2u) ? UINT32_MAX : 2u * slot->interval_ms;
    return (two_intervals > limit_ms) ? two_intervals : limit_ms;
}

// The source to prefer `index`-th for `quantity`, or NULL if none is named there:
// by the priority, or in the order added where there is none.
static const sensor_manager_slot_t *nth_preferred(const sensor_manager_t *m, quantity_t quantity,
                                                  size_t index)
{
    const uint8_t *ids = m->priority[quantity];
    if (ids[0] == 0u) {
        return sensor_manager_slot(m, index);
    }
    return (ids[index] != 0u) ? slot_by_id(m, ids[index]) : NULL;
}

// What `slot` last said of `quantity`, aged; VAL_UNAVAILABLE for no slot, or one
// that does not claim it.
static measurement_f32_t aged_reading(const sensor_manager_t *m, const sensor_manager_slot_t *slot,
                                      quantity_t quantity, uint64_t now)
{
    if (slot == NULL || !sensor_caps_have(slot->source->caps, quantity)) {
        return measurement_unavailable();
    }
    measurement_f32_t reading = slot->sample.by_quantity[quantity];
    measurement_apply_age(&reading, now, patience_ms(slot, m->cfg.max_age_ms));
    return reading;
}

// The source that `slot`'s number of `quantity` moves with between two of its readings: of
// those named after it that measure the quantity too, the first with a good reading, or the
// first if none has one. NULL if there is none, and for a source whose own next reading is
// always near.
static const sensor_manager_slot_t *companion(const sensor_manager_t *m,
                                              const sensor_manager_slot_t *slot,
                                              quantity_t quantity, uint64_t now)
{
    if (slot->interval_ms <= SENSOR_MANAGER_BESIDE_MS) {
        return NULL;
    }
    const sensor_manager_slot_t *first = NULL;
    bool after_it = false;
    for (size_t i = 0u; i < SENSOR_MANAGER_MAX_SOURCES; ++i) {
        const sensor_manager_slot_t *other = nth_preferred(m, quantity, i);
        if (after_it && other != NULL && sensor_caps_have(other->source->caps, quantity)) {
            if (aged_reading(m, other, quantity, now).status == VAL_OK) {
                return other;
            }
            first = (first == NULL) ? other : first;
        }
        after_it = after_it || other == slot;
    }
    return first;
}

// The companion's last reading if it is of the same moment as `slot`'s and may be compared
// with those to come, or VAL_UNAVAILABLE.
static measurement_f32_t reading_beside(const sensor_manager_t *m,
                                        const sensor_manager_slot_t *slot, quantity_t quantity,
                                        uint64_t now)
{
    const sensor_manager_slot_t *other = companion(m, slot, quantity, now);
    const measurement_f32_t reading = aged_reading(m, other, quantity, now);
    const uint64_t own_ms = slot->sample.by_quantity[quantity].ts_ms;
    const uint64_t apart_ms =
        (reading.ts_ms > own_ms) ? reading.ts_ms - own_ms : own_ms - reading.ts_ms;
    const bool beside = reading.status == VAL_OK && apart_ms <= SENSOR_MANAGER_BESIDE_MS &&
                        reading.ts_ms >= other->alike_from_ms;
    return beside ? reading : measurement_unavailable();
}

// A source has been read: for every number that has none yet, the reading that it stands
// beside -- the other source's last one before it, or else the first after it.
static void note_beside(sensor_manager_t *m, uint64_t now)
{
    for (size_t i = 0u; i < m->count; ++i) {
        for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
            measurement_f32_t *beside = &m->slots[i].beside.by_quantity[q];
            if (beside->status != VAL_OK) {
                *beside = reading_beside(m, &m->slots[i], (quantity_t)q, now);
            }
        }
    }
}

// --- the life cycle ----------------------------------------------------------

static uint64_t now_of(const sensor_manager_t *m)
{
    return m->clock->now_ms(m->clock);
}

static uint64_t backoff_ms(const sensor_manager_t *m, uint32_t attempts)
{
    uint64_t ms = m->cfg.backoff_first_ms;
    for (uint32_t i = 0u; i < attempts && ms < m->cfg.backoff_max_ms; ++i) {
        ms *= 2u;
    }
    return (ms < m->cfg.backoff_max_ms) ? ms : m->cfg.backoff_max_ms;
}

// Longer than any source takes over a measurement, by what it said of it itself.
static bool stalled(const sensor_manager_t *m, const sensor_manager_slot_t *slot, uint64_t now)
{
    const uint64_t twice_said = 2u * (uint64_t)slot->said_ms;
    const uint64_t limit =
        (twice_said > m->cfg.stall_timeout_ms) ? twice_said : m->cfg.stall_timeout_ms;
    return slot->in_cycle && now >= slot->cycle_started_ms && now - slot->cycle_started_ms >= limit;
}

static void note_failure(sensor_manager_t *m, sensor_manager_slot_t *slot, const char *step,
                         hal_status_t status, uint64_t now)
{
    slot->failures++;
    slot->failed_ms = now;
    slot->in_cycle = false;
    // Whatever read() left in its output, which a failing source need not have
    // filled in.
    sensor_sample_set_status(&slot->sample, slot->source->caps, VAL_ERROR, now, slot->source->id);
    if (!slot->failing) {
        const log_field_t extra[] = {log_str("step", step),
                                     log_str("status", hal_status_name(status))};
        log_slot(m, LOG_LEVEL_WARN, "source failed", slot, extra, sizeof(extra) / sizeof(extra[0]));
        slot->failing = true;
    }
}

static void schedule_reinit(sensor_manager_t *m, sensor_manager_slot_t *slot, uint64_t now)
{
    const uint64_t wait_ms = backoff_ms(m, slot->reinit_attempts);
    if (slot->reinit_attempts < UINT32_MAX) {
        slot->reinit_attempts++;
    }
    slot->consecutive_failures = 0u;
    slot->state = SENSOR_SLOT_BACKOFF;
    slot->due_ms = now + wait_ms;

    const log_field_t extra[] = {
        log_u64("in_ms", wait_ms),
        log_u64("attempt", slot->reinit_attempts),
    };
    log_slot(m, LOG_LEVEL_INFO, "source will be initialised again", slot, extra,
             sizeof(extra) / sizeof(extra[0]));
}

// A start() or read() that failed, or a measurement that never came: retry soon,
// or start the source over once that has happened failures_before_reinit times in
// a row.
static void fail(sensor_manager_t *m, sensor_manager_slot_t *slot, const char *step,
                 hal_status_t status, uint64_t now)
{
    note_failure(m, slot, step, status, now);
    slot->consecutive_failures++;
    if (slot->consecutive_failures >= m->cfg.failures_before_reinit) {
        schedule_reinit(m, slot, now);
        return;
    }
    // Not more often than a working one, unless that one is slow.
    slot->state = SENSOR_SLOT_IDLE;
    slot->next_start_ms =
        now + ((slot->interval_ms < m->cfg.failure_retry_ms) ? slot->interval_ms
                                                             : m->cfg.failure_retry_ms);
    slot->due_ms = slot->next_start_ms;
}

static void do_init(sensor_manager_t *m, sensor_manager_slot_t *slot)
{
    sensor_source_t *src = slot->source;
    slot->inits++;
    const hal_status_t status = src->init(src);
    const uint64_t now = now_of(m);

    if (status != HAL_OK) {
        note_failure(m, slot, "init", status, now);
        schedule_reinit(m, slot, now);
        return;
    }

    const log_field_t extra[] = {
        log_u64("inits", slot->inits),
        log_bool("after_failure", slot->failing),
    };
    log_slot(m, LOG_LEVEL_INFO, "source initialised", slot, extra,
             sizeof(extra) / sizeof(extra[0]));

    slot->ever_ready = true;
    slot->state = SENSOR_SLOT_IDLE;
    slot->due_ms = now;
    slot->next_start_ms = now;
    slot->in_cycle = false;
    slot->consecutive_failures = 0u;
    slot->ambient_sent = false;  // init() restored the sensor's own defaults
}

static void do_start(sensor_manager_t *m, sensor_manager_slot_t *slot)
{
    sensor_source_t *src = slot->source;
    if (!slot->in_cycle) {
        const uint64_t begin = now_of(m);
        slot->in_cycle = true;
        slot->cycle_started_ms = begin;
        slot->said_ms = 0u;
        if (begin >= slot->next_start_ms) {  // a regular one, not one besides
            slot->next_start_ms = begin + slot->interval_ms;
        }
    }

    const hal_status_t status = src->start(src);
    const uint64_t now = now_of(m);

    if (status == HAL_OK) {
        slot->state = SENSOR_SLOT_MEASURING;
        slot->said_ms = src->ready_in_ms(src);
        slot->due_ms = now + slot->said_ms;
    } else if (status == HAL_ERR_BUSY || status == HAL_ERR_NOT_READY) {
        if (stalled(m, slot, now)) {
            fail(m, slot, "start_stalled", HAL_ERR_TIMEOUT, now);
        } else {
            slot->due_ms = now + m->cfg.retry_ms;
        }
    } else {
        fail(m, slot, "start", status, now);
    }
}

// The quantities the source claims, as it reported them; anything else it
// filled in is dropped. A source that does not advertise CO2 cannot report one,
// however plausible.
static void accept(sensor_manager_slot_t *slot, const sensor_sample_t *sample)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        slot->sample.by_quantity[q] = sensor_caps_have(slot->source->caps, (quantity_t)q)
                                          ? sample->by_quantity[q]
                                          : measurement_unavailable();
    }
}

static void do_read(sensor_manager_t *m, sensor_manager_slot_t *slot)
{
    sensor_source_t *src = slot->source;
    sensor_sample_t sample;
    memset(&sample, 0, sizeof(sample));  // everything VAL_UNAVAILABLE

    const hal_status_t status = src->read(src, &sample);
    const uint64_t now = now_of(m);

    if (status == HAL_OK) {
        accept(slot, &sample);
        memset(&slot->beside, 0, sizeof(slot->beside));  // everything VAL_UNAVAILABLE
        note_beside(m, now);
        slot->reads++;
        slot->in_cycle = false;
        slot->consecutive_failures = 0u;
        slot->reinit_attempts = 0u;
        if (slot->failing) {
            log_slot(m, LOG_LEVEL_INFO, "source reading again", slot, NULL, 0u);
            slot->failing = false;
        }
        slot->state = SENSOR_SLOT_IDLE;
        slot->due_ms = (slot->next_start_ms > now) ? slot->next_start_ms : now;
        return;
    }
    if (status == HAL_ERR_NOT_READY) {
        if (stalled(m, slot, now)) {
            fail(m, slot, "read_stalled", HAL_ERR_TIMEOUT, now);
            return;
        }
        const uint32_t ready_in = src->ready_in_ms(src);
        slot->due_ms = now + ((ready_in > m->cfg.retry_ms) ? ready_in : m->cfg.retry_ms);
        return;
    }
    fail(m, slot, "read", status, now);
}

// The interval to a source that has not heard of it, as soon as it can listen.
static void tell_interval(sensor_manager_t *m, sensor_manager_slot_t *slot)
{
    sensor_source_t *src = slot->source;
    if (slot->interval_told || src->set_interval == NULL || slot->state == SENSOR_SLOT_MEASURING) {
        return;
    }
    const hal_status_t status = src->set_interval(src, slot->interval_ms);
    if (status == HAL_ERR_BUSY) {
        return;  // at the next poll
    }
    slot->interval_told = true;
    if (slot->alike_from_ms == NOT_YET_MS) {
        slot->alike_from_ms = now_of(m) + 1u;  // one it has just been read for is not
    }
    if (status != HAL_OK && status != HAL_ERR_UNSUPPORTED && slot->state == SENSOR_SLOT_IDLE) {
        fail(m, slot, "set_interval", status, now_of(m));
    }
}

static void run_slot(sensor_manager_t *m, sensor_manager_slot_t *slot)
{
    for (unsigned step = 0u; step < STEPS_PER_POLL; ++step) {
        tell_interval(m, slot);  // also between a reading and a start() due at once
        if (slot->due_ms > now_of(m)) {
            return;
        }
        switch (slot->state) {
            case SENSOR_SLOT_UNINIT:
            case SENSOR_SLOT_BACKOFF:
                do_init(m, slot);
                break;
            case SENSOR_SLOT_IDLE:
                do_start(m, slot);
                break;
            case SENSOR_SLOT_MEASURING:
            default:
                do_read(m, slot);
                break;
        }
    }
}

// --- the merge ---------------------------------------------------------------

static int rank_of(value_status_t status)
{
    switch (status) {
        case VAL_OK:
            return RANK_OK;
        case VAL_STALE:
            return RANK_STALE;
        case VAL_WARMUP:
            return RANK_WARMUP;
        case VAL_ERROR:
            return RANK_ERROR;
        case VAL_UNAVAILABLE:
        default:
            return RANK_UNAVAILABLE;
    }
}

// `reading` as it was last moved, if it has been since it was taken.
static void stand_where_it_was(const sensor_manager_t *m, quantity_t quantity,
                               measurement_f32_t *reading)
{
    const measurement_f32_t *moved = &m->moved.by_quantity[quantity];
    if (moved->source_id == reading->source_id && moved->ts_ms > reading->ts_ms) {
        *reading = *moved;
    }
}

// `reading`, `slot`'s good one, moved by what its companion's has changed by since
// (sensor_manager_poll()). Returns whether it was, or why not.
static measurement_follow_t move_with_companion(sensor_manager_t *m,
                                                const sensor_manager_slot_t *slot,
                                                quantity_t quantity, uint64_t now,
                                                measurement_f32_t *reading)
{
    const sensor_manager_slot_t *other = companion(m, slot, quantity, now);
    if (other == NULL) {
        return (measurement_follow_t){.how = FOLLOW_NONE};
    }
    const measurement_f32_t *then = &slot->beside.by_quantity[quantity];
    const measurement_f32_t since = aged_reading(m, other, quantity, now);
    measurement_follow_t follow = {.how = FOLLOW_WAITS, .source_id = other->source->id};
    if (since.status != VAL_OK || since.source_id != then->source_id ||
        then->ts_ms < other->alike_from_ms) {
        stand_where_it_was(m, quantity, reading);
        return follow;
    }
    if (since.ts_ms == then->ts_ms) {
        follow.how = FOLLOW_MEASURED;
        return follow;
    }
    reading->value += since.value - then->value;
    reading->ts_ms = since.ts_ms;
    if (quantity == QUANTITY_HUMIDITY) {
        reading->value = fminf(fmaxf(reading->value, HUMIDITY_MIN_RH), HUMIDITY_MAX_RH);
    }
    m->moved.by_quantity[quantity] = *reading;
    follow.how = FOLLOW_MOVED;
    return follow;
}

static measurement_f32_t merge(sensor_manager_t *m, quantity_t quantity, uint64_t now,
                               measurement_follow_t *follow)
{
    measurement_f32_t best = measurement_unavailable();
    const sensor_manager_slot_t *best_slot = NULL;
    for (size_t i = 0u; i < SENSOR_MANAGER_MAX_SOURCES; ++i) {
        const sensor_manager_slot_t *slot = nth_preferred(m, quantity, i);
        const measurement_f32_t reading = aged_reading(m, slot, quantity, now);
        if (rank_of(reading.status) > rank_of(best.status)) {  // of equals, the first
            best = reading;
            best_slot = slot;
        }
    }
    *follow = (best.status == VAL_OK) ? move_with_companion(m, best_slot, quantity, now, &best)
                                      : (measurement_follow_t){.how = FOLLOW_NONE};
    return best;
}

// --- ambient compensation (docs/adr/0018) ------------------------------------

static void hand_ambient(sensor_manager_t *m, const air_sample_t *merged)
{
    if (merged->pressure_hpa.status != VAL_OK) {
        return;  // nothing trustworthy to hand over; the sources keep what they have
    }
    const float pressure = merged->pressure_hpa.value;
    const sensor_ambient_t ambient = {.pressure_hpa = merged->pressure_hpa};

    for (size_t i = 0u; i < m->count; ++i) {
        sensor_manager_slot_t *slot = &m->slots[i];
        sensor_source_t *src = slot->source;
        if (src->set_ambient == NULL ||
            (slot->state != SENSOR_SLOT_IDLE && slot->state != SENSOR_SLOT_MEASURING)) {
            continue;
        }
        if (slot->ambient_sent &&
            fabsf(pressure - slot->ambient_pressure_hpa) < m->cfg.pressure_delta_hpa) {
            continue;
        }

        const hal_status_t status = src->set_ambient(src, &ambient);
        if (status != HAL_OK && status != HAL_ERR_INVALID_ARG) {
            continue;  // busy, or the bus: asked again at the next poll
        }
        const bool first = !slot->ambient_sent;
        slot->ambient_sent = true;  // an INVALID_ARG value is not offered again either
        slot->ambient_pressure_hpa = pressure;

        const log_field_t extra[] = {
            log_f32("pressure_hpa", pressure),
            log_str("status", hal_status_name(status)),
        };
        log_slot(m, (first || status != HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_DEBUG,
                 "ambient handed over", slot, extra, sizeof(extra) / sizeof(extra[0]));
    }
}

// --- polling -----------------------------------------------------------------

uint64_t sensor_manager_poll(sensor_manager_t *m, air_sample_t *merged)
{
    for (size_t i = 0u; i < m->count; ++i) {
        run_slot(m, &m->slots[i]);
    }

    const uint64_t now = now_of(m);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        merged->by_quantity[q] = merge(m, (quantity_t)q, now, &m->follows[q]);
    }
    hand_ambient(m, merged);

    uint64_t next = SENSOR_MANAGER_NO_DEADLINE;
    for (size_t i = 0u; i < m->count; ++i) {
        if (m->slots[i].due_ms < next) {
            next = m->slots[i].due_ms;
        }
    }
    if (next != SENSOR_MANAGER_NO_DEADLINE && next < now) {
        next = now;  // something is still due: a slot used up its steps for this poll
    }
    return next;
}

// --- the pace ------------------------------------------------------------------

// `id`'s slot if its source is idle, or NULL.
static sensor_manager_slot_t *idle_slot(sensor_manager_t *m, uint8_t id)
{
    const size_t i = index_of(m, id);
    return (i < m->count && m->slots[i].state == SENSOR_SLOT_IDLE) ? &m->slots[i] : NULL;
}

bool sensor_manager_set_interval(sensor_manager_t *m, uint8_t id, uint32_t interval_ms)
{
    const size_t i = index_of(m, id);
    if (i == m->count || interval_ms == 0u) {
        return false;
    }
    sensor_manager_slot_t *slot = &m->slots[i];
    if (slot->interval_ms == interval_ms) {
        return true;
    }
    // A failing source's next start is a retry's, not its interval's.
    if (slot->consecutive_failures == 0u && slot->next_start_ms >= slot->interval_ms) {
        slot->next_start_ms = slot->next_start_ms - slot->interval_ms + interval_ms;
        if (slot->state == SENSOR_SLOT_IDLE) {
            slot->due_ms = slot->next_start_ms;
        }
    }
    slot->interval_ms = interval_ms;
    slot->interval_told = false;
    if (slot->source->set_interval != NULL) {
        slot->alike_from_ms = NOT_YET_MS;  // it may measure another way from now on
    }
    return true;
}

void sensor_manager_measure_now(sensor_manager_t *m, uint8_t id)
{
    sensor_manager_slot_t *slot = idle_slot(m, id);
    if (slot != NULL) {
        slot->due_ms = now_of(m);
    }
}

void sensor_manager_move_next(sensor_manager_t *m, uint8_t id, uint64_t at_ms)
{
    sensor_manager_slot_t *slot = idle_slot(m, id);
    if (slot != NULL) {
        slot->next_start_ms = at_ms;
        slot->due_ms = at_ms;
    }
}

hal_status_t sensor_manager_look(sensor_manager_t *m, uint8_t id, sensor_sample_t *out)
{
    const sensor_manager_slot_t *slot = idle_slot(m, id);
    if (slot == NULL || slot->failing) {
        return HAL_ERR_NOT_READY;
    }
    sensor_source_t *src = slot->source;
    return (src->look != NULL) ? src->look(src, out) : HAL_ERR_UNSUPPORTED;
}

bool sensor_manager_measuring(const sensor_manager_t *m, uint64_t now_ms, uint32_t within_ms)
{
    for (size_t i = 0u; i < m->count; ++i) {
        if (m->slots[i].state == SENSOR_SLOT_MEASURING &&
            m->slots[i].due_ms <= now_ms + within_ms) {
            return true;
        }
    }
    return false;
}

uint64_t sensor_manager_wake_ms(const sensor_manager_t *m, size_t index, uint64_t now_ms)
{
    const sensor_manager_slot_t *slot = sensor_manager_slot(m, index);
    if (slot == NULL) {
        return SENSOR_MANAGER_NO_DEADLINE;
    }
    uint64_t sensible_ms = 0u;
    if (slot->state == SENSOR_SLOT_BACKOFF) {
        sensible_ms = slot->failed_ms + slot->interval_ms;
    } else if (slot->state == SENSOR_SLOT_IDLE) {
        sensible_ms = now_ms + slot->source->ready_in_ms(slot->source);
    }
    return (sensible_ms > slot->due_ms) ? sensible_ms : slot->due_ms;
}

const sensor_manager_slot_t *sensor_manager_preferred(const sensor_manager_t *m,
                                                      quantity_t quantity)
{
    for (size_t i = 0u; i < SENSOR_MANAGER_MAX_SOURCES; ++i) {
        const sensor_manager_slot_t *slot = nth_preferred(m, quantity, i);
        if (slot != NULL && sensor_caps_have(slot->source->caps, quantity)) {
            return slot;
        }
    }
    return NULL;
}

// --- deep sleep --------------------------------------------------------------

// The first `count` sources were suspended and are to go on: with the next start(),
// at the time their next call was due anyway.
static void go_on(sensor_manager_t *m, size_t count)
{
    for (size_t i = 0u; i < count; ++i) {
        if (m->slots[i].state == SENSOR_SLOT_MEASURING) {
            m->slots[i].state = SENSOR_SLOT_IDLE;
        }
    }
}

void sensor_manager_stay_awake(sensor_manager_t *m)
{
    go_on(m, m->count);
}

static bool initialised(const sensor_manager_slot_t *slot)
{
    return slot->state == SENSOR_SLOT_IDLE || slot->state == SENSOR_SLOT_MEASURING;
}

// Its source's state into `state`: `*size` bytes of it, 0 when it is to start over.
// HAL_ERR_BUSY, or HAL_OK.
static hal_status_t suspend_slot(const sensor_manager_t *m, const sensor_manager_slot_t *slot,
                                 void *state, size_t *size)
{
    if (!initialised(slot)) {
        *size = 0u;  // init() comes first anyway, when it is due
        return HAL_OK;
    }
    const hal_status_t status = slot->source->suspend(slot->source, state, size);
    if (status == HAL_OK || status == HAL_ERR_BUSY) {
        return status;
    }
    const log_field_t extra[] = {log_str("status", hal_status_name(status))};
    log_slot(m, LOG_LEVEL_WARN, "source not suspended, starts over", slot, extra, 1u);
    *size = 0u;
    return HAL_OK;
}

hal_status_t sensor_manager_suspend(sensor_manager_t *m, sensor_manager_kept_t *out)
{
    memset(out, 0, sizeof(*out));
    size_t used = 0u;
    for (size_t i = 0u; i < m->count; ++i) {
        const sensor_manager_slot_t *slot = &m->slots[i];
        size_t size = sizeof(out->states) - used;
        if (suspend_slot(m, slot, &out->states[used], &size) == HAL_ERR_BUSY) {
            go_on(m, i);
            return HAL_ERR_BUSY;
        }
        out->slots[i].id = slot->source->id;
        out->slots[i].state_bytes = (uint16_t)size;
        out->slots[i].slot = *slot;
        out->slots[i].slot.source = NULL;
        used += size;
    }
    out->count = m->count;
    out->moved = m->moved;
    return HAL_OK;
}

void sensor_manager_power_down(sensor_manager_t *m, sensor_manager_kept_t *kept)
{
    for (size_t i = 0u; i < m->count; ++i) {
        sensor_manager_slot_t *slot = &m->slots[i];
        sensor_source_t *src = slot->source;
        if (src->power_down == NULL || !initialised(slot)) {
            continue;
        }
        const hal_status_t status = src->power_down(src);
        if (status == HAL_OK) {
            slot->state = SENSOR_SLOT_UNINIT;
            slot->due_ms = now_of(m);
            slot->in_cycle = false;
            kept->slots[i].slot = *slot;
            kept->slots[i].slot.source = NULL;
        }
        const log_field_t extra[] = {log_str("status", hal_status_name(status))};
        log_slot(m, (status == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, "source powered down",
                 slot, extra, 1u);
    }
}

// `slot` as it was before the sleep, and its source with it if it can be.
static void resume_slot(sensor_manager_t *m, sensor_manager_slot_t *slot,
                        const sensor_manager_slot_t *was, const void *state, size_t size)
{
    sensor_source_t *src = slot->source;
    *slot = *was;
    slot->source = src;
    slot->interval_told = false;  // set up afresh, it knows of none
    if (!initialised(slot)) {
        return;
    }
    const hal_status_t status = (size > 0u) ? src->resume(src, state, size) : HAL_ERR_NOT_FOUND;
    if (status == HAL_OK) {
        return;
    }
    slot->state = SENSOR_SLOT_UNINIT;
    slot->in_cycle = false;
    if (size > 0u) {
        const log_field_t extra[] = {log_str("status", hal_status_name(status))};
        log_slot(m, LOG_LEVEL_WARN, "source not resumed, starts over", slot, extra, 1u);
    }
}

void sensor_manager_resume(sensor_manager_t *m, const sensor_manager_kept_t *kept)
{
    size_t at = 0u;
    for (size_t k = 0u; k < kept->count; ++k) {
        for (size_t i = 0u; i < m->count; ++i) {
            if (m->slots[i].source->id == kept->slots[k].id) {
                resume_slot(m, &m->slots[i], &kept->slots[k].slot, &kept->states[at],
                            kept->slots[k].state_bytes);
            }
        }
        at += kept->slots[k].state_bytes;
    }
    m->moved = kept->moved;
}

const sensor_manager_slot_t *sensor_manager_slot(const sensor_manager_t *m, size_t index)
{
    return (index < m->count) ? &m->slots[index] : NULL;
}
