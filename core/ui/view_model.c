// SPDX-License-Identifier: Apache-2.0

#include "ui/view_model.h"

#include <math.h>
#include <string.h>

// --- string building -------------------------------------------------------
//
// core/ has no stdio, so there is no snprintf here. These two helpers are
// the whole of it, with str_append_2d() and format_updated() for the
// time below: they never write past `cap` and always leave `dst`
// terminated.

static size_t str_append(char *dst, size_t cap, size_t len, const char *src)
{
    if (cap == 0u) {
        return 0u;
    }
    while (*src != '\0' && len + 1u < cap) {
        dst[len++] = *src++;
    }
    dst[len] = '\0';
    return len;
}

// Beyond this the value is not a plausible reading, and the conversion to a
// fixed-point integer below would be undefined rather than merely wrong.
#define VM_FORMAT_MAX_SCALED 9999999.0f

// Writes `value` with `decimals` digits after the point, half-away-from-zero.
// Out-of-range and non-finite values become a visible marker rather than
// garbage, so a bad float can never be mistaken for a reading.
static void format_fixed(char *dst, size_t cap, float value, unsigned decimals)
{
    if (cap == 0u) {
        return;
    }
    dst[0] = '\0';

    if (!isfinite(value)) {
        (void)str_append(dst, cap, 0u, "?");
        return;
    }

    float scale = 1.0f;
    for (unsigned i = 0u; i < decimals; ++i) {
        scale *= 10.0f;
    }
    const float scaled = value * scale;

    if (scaled > VM_FORMAT_MAX_SCALED) {
        (void)str_append(dst, cap, 0u, "+++");
        return;
    }
    if (scaled < -VM_FORMAT_MAX_SCALED) {
        (void)str_append(dst, cap, 0u, "---");
        return;
    }

    const long rounded = lroundf(scaled);
    const bool negative = rounded < 0L;
    uint32_t magnitude = (uint32_t)(negative ? -rounded : rounded);

    char digits[12];
    size_t n = 0u;
    do {
        digits[n++] = (char)('0' + (int)(magnitude % 10u));
        magnitude /= 10u;
    } while (magnitude != 0u && n < sizeof(digits));

    // "0.4", not ".4": pad until there is at least one digit before the point.
    while (n <= (size_t)decimals && n < sizeof(digits)) {
        digits[n++] = '0';
    }

    size_t len = 0u;
    if (negative) {
        len = str_append(dst, cap, len, "-");
    }
    for (size_t i = n; i > 0u; --i) {
        if (decimals > 0u && i == (size_t)decimals) {
            len = str_append(dst, cap, len, ".");
        }
        if (len + 1u >= cap) {
            break;
        }
        dst[len++] = digits[i - 1u];
        dst[len] = '\0';
    }
}

// --- fields ----------------------------------------------------------------

static vm_mark_t mark_for(const measurement_f32_t *m)
{
    if (m->status == VAL_STALE) {
        return VM_MARK_STALE;
    }
    return (m->status == VAL_OK && measurement_low_accuracy(m)) ? VM_MARK_LOW_ACCURACY
                                                                : VM_MARK_NONE;
}

typedef struct {
    const char *cell;  // short
    const char *full;
} name_t;

static const name_t k_names[QUANTITY_COUNT] = {
    [QUANTITY_TEMPERATURE] = {"Temp.", "Temperature"},
    [QUANTITY_HUMIDITY] = {"Humid.", "Humidity"},
    [QUANTITY_PRESSURE] = {"Press.", "Pressure"},
    [QUANTITY_CO2] = {"CO₂", "CO₂"},
    [QUANTITY_IAQ] = {"IAQ", "IAQ"},
    [QUANTITY_GAS_RESISTANCE] = {"Gas", "Gas"},
};

static void build_field(vm_field_view_t *out, const measurement_f32_t *m, quantity_t quantity,
                        const char *unit, unsigned decimals)
{
    out->quantity = quantity;
    out->name = k_names[quantity].cell;
    out->full_name = k_names[quantity].full;
    out->unit = unit;
    out->status = m->status;
    out->mark = mark_for(m);
    if (measurement_has_value(m)) {
        format_fixed(out->text, sizeof(out->text), m->value, decimals);
    }
}

