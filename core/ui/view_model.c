// SPDX-License-Identifier: Apache-2.0

#include "ui/view_model.h"

#include <math.h>
#include <string.h>

// --- string building -------------------------------------------------------
//
// core/ has no stdio, so there is no snprintf here. These two helpers are
// the whole of it, with what writes the time below: they never write past `cap` and always leave
// `dst` terminated.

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

// Writes `value` with `decimals` digits after `sign`, half-away-from-zero.
// Out-of-range and non-finite values become a visible marker rather than
// garbage, so a bad float can never be mistaken for a reading.
static void format_fixed(char *dst, size_t cap, float value, unsigned decimals, char sign)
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

    // "0.4", not ".4": pad until there is at least one digit before the sign.
    while (n <= (size_t)decimals && n < sizeof(digits)) {
        digits[n++] = '0';
    }

    const char decimal_sign[2] = {sign, '\0'};
    size_t len = 0u;
    if (negative) {
        len = str_append(dst, cap, len, "-");
    }
    for (size_t i = n; i > 0u; --i) {
        if (decimals > 0u && i == (size_t)decimals) {
            len = str_append(dst, cap, len, decimal_sign);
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

// What a language has a word for, or a sign that is the same in all of them.
typedef struct {
    const char *sign;  // NULL: the word
    word_t word;
} term_t;

static const char *said(const term_t *term, const language_t *language)
{
    return (term->sign != NULL) ? term->sign : language->words[term->word];
}

typedef struct {
    term_t cell;  // short
    term_t full;
} name_t;

static const name_t k_names[QUANTITY_COUNT] = {
    [QUANTITY_TEMPERATURE] = {{.word = WORD_TEMPERATURE_SHORT}, {.word = WORD_TEMPERATURE}},
    [QUANTITY_HUMIDITY] = {{.word = WORD_HUMIDITY_SHORT}, {.word = WORD_HUMIDITY}},
    [QUANTITY_PRESSURE] = {{.word = WORD_PRESSURE_SHORT}, {.word = WORD_PRESSURE}},
    [QUANTITY_CO2] = {{.sign = "CO₂"}, {.sign = "CO₂"}},
    [QUANTITY_IAQ] = {{.sign = "IAQ"}, {.sign = "IAQ"}},
    [QUANTITY_GAS_RESISTANCE] = {{.word = WORD_GAS}, {.word = WORD_GAS}},
};

// What a value as it is measured becomes: `value * scale + offset`.
typedef struct {
    term_t name;
    float scale;
    float offset;
    unsigned decimals;
    float whole_from;  // no decimals from here on
} unit_t;

static const unit_t k_temperature_units[TEMPERATURE_UNIT_COUNT] = {
    [TEMPERATURE_CELSIUS] = {{.sign = "°C"}, 1.0f, 0.0f, 1u, INFINITY},
    [TEMPERATURE_FAHRENHEIT] =
        {{.sign = "°F"}, 1.8f, 32.0f, 1u, 99.95f},  // which would read "100.0"
};

// The conventional millimetre and inch of mercury, 133.322 and 3386.39 Pa.
static const unit_t k_pressure_units[PRESSURE_UNIT_COUNT] = {
    [PRESSURE_HPA] = {{.sign = "hPa"}, 1.0f, 0.0f, 0u, INFINITY},
    [PRESSURE_MMHG] = {{.word = WORD_MMHG}, 0.750062f, 0.0f, 0u, INFINITY},
    [PRESSURE_INHG] = {{.sign = "inHg"}, 0.0295300f, 0.0f, 2u, INFINITY},
    [PRESSURE_KPA] = {{.sign = "kPa"}, 0.1f, 0.0f, 1u, INFINITY},
};

static const unit_t *unit_of(quantity_t quantity, const look_t *look)
{
    static const unit_t k_ppm = {{.sign = "ppm"}, 1.0f, 0.0f, 0u, INFINITY};
    static const unit_t k_percent = {{.sign = "%"}, 1.0f, 0.0f, 0u, INFINITY};
    static const unit_t k_none = {{.sign = ""}, 1.0f, 0.0f, 0u, INFINITY};
    switch (quantity) {
        case QUANTITY_TEMPERATURE:
            return &k_temperature_units[look->chosen[LOOK_TEMPERATURE]];
        case QUANTITY_PRESSURE:
            return &k_pressure_units[look->chosen[LOOK_PRESSURE]];
        case QUANTITY_HUMIDITY:
            return &k_percent;
        case QUANTITY_CO2:
            return &k_ppm;
        case QUANTITY_IAQ:
        case QUANTITY_VOC_INDEX:
        case QUANTITY_GAS_RESISTANCE:  // which build_gas_field() scales by what it is
        case QUANTITY_COUNT:
        default:
            return &k_none;
    }
}

static void format_in(char *dst, size_t cap, float value, const unit_t *unit,
                      const language_t *language)
{
    const float converted = value * unit->scale + unit->offset;
    format_fixed(dst, cap, converted, (converted >= unit->whole_from) ? 0u : unit->decimals,
                 language->decimal_sign);
}

// Only the number is converted; status, time and source are the measurement's own.
static void build_field(vm_field_view_t *out, const measurement_f32_t *m, quantity_t quantity,
                        const unit_t *unit, const language_t *language)
{
    out->quantity = quantity;
    out->name = said(&k_names[quantity].cell, language);
    out->full_name = said(&k_names[quantity].full, language);
    out->unit = said(&unit->name, language);
    out->status = m->status;
    out->mark = mark_for(m);
    if (measurement_has_value(m)) {
        format_in(out->text, sizeof(out->text), m->value, unit, language);
    }
}

static void build_word(vm_field_view_t *out, air_level_t level, const language_t *language)
{
    static const word_t k_words[AIR_LEVEL_COUNT] = {
        [AIR_LEVEL_EXCELLENT] = WORD_EXCELLENT, [AIR_LEVEL_GOOD] = WORD_GOOD,
        [AIR_LEVEL_FAIR] = WORD_FAIR,           [AIR_LEVEL_POOR] = WORD_POOR,
        [AIR_LEVEL_VERY_POOR] = WORD_VERY_POOR,
    };
    out->level = level;
    out->word = (level != AIR_LEVEL_UNKNOWN) ? language->words[k_words[level]] : NULL;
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

static void build_gas_field(vm_field_view_t *out, const measurement_f32_t *gas,
                            const language_t *language)
{
    measurement_f32_t scaled = *gas;
    scaled.value = gas->value / OHM_PER_KOHM;
    unit_t unit = {{.word = WORD_KILOOHM}, 1.0f, 0.0f, 1u, ONE_DECIMAL_BELOW};
    if (scaled.value >= KOHM_BELOW) {
        scaled.value /= OHM_PER_KOHM;
        unit.name.word = WORD_MEGAOHM;
    }
    build_field(out, &scaled, QUANTITY_GAS_RESISTANCE, &unit, language);
}

quantity_t view_model_own_quantity(vm_field_t field)
{
    static const quantity_t k_own[VM_FIELD_COUNT] = {
        [VM_FIELD_CO2] = QUANTITY_CO2,           [VM_FIELD_TEMPERATURE] = QUANTITY_TEMPERATURE,
        [VM_FIELD_HUMIDITY] = QUANTITY_HUMIDITY, [VM_FIELD_PRESSURE] = QUANTITY_PRESSURE,
        [VM_FIELD_IAQ] = QUANTITY_IAQ,
    };
    return k_own[field];
}

quantity_t view_model_quantity(vm_field_t field, const air_sample_t *air)
{
    if (field == VM_FIELD_IAQ && air->iaq.status == VAL_UNAVAILABLE &&
        air->gas_resistance_ohm.status != VAL_UNAVAILABLE) {
        return QUANTITY_GAS_RESISTANCE;
    }
    return view_model_own_quantity(field);
}

static air_level_t level_of(quantity_t quantity, const measurement_f32_t *m)
{
    if (quantity == QUANTITY_CO2) {
        return air_quality_co2_level(m);
    }
    return (quantity == QUANTITY_IAQ) ? air_quality_iaq_level(m) : AIR_LEVEL_UNKNOWN;
}

static void build_fields(vm_field_view_t fields[VM_FIELD_COUNT], const air_sample_t *air,
                         const look_t *look)
{
    const language_t *language = language_of(look);
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        const quantity_t quantity = view_model_quantity((vm_field_t)i, air);
        const measurement_f32_t *m = &air->by_quantity[quantity];
        if (quantity == QUANTITY_GAS_RESISTANCE) {
            build_gas_field(&fields[i], m, language);
        } else {
            build_field(&fields[i], m, quantity, unit_of(quantity, look), language);
        }
        build_word(&fields[i], level_of(quantity, m), language);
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

// --- one quantity by itself ---------------------------------------------------

static look_item_t choice_of_unit(quantity_t quantity)
{
    if (quantity == QUANTITY_TEMPERATURE) {
        return LOOK_TEMPERATURE;
    }
    return (quantity == QUANTITY_PRESSURE) ? LOOK_PRESSURE : LOOK_ITEM_COUNT;
}

vm_quantity_t view_model_describe(quantity_t quantity, const look_t *look)
{
    const language_t *language = language_of(look);
    const unit_t *unit = unit_of(quantity, look);
    return (vm_quantity_t){.name = said(&k_names[quantity].full, language),
                           .unit = said(&unit->name, language),
                           .scale = unit->scale,
                           .offset = unit->offset,
                           .chosen_by = choice_of_unit(quantity)};
}

void view_model_value_text(char *dst, size_t cap, quantity_t quantity, float value,
                           const look_t *look)
{
    format_in(dst, cap, value, unit_of(quantity, look), language_of(look));
}

void view_model_number_text(char *dst, size_t cap, float value, unsigned decimals,
                            const language_t *language)
{
    format_fixed(dst, cap, value, decimals, language->decimal_sign);
}

// --- the bar ---------------------------------------------------------------

static void build_battery(vm_battery_t *out, const air_reading_t *reading)
{
    out->on_usb = reading->power_source == POWER_SOURCE_USB;
    out->bars = reading->battery_bars;
    if (!out->on_usb && measurement_has_value(&reading->battery_percent)) {
        format_fixed(out->percent, sizeof(out->percent), reading->battery_percent.value, 0u,
                     '\0');  // a whole number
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

// Two digits, with a leading zero.
static size_t str_append_2d(char *dst, size_t cap, size_t len, uint8_t value)
{
    const char digits[3] = {(char)('0' + (int)(value / 10u % 10u)),
                            (char)('0' + (int)(value % 10u)), '\0'};
    return str_append(dst, cap, len, digits);
}

// As the language's `date` says (ui/language.h).
static size_t append_date(char *dst, size_t cap, size_t len, const civil_time_t *t,
                          const char *date)
{
    for (const char *p = date; *p != '\0'; ++p) {
        if (p[0] == p[1]) {  // DD or MM
            len = str_append_2d(dst, cap, len, (*p == 'D') ? t->day : t->month);
            ++p;
        } else {
            const char between[2] = {*p, '\0'};
            len = str_append(dst, cap, len, between);
        }
    }
    return len;
}

// Its places without its digits, for a time that is not known.
static void dash_digits(char *text)
{
    for (char *p = text; *p != '\0'; ++p) {
        if (*p >= '0' && *p <= '9') {
            *p = '-';
        }
    }
}

// "HH:MM".
static void append_time(char *dst, size_t cap, size_t len, const civil_time_t *t)
{
    len = str_append_2d(dst, cap, len, t->hour);
    len = str_append(dst, cap, len, ":");
    (void)str_append_2d(dst, cap, len, t->minute);
}

void view_model_time_text(char *dst, size_t cap, const civil_time_t *t)
{
    append_time(dst, cap, 0u, t);
}

void view_model_date_text(char *dst, size_t cap, const civil_time_t *t, const language_t *language)
{
    (void)append_date(dst, cap, 0u, t, language->date);
}

// "HH:MM", with the date before it when `measured` is on an earlier day than `now`; both
// local.
static void format_updated(char *dst, size_t cap, const civil_time_t *measured,
                           const civil_time_t *now, const language_t *language)
{
    size_t len = 0u;
    if (cap != 0u) {
        dst[0] = '\0';
    }
    const int64_t measured_day =
        civil_days_from_date(measured->year, measured->month, measured->day);
    const int64_t today = civil_days_from_date(now->year, now->month, now->day);
    if (measured_day < today) {
        len = append_date(dst, cap, len, measured, language->date);
        len = str_append(dst, cap, len, " ");
    }
    append_time(dst, cap, len, measured);
}

void view_model_local_time_text(char *dst, size_t cap, uint64_t at_wall_ms, uint64_t now_wall_ms,
                                const time_zone_t *zone, const language_t *language)
{
    const civil_time_t at = civil_time_local(at_wall_ms, zone);
    const civil_time_t now = civil_time_local(now_wall_ms, zone);
    format_updated(dst, cap, &at, &now, language);
}

void view_model_local_date_time_text(char *dst, size_t cap, uint64_t at_wall_ms,
                                     const time_zone_t *zone, const language_t *language)
{
    const civil_time_t at = civil_time_local(at_wall_ms, zone);
    const size_t len = append_date(dst, cap, 0u, &at, language->date);
    append_time(dst, cap, str_append(dst, cap, len, " "), &at);
}

// When the values were measured, `at_wall_ms`, or 0 when that is not known.
static void build_updated(view_model_t *vm, uint64_t at_wall_ms, const time_zone_t *zone,
                          const language_t *language)
{
    view_model_local_date_time_text(vm->updated_text, sizeof(vm->updated_text), at_wall_ms, zone,
                                    language);
    if (vm->signs.battery.on_usb) {
        const civil_time_t at = civil_time_local(at_wall_ms, zone);
        (void)str_append_2d(vm->updated_seconds, sizeof(vm->updated_seconds),
                            str_append(vm->updated_seconds, sizeof(vm->updated_seconds), 0u, ":"),
                            at.second);
    }
    if (at_wall_ms == 0u) {
        dash_digits(vm->updated_text);
        dash_digits(vm->updated_seconds);
    }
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

static void build_signs(vm_signs_t *signs, const air_reading_t *reading)
{
    build_battery(&signs->battery, reading);
    signs->wifi = wifi_of(reading->link, reading->wifi_rssi_dbm);
    signs->broker = broker_of(reading->link, reading->unreported);
    signs->touch = reading->touch;
    signs->card = reading->card;
    signs->usb = reading->usb;
}

void view_model_build(view_model_t *vm, const air_reading_t *reading, uint64_t now_ms,
                      const time_zone_t *zone, const look_t *look)
{
    memset(vm, 0, sizeof(*vm));
    build_fields(vm->fields, &reading->air, look);
    build_signs(&vm->signs, reading);

    const uint64_t wall_ms = reading->wall_time_ms;
    const uint64_t age_ms = youngest_age_ms(vm->fields, &reading->air, now_ms);
    const bool known = wall_ms != 0u && age_ms != MEASUREMENT_AGE_UNKNOWN && age_ms <= wall_ms;
    build_updated(vm, known ? wall_ms - age_ms : 0u, zone, language_of(look));
}
