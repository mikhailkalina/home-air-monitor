// SPDX-License-Identifier: Apache-2.0

#include "app/duty_cycle.h"

#include <stddef.h>
#include <string.h>

void duty_cycle_init(duty_cycle_t *d, sensor_manager_t *sensors)
{
    memset(d, 0, sizeof(*d));
    d->sensors = sensors;
    power_policy_init(&d->policy);
    const sensor_manager_slot_t *co2 = sensor_manager_preferred(sensors, QUANTITY_CO2);
    d->co2_id = (co2 != NULL) ? co2->source->id : 0u;
    for (size_t i = 0u; i < sensors->count; ++i) {
        d->composed_ms[i] = sensors->slots[i].interval_ms;
    }
}

// --- the intervals -----------------------------------------------------------------

static uint32_t interval_of(const duty_cycle_t *d, size_t index, power_mode_t mode)
{
    const uint32_t composed_ms = d->composed_ms[index];
    if (mode == POWER_MODE_USB || composed_ms > DUTY_CYCLE_BATTERY_MS) {
        return composed_ms;
    }
    return DUTY_CYCLE_BATTERY_MS;
}

power_mode_t duty_cycle_supply(duty_cycle_t *d, power_source_t source,
                               const measurement_f32_t *battery_mv, uint64_t now_ms)
{
    const power_mode_t mode = power_policy_supply(&d->policy, source, battery_mv, now_ms);
    for (size_t i = 0u; i < d->sensors->count; ++i) {
        const uint8_t id = sensor_manager_slot(d->sensors, i)->source->id;
        (void)sensor_manager_set_interval(d->sensors, id, interval_of(d, i, mode));
    }
    return mode;
}

// --- one grid for all ----------------------------------------------------------------

// The slowest source beside the CO2 one, or NULL.
static const sensor_manager_slot_t *slowest_other(const duty_cycle_t *d, size_t *index)
{
    const sensor_manager_slot_t *slowest = NULL;
    for (size_t i = 0u; i < d->sensors->count; ++i) {
        const sensor_manager_slot_t *slot = sensor_manager_slot(d->sensors, i);
        if (slot->source->id != d->co2_id &&
            (slowest == NULL || slot->interval_ms > slowest->interval_ms)) {
            slowest = slot;
            *index = i;
        }
    }
    return slowest;
}

// The CO2 source's next measurement moved towards the slowest source's times: a step of
// one interval is a step of the other's or a whole number of them, or it is left alone.
static void align(duty_cycle_t *d, const sensor_manager_slot_t *co2, uint64_t now_ms)
{
    size_t index = 0u;
    const sensor_manager_slot_t *other = slowest_other(d, &index);
    if (other == NULL || co2->state != SENSOR_SLOT_IDLE || co2->failing ||
        other->state != SENSOR_SLOT_IDLE || other->failing) {
        return;
    }
    const uint32_t a = co2->interval_ms;
    const uint32_t b = other->interval_ms;
    const uint32_t step = (a < b) ? a : b;
    if (a % step != 0u || b % step != 0u) {
        return;
    }
    const uint64_t target = sensor_manager_wake_ms(d->sensors, index, now_ms);
    // From 0 to a step later, or -- past the middle -- the rest of the step sooner.
    const uint32_t later = (uint32_t)((target + a - co2->due_ms % step) % step);
    const uint32_t most = a / DUTY_CYCLE_ALIGN_SHARE;
    uint64_t at_ms = co2->due_ms;
    if (later <= step / 2u) {
        at_ms += (later < most) ? later : most;
    } else {
        at_ms -= (step - later < most) ? step - later : most;
    }
    sensor_manager_move_next(d->sensors, d->co2_id, at_ms);
}

// --- the extras ------------------------------------------------------------------------

static const sensor_manager_slot_t *co2_slot(const duty_cycle_t *d)
{
    return (d->co2_id != 0u) ? sensor_manager_preferred(d->sensors, QUANTITY_CO2) : NULL;
}

// A look, and whether it calls for a measurement. One that failed is over as well: the
// next regular measurement tells what is wrong with the sensor.
static bool look(duty_cycle_t *d, uint64_t now_ms, duty_cycle_note_t *note)
{
    note->extra = POWER_EXTRA_LOOK;
    note->status = sensor_manager_look(d->sensors, d->co2_id, &note->seen);
    if (note->status != HAL_OK) {
        memset(&note->seen, 0, sizeof(note->seen));
    }
    note->moved = power_policy_looked(&d->policy, &note->seen, now_ms);
    return note->moved;
}