static void build_word(vm_field_view_t *out, air_level_t level)
{
    out->level = level;
    out->word = view_model_word(level);
    out->warns = level >= AIR_LEVEL_POOR;
}

// Gas resistance in IAQ's place (view_model.h): one decimal below ten of a unit, where a
// whole number would drop most of what is left of the signal, and MOhm from a thousand kOhm.
// Each bound follows how the value rounds: 9.94 reads "9.9" and 9.96 "10", 999.4 kOhm "999"
// and 999.6 "1.0" MOhm. Only the number is rescaled; status, time and source are the
// measurement's own.
#define OHM_PER_KOHM 1000.0f
#define ONE_DECIMAL_BELOW 9.95f
#define KOHM_BELOW 999.5f

static void build_gas_field(vm_field_view_t *out, const measurement_f32_t *gas)
{
    measurement_f32_t scaled = *gas;
    scaled.value = gas->value / OHM_PER_KOHM;
    const char *unit = "kΩ";
    if (scaled.value >= KOHM_BELOW) {
        scaled.value /= OHM_PER_KOHM;
        unit = "MΩ";
    }
    build_field(out, &scaled, QUANTITY_GAS_RESISTANCE, unit,
                (scaled.value < ONE_DECIMAL_BELOW) ? 1u : 0u);
}

// What a measurement in Celsius or in hectopascals becomes: `value * scale + offset`.
typedef struct {
    const char *name;
    float scale;
    float offset;
    unsigned decimals;
    float whole_from;  // no decimals from here on
} unit_t;

static const unit_t k_temperature_units[TEMPERATURE_UNIT_COUNT] = {
    [TEMPERATURE_CELSIUS] = {"°C", 1.0f, 0.0f, 1u, INFINITY},
    [TEMPERATURE_FAHRENHEIT] = {"°F", 1.8f, 32.0f, 1u, 99.95f},  // which would read "100.0"
};

// The conventional millimetre and inch of mercury, 133.322 and 3386.39 Pa.
static const unit_t k_pressure_units[PRESSURE_UNIT_COUNT] = {
    [PRESSURE_HPA] = {"hPa", 1.0f, 0.0f, 0u, INFINITY},
    [PRESSURE_MMHG] = {"mmHg", 0.750062f, 0.0f, 0u, INFINITY},
    [PRESSURE_INHG] = {"inHg", 0.0295300f, 0.0f, 2u, INFINITY},
    [PRESSURE_KPA] = {"kPa", 0.1f, 0.0f, 1u, INFINITY},
};

const char *view_model_temperature_unit(temperature_unit_t unit)
{
    return k_temperature_units[unit].name;
}

const char *view_model_pressure_unit(pressure_unit_t unit)
{
    return k_pressure_units[unit].name;
}

// Only the number is converted; status, time and source are the measurement's own.
static void build_field_in(vm_field_view_t *out, const measurement_f32_t *m, quantity_t quantity,
                           const unit_t *unit)
{
    measurement_f32_t converted = *m;
    converted.value = m->value * unit->scale + unit->offset;
    build_field(out, &converted, quantity, unit->name,
                (converted.value >= unit->whole_from) ? 0u : unit->decimals);
}

quantity_t view_model_quantity(vm_field_t field, const air_sample_t *air)
{
    static const quantity_t k_own[VM_FIELD_COUNT] = {
        [VM_FIELD_CO2] = QUANTITY_CO2,           [VM_FIELD_TEMPERATURE] = QUANTITY_TEMPERATURE,
        [VM_FIELD_HUMIDITY] = QUANTITY_HUMIDITY, [VM_FIELD_PRESSURE] = QUANTITY_PRESSURE,
        [VM_FIELD_IAQ] = QUANTITY_IAQ,
    };
    if (field == VM_FIELD_IAQ && air->iaq.status == VAL_UNAVAILABLE &&
        air->gas_resistance_ohm.status != VAL_UNAVAILABLE) {
        return QUANTITY_GAS_RESISTANCE;
    }
    return k_own[field];
}

