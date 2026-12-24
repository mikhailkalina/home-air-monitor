// SPDX-License-Identifier: Apache-2.0

#include "app/power_policy.h"

#include <string.h>

void power_policy_init(power_policy_t *p, bool dynamic)
{
    memset(p, 0, sizeof(*p));
    p->dynamic = dynamic;
}

// --- the supply --------------------------------------------------------------------

// Whether the cell has read below its limit for long enough to be believed.
static bool cell_is_empty(power_policy_kept_t *k, float mv, uint64_t now_ms)
{
    if (mv > (float)POWER_POLICY_CRITICAL_MV) {
        k->cell_empty = false;
        return false;
    }
    if (!k->cell_empty) {
        k->cell_empty = true;
        k->cell_empty_since_ms = now_ms;
    }
    return now_ms - k->cell_empty_since_ms >= POWER_POLICY_CRITICAL_HOLD_MS;
}

static power_mode_t battery_mode(power_policy_kept_t *k, const measurement_f32_t *battery_mv,
                                 uint64_t now_ms)
{
    const power_mode_t was = (k->mode == POWER_MODE_USB) ? POWER_MODE_BATTERY : k->mode;
    if (was == POWER_MODE_CRITICAL || battery_mv->status != VAL_OK) {
        return was;
    }
    if (cell_is_empty(k, battery_mv->value, now_ms)) {
        return POWER_MODE_CRITICAL;
    }
    const uint32_t hysteresis = (was == POWER_MODE_LOW) ? POWER_POLICY_LOW_HYSTERESIS_MV : 0u;
    return (battery_mv->value <= (float)(POWER_POLICY_LOW_MV + hysteresis)) ? POWER_MODE_LOW
                                                                            : POWER_MODE_BATTERY;
}

power_mode_t power_policy_supply(power_policy_t *p, power_source_t source,
                                 const measurement_f32_t *battery_mv, uint64_t now_ms)
{
    power_policy_kept_t *k = &p->kept;
    if (source == POWER_SOURCE_BATTERY) {
        k->mode = battery_mode(k, battery_mv, now_ms);
    } else {
        k->mode = POWER_MODE_USB;
        k->cell_empty = false;
    }
    return k->mode;
}

// --- the pace ----------------------------------------------------------------------

void power_policy_measured(power_policy_t *p, const air_sample_t *sample, uint64_t now_ms)
{
    power_policy_kept_t *k = &p->kept;
    // One without a number has not moved: a sensor that gives none is not worth a
    // measurement a minute.
    if (measurement_moved(&sample->co2_ppm, &k->measured.co2_ppm, POWER_POLICY_CO2_MOVED_PPM)) {
        k->pacing = true;
        k->still = 0u;
    } else if (k->pacing && ++k->still >= POWER_POLICY_STILL_READINGS) {
        k->pacing = false;
    }
    k->measured = *sample;
    k->have_measured = true;
    k->last_ms = now_ms;
}

bool power_policy_looked(power_policy_t *p, const air_sample_t *seen, uint64_t now_ms)
{
    const air_sample_t *was = &p->kept.measured;
    p->kept.last_ms = now_ms;
    return measurement_moved(&seen->temperature_c, &was->temperature_c,
                             POWER_POLICY_LOOK_TEMPERATURE_C) ||
           measurement_moved(&seen->humidity_rh, &was->humidity_rh, POWER_POLICY_LOOK_HUMIDITY_RH);
}

// What the pace asks for after the last measurement or look, and how long after it.
static power_extra_t wanted(const power_policy_t *p, uint32_t *after_ms)
{
    const power_policy_kept_t *k = &p->kept;
    if (!k->have_measured || k->mode == POWER_MODE_USB || k->mode == POWER_MODE_CRITICAL) {
        return POWER_EXTRA_NONE;
    }
    if (k->pacing) {
        *after_ms = POWER_POLICY_PACE_MS;
        return POWER_EXTRA_MEASUREMENT;
    }
    // While the sensor warms up there is nothing to compare a look with.
    if (p->dynamic && k->mode == POWER_MODE_BATTERY &&
        measurement_has_value(&k->measured.temperature_c)) {
        *after_ms = POWER_POLICY_LOOK_MS;
        return POWER_EXTRA_LOOK;
    }
    return POWER_EXTRA_NONE;
}

power_extra_t power_policy_extra(const power_policy_t *p, uint64_t regular_ms, uint64_t *at_ms)
{
    uint32_t after_ms = 0u;
    const power_extra_t extra = wanted(p, &after_ms);
    if (extra == POWER_EXTRA_NONE || p->kept.last_ms + after_ms + after_ms / 2u > regular_ms) {
        *at_ms = POWER_POLICY_NO_DEADLINE;
        return POWER_EXTRA_NONE;
    }
    *at_ms = p->kept.last_ms + after_ms;
    return extra;
}

const char *power_mode_name(power_mode_t mode)
{
    switch (mode) {
        case POWER_MODE_USB:
            return "usb";
        case POWER_MODE_BATTERY:
            return "battery";
        case POWER_MODE_LOW:
            return "low";
        case POWER_MODE_CRITICAL:
            return "critical";
    }
    return "?";
}
