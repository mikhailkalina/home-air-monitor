// SPDX-License-Identifier: Apache-2.0

#include "domain/measurement.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// air_reading_init() and every "no data yet" path rely on this: a zero-filled
// reading must read as unavailable, not as a set of valid zeroes.
_Static_assert(VAL_UNAVAILABLE == 0, "VAL_UNAVAILABLE must be the zero value");
// ...and as saying nothing about its accuracy, nor about a link.
_Static_assert(ACC_NOT_REPORTED == 0, "ACC_NOT_REPORTED must be the zero value");
_Static_assert(LINK_OFF == 0, "LINK_OFF must be the zero value");

// air_sample_t's two views of one measurement: a name's place is its quantity's.
#define SAME_PLACE(name, quantity)                                                         \
    _Static_assert(offsetof(air_sample_t, name) == (quantity) * sizeof(measurement_f32_t), \
                   #name " is not at " #quantity)
SAME_PLACE(temperature_c, QUANTITY_TEMPERATURE);
SAME_PLACE(humidity_rh, QUANTITY_HUMIDITY);
SAME_PLACE(pressure_hpa, QUANTITY_PRESSURE);
SAME_PLACE(co2_ppm, QUANTITY_CO2);
SAME_PLACE(iaq, QUANTITY_IAQ);
SAME_PLACE(voc_index, QUANTITY_VOC_INDEX);
SAME_PLACE(gas_resistance_ohm, QUANTITY_GAS_RESISTANCE);
_Static_assert(sizeof(air_sample_t) == QUANTITY_COUNT * sizeof(measurement_f32_t),
               "air_sample_t names a quantity that quantity_t does not list");

measurement_f32_t measurement_unavailable(void)
{
    measurement_f32_t m;
    memset(&m, 0, sizeof(m));
    return m;
}

measurement_f32_t measurement_ok(float value, uint64_t ts_ms, uint8_t source_id)
{
    measurement_f32_t m = measurement_unavailable();

    m.ts_ms = ts_ms;
    m.source_id = source_id;

    // A NaN or an infinity out of a driver is a fault, not a reading. The
    // value stays at the zero left by measurement_unavailable().
    if (isfinite(value)) {
        m.status = VAL_OK;
        m.value = value;
    } else {
        m.status = VAL_ERROR;
    }
    return m;
}

measurement_f32_t measurement_status(value_status_t status, uint64_t ts_ms, uint8_t source_id)
{
    measurement_f32_t m = measurement_unavailable();

    m.status = status;
    m.ts_ms = ts_ms;
    m.source_id = source_id;
    return m;
}

bool measurement_has_value(const measurement_f32_t *m)
{
    return m->status == VAL_OK || m->status == VAL_STALE;
}

bool measurement_low_accuracy(const measurement_f32_t *m)
{
    return m->accuracy == ACC_UNRELIABLE || m->accuracy == ACC_LOW;
}

bool measurement_moved(const measurement_f32_t *now, const measurement_f32_t *then, float delta)
{
    if (!measurement_has_value(now) || !measurement_has_value(then)) {
        return false;
    }
    return fabsf(now->value - then->value) > delta;
}

const char *measurement_accuracy_name(value_accuracy_t accuracy)
{
    switch (accuracy) {
        case ACC_UNRELIABLE:
            return "unreliable";
        case ACC_LOW:
            return "low";
        case ACC_MEDIUM:
            return "medium";
        case ACC_HIGH:
            return "high";
        case ACC_NOT_REPORTED:
            break;
    }
    return "-";
}

const char *measurement_follow_name(value_follow_t how)
{
    switch (how) {
        case FOLLOW_WAITS:
            return "waits";
        case FOLLOW_MEASURED:
            return "measured";
        case FOLLOW_MOVED:
            return "moved";
        case FOLLOW_NONE:
            break;
    }
    return "none";
}

const char *link_status_name(link_status_t link)
{
    switch (link) {
        case LINK_OFF:
            return "off";
        case LINK_UNKNOWN:
            return "unknown";
        case LINK_NO_WIFI:
            return "no-wifi";
        case LINK_NO_BROKER:
            return "no-broker";
        case LINK_FAILED:
            return "failed";
        case LINK_SENT:
            return "sent";
        case LINK_ONLINE:
            return "online";
    }
    return "?";
}

const char *power_source_name(power_source_t source)
{
    switch (source) {
        case POWER_SOURCE_UNKNOWN:
            return "unknown";
        case POWER_SOURCE_USB:
            return "usb";
        case POWER_SOURCE_BATTERY:
            return "battery";
    }
    return "?";
}

uint64_t measurement_age_ms(const measurement_f32_t *m, uint64_t now_ms)
{
    if (m->status == VAL_UNAVAILABLE) {
        return MEASUREMENT_AGE_UNKNOWN;  // never acquired, so ts_ms means nothing
    }
    if (now_ms < m->ts_ms) {
        // The monotonic clock restarted under us: the timestamp belongs to a
        // previous power cycle and cannot be compared against this one.
        return MEASUREMENT_AGE_UNKNOWN;
    }
    return now_ms - m->ts_ms;
}

bool measurement_is_stale(const measurement_f32_t *m, uint64_t now_ms, uint32_t max_age_ms)
{
    if (!measurement_has_value(m)) {
        return false;
    }
    if (m->status == VAL_STALE) {
        return true;  // already aged out; nothing makes it fresh again
    }
    // MEASUREMENT_AGE_UNKNOWN exceeds every limit, so an unknown age is stale.
    return measurement_age_ms(m, now_ms) > (uint64_t)max_age_ms;
}

void measurement_apply_age(measurement_f32_t *m, uint64_t now_ms, uint32_t max_age_ms)
{
    if (measurement_is_stale(m, now_ms, max_age_ms)) {
        m->status = VAL_STALE;
    }
}

void air_reading_init(air_reading_t *r)
{
    memset(r, 0, sizeof(*r));
}