static void build_fields(vm_field_view_t fields[VM_FIELD_COUNT], const air_sample_t *air,
                         const look_t *look)
{
    build_field(&fields[VM_FIELD_CO2], &air->co2_ppm, QUANTITY_CO2, "ppm", 0u);
    build_word(&fields[VM_FIELD_CO2], air_quality_co2_level(&air->co2_ppm));
    build_field_in(&fields[VM_FIELD_TEMPERATURE], &air->temperature_c, QUANTITY_TEMPERATURE,
                   &k_temperature_units[look->chosen[LOOK_TEMPERATURE]]);
    build_field(&fields[VM_FIELD_HUMIDITY], &air->humidity_rh, QUANTITY_HUMIDITY, "%", 0u);
    build_field_in(&fields[VM_FIELD_PRESSURE], &air->pressure_hpa, QUANTITY_PRESSURE,
                   &k_pressure_units[look->chosen[LOOK_PRESSURE]]);
    if (view_model_quantity(VM_FIELD_IAQ, air) == QUANTITY_GAS_RESISTANCE) {
        build_gas_field(&fields[VM_FIELD_IAQ], &air->gas_resistance_ohm);
    } else {
        build_field(&fields[VM_FIELD_IAQ], &air->iaq, QUANTITY_IAQ, "", 0u);
        build_word(&fields[VM_FIELD_IAQ], air_quality_iaq_level(&air->iaq));
    }
}

bool view_model_same_numbers(const air_sample_t *a, const air_sample_t *b, const look_t *look)
{
    vm_field_view_t of_a[VM_FIELD_COUNT];
    vm_field_view_t of_b[VM_FIELD_COUNT];
    memset(of_a, 0, sizeof(of_a));
    memset(of_b, 0, sizeof(of_b));
    build_fields(of_a, a, look);
    build_fields(of_b, b, look);
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        if (strcmp(of_a[i].text, of_b[i].text) != 0 || strcmp(of_a[i].unit, of_b[i].unit) != 0) {
            return false;
        }
    }
    return true;
}

const char *view_model_word(air_level_t level)
{
    static const char *const k_words[AIR_LEVEL_COUNT] = {
        [AIR_LEVEL_EXCELLENT] = "Excellent", [AIR_LEVEL_GOOD] = "Good",
        [AIR_LEVEL_FAIR] = "Fair",           [AIR_LEVEL_POOR] = "Poor",
        [AIR_LEVEL_VERY_POOR] = "Poor!",
    };
    return k_words[level];
}

// --- the bar ---------------------------------------------------------------

static void build_battery(vm_battery_t *out, const air_reading_t *reading)
{
    out->on_usb = reading->power_source == POWER_SOURCE_USB;
    out->bars = reading->battery_bars;
    if (!out->on_usb && measurement_has_value(&reading->battery_percent)) {
        format_fixed(out->percent, sizeof(out->percent), reading->battery_percent.value, 0u);
    }
}

static vm_wifi_t wifi_of(link_status_t link, int8_t rssi_dbm)
{
    if (link == LINK_NO_WIFI) {
        return VM_WIFI_LOST;
    }
    if (link == LINK_OFF || rssi_dbm == 0) {
        return VM_WIFI_UNKNOWN;
    }
    if (rssi_dbm >= VM_WIFI_STRONG_FROM_DBM) {
        return VM_WIFI_STRONG;
    }
    if (rssi_dbm >= VM_WIFI_GOOD_FROM_DBM) {
        return VM_WIFI_GOOD;
    }
    return (rssi_dbm >= VM_WIFI_FAIR_FROM_DBM) ? VM_WIFI_FAIR : VM_WIFI_WEAK;
}

static vm_broker_t broker_of(link_status_t link, bool unreported)
{
    switch (link) {
        case LINK_ONLINE:
        case LINK_SENT:
            return unreported ? VM_BROKER_BEHIND : VM_BROKER_SENT;
        case LINK_FAILED:
        case LINK_NO_WIFI:
            return VM_BROKER_FAILED;
        case LINK_NO_BROKER:
        case LINK_OFF:
            return VM_BROKER_NONE;
        case LINK_UNKNOWN:
            break;
    }
    return VM_BROKER_UNKNOWN;
}

// --- the time of the last update --------------------------------------------