// The CO2 source if an extra may be asked of it: while it measures or fails, the sensor
// manager's own schedule goes on. NULL otherwise, and on USB.
static const sensor_manager_slot_t *free_co2_slot(const duty_cycle_t *d)
{
    const sensor_manager_slot_t *co2 = co2_slot(d);
    const bool is_free = co2 != NULL && d->policy.kept.mode != POWER_MODE_USB &&
                         co2->state == SENSOR_SLOT_IDLE && !co2->in_cycle && !co2->failing;
    return is_free ? co2 : NULL;
}

// The next extra and when, or none.
static power_extra_t next_extra(const duty_cycle_t *d, uint64_t *at_ms)
{
    const sensor_manager_slot_t *co2 = free_co2_slot(d);
    *at_ms = DUTY_CYCLE_NO_DEADLINE;
    if (co2 == NULL) {
        return POWER_EXTRA_NONE;
    }
    const power_extra_t extra = power_policy_extra(&d->policy, co2->next_start_ms, at_ms);
    if (extra == POWER_EXTRA_LOOK && co2->source->look == NULL) {
        *at_ms = DUTY_CYCLE_NO_DEADLINE;
        return POWER_EXTRA_NONE;  // it has no look: not a wake's worth
    }
    return extra;
}

void duty_cycle_extras(duty_cycle_t *d, uint64_t now_ms, duty_cycle_note_t *note)
{
    memset(note, 0, sizeof(*note));
    uint64_t at_ms = 0u;
    const power_extra_t extra = next_extra(d, &at_ms);
    if (extra == POWER_EXTRA_NONE || at_ms > now_ms) {
        return;
    }
    note->extra = extra;
    if (extra == POWER_EXTRA_MEASUREMENT || look(d, now_ms, note)) {
        sensor_manager_measure_now(d->sensors, d->co2_id);
    }
}

uint64_t duty_cycle_next_ms(duty_cycle_t *d, uint64_t now_ms)
{
    const sensor_manager_slot_t *co2 = co2_slot(d);
    if (co2 != NULL && d->policy.kept.mode != POWER_MODE_USB && co2->reads != d->reads_seen) {
        d->reads_seen = co2->reads;
        power_policy_measured(&d->policy, &co2->sample, now_ms);
        align(d, co2, now_ms);
    }
    uint64_t at_ms = 0u;
    (void)next_extra(d, &at_ms);
    return at_ms;
}

// --- the wake --------------------------------------------------------------------------

// When the source of `co2` is next started, or read if it measures: the next extra
// measurement or the regular one.
static uint64_t next_co2_ms(const duty_cycle_t *d, const sensor_manager_slot_t *co2)
{
    uint64_t extra_ms = 0u;
    const bool extra = next_extra(d, &extra_ms) == POWER_EXTRA_MEASUREMENT;
    return (extra && extra_ms < co2->due_ms) ? extra_ms : co2->due_ms;
}

uint64_t duty_cycle_co2_awaited_ms(const duty_cycle_t *d, uint64_t now_ms)
{
    const sensor_manager_slot_t *co2 = co2_slot(d);
    if (co2 == NULL || co2->failing || co2->state == SENSOR_SLOT_BACKOFF ||
        measurement_age_ms(&co2->sample.co2_ppm, now_ms) <= DUTY_CYCLE_CO2_FRESH_MS) {
        return 0u;
    }
    const uint64_t at_ms = next_co2_ms(d, co2);
    if (at_ms > now_ms + DUTY_CYCLE_CO2_WAIT_MS) {
        return 0u;
    }
    return (at_ms > now_ms) ? at_ms : now_ms + 1u;  // due, and not here yet
}

uint64_t duty_cycle_wake_ms(const duty_cycle_t *d, uint64_t now_ms)
{
    if (d->policy.kept.mode == POWER_MODE_CRITICAL) {
        return DUTY_CYCLE_NO_DEADLINE;
    }
    uint64_t due[SENSOR_MANAGER_MAX_SOURCES + 1u];
    size_t count = 0u;
    for (; count < d->sensors->count; ++count) {
        due[count] = sensor_manager_wake_ms(d->sensors, count, now_ms);
    }
    (void)next_extra(d, &due[count++]);

    uint64_t first = DUTY_CYCLE_NO_DEADLINE;
    for (size_t i = 0u; i < count; ++i) {
        first = (due[i] < first) ? due[i] : first;
    }
    uint64_t wake = first;
    for (size_t i = 0u; i < count; ++i) {
        if (due[i] > wake && due[i] - first <= DUTY_CYCLE_GATHER_MS) {
            wake = due[i];
        }
    }
    return wake;
}

void duty_cycle_keep(const duty_cycle_t *d, duty_cycle_kept_t *out)
{
    out->policy = d->policy.kept;
    out->reads_seen = d->reads_seen;
}

void duty_cycle_resume(duty_cycle_t *d, const duty_cycle_kept_t *kept)
{
    d->policy.kept = kept->policy;
    d->reads_seen = kept->reads_seen;
}