#define VM_NO_TIME_TEXT "--:--"

// Two digits, with a leading zero.
static size_t str_append_2d(char *dst, size_t cap, size_t len, uint8_t value)
{
    const char digits[3] = {(char)('0' + (int)(value / 10u % 10u)),
                            (char)('0' + (int)(value % 10u)), '\0'};
    return str_append(dst, cap, len, digits);
}

// "DD.MM ".
static size_t append_date(char *dst, size_t cap, size_t len, const civil_time_t *t)
{
    len = str_append_2d(dst, cap, len, t->day);
    len = str_append(dst, cap, len, ".");
    len = str_append_2d(dst, cap, len, t->month);
    return str_append(dst, cap, len, " ");
}

// "HH:MM".
static void append_time(char *dst, size_t cap, size_t len, const civil_time_t *t)
{
    len = str_append_2d(dst, cap, len, t->hour);
    len = str_append(dst, cap, len, ":");
    (void)str_append_2d(dst, cap, len, t->minute);
}

// "HH:MM", or "DD.MM HH:MM" when `measured` is on an earlier day than `now`;
// both local.
static void format_updated(char *dst, size_t cap, const civil_time_t *measured,
                           const civil_time_t *now)
{
    size_t len = 0u;
    if (cap != 0u) {
        dst[0] = '\0';
    }
    const int64_t measured_day =
        civil_days_from_date(measured->year, measured->month, measured->day);
    const int64_t today = civil_days_from_date(now->year, now->month, now->day);
    if (measured_day < today) {
        len = append_date(dst, cap, len, measured);
    }
    append_time(dst, cap, len, measured);
}

void view_model_local_time_text(char *dst, size_t cap, uint64_t at_wall_ms, uint64_t now_wall_ms,
                                const time_zone_t *zone)
{
    const civil_time_t at = civil_time_local(at_wall_ms, zone);
    const civil_time_t now = civil_time_local(now_wall_ms, zone);
    format_updated(dst, cap, &at, &now);
}

void view_model_local_date_time_text(char *dst, size_t cap, uint64_t at_wall_ms,
                                     const time_zone_t *zone)
{
    const civil_time_t at = civil_time_local(at_wall_ms, zone);
    append_time(dst, cap, append_date(dst, cap, 0u, &at), &at);
}

// The age of the freshest value that a field shows a number of; MEASUREMENT_AGE_UNKNOWN
// without one.
static uint64_t youngest_age_ms(const vm_field_view_t fields[VM_FIELD_COUNT],
                                const air_sample_t *air, uint64_t now_ms)
{
    uint64_t youngest_ms = MEASUREMENT_AGE_UNKNOWN;
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        if (fields[i].text[0] == '\0') {
            continue;
        }
        const quantity_t shown = view_model_quantity((vm_field_t)i, air);
        const uint64_t age = measurement_age_ms(&air->by_quantity[shown], now_ms);
        if (age < youngest_ms) {
            youngest_ms = age;
        }
    }
    return youngest_ms;
}

// --- assembly --------------------------------------------------------------

void view_model_build(view_model_t *vm, const air_reading_t *reading, uint64_t now_ms,
                      const time_zone_t *zone, const look_t *look)
{
    memset(vm, 0, sizeof(*vm));
    build_fields(vm->fields, &reading->air, look);
    build_battery(&vm->battery, reading);
    vm->wifi = wifi_of(reading->link, reading->wifi_rssi_dbm);
    vm->broker = broker_of(reading->link, reading->unreported);
    vm->touch = reading->touch_works;
    vm->usb = reading->usb;

    const uint64_t wall_ms = reading->wall_time_ms;
    const uint64_t age_ms = youngest_age_ms(vm->fields, &reading->air, now_ms);
    if (wall_ms != 0u && age_ms != MEASUREMENT_AGE_UNKNOWN && age_ms <= wall_ms) {
        view_model_local_time_text(vm->updated_text, sizeof(vm->updated_text), wall_ms - age_ms,
                                   wall_ms, zone);
    } else {
        (void)str_append(vm->updated_text, sizeof(vm->updated_text), 0u, VM_NO_TIME_TEXT);
    }
}
