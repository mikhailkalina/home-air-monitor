// SPDX-License-Identifier: Apache-2.0

#include "ui/view_model.h"

#include <math.h>
#include <string.h>

// --- string building -------------------------------------------------------
//
// core/ has no stdio, so there is no snprintf here. These three helpers are
// the whole of it, with str_append_2d() and format_updated() for the
// "updated" line below: they never write past `cap` and always leave `dst`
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

static size_t str_append_u32(char *dst, size_t cap, size_t len, uint32_t value)
{
    char digits[10];
    size_t n = 0u;

    do {
        digits[n++] = (char)('0' + (int)(value % 10u));
        value /= 10u;
    } while (value != 0u && n < sizeof(digits));

    while (n > 0u && len + 1u < cap) {
        dst[len++] = digits[--n];
    }
    if (cap != 0u) {
        dst[len] = '\0';
    }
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

// --- per-status treatment --------------------------------------------------

vm_mark_t view_model_mark_for(value_status_t status)
{
    switch (status) {
        case VAL_OK:
            return VM_MARK_NONE;
        case VAL_STALE:
            return VM_MARK_STALE;
        case VAL_ERROR:
            return VM_MARK_ERROR;
        case VAL_WARMUP:
            return VM_MARK_WARMUP;
        case VAL_UNAVAILABLE:
            break;
    }
    return VM_MARK_UNAVAILABLE;
}

uint8_t view_model_ink_for(value_status_t status)
{
    switch (status) {
        case VAL_OK:
            return VM_INK_PRIMARY;
        case VAL_STALE:
            return VM_INK_STALE;
        case VAL_ERROR:
            return VM_INK_PRIMARY;  // an error shouts; the mark carries the alarm
        case VAL_WARMUP:
            return VM_INK_WARMUP;
        case VAL_UNAVAILABLE:
            break;
    }
    return VM_INK_UNAVAILABLE;
}

// The text shown in place of a number. Never empty: a blank field is
// indistinguishable from a rendering bug.
static const char *placeholder_for(value_status_t status)
{
    switch (status) {
        case VAL_ERROR:
            return "ERR";
        case VAL_WARMUP:
            return "warm";
        case VAL_OK:
        case VAL_STALE:
        case VAL_UNAVAILABLE:
            break;
    }
    return "n/a";
}

// --- fields ----------------------------------------------------------------

// A VAL_OK number whose source has not calibrated it (view_model.h). Any
// other status keeps its own mark.
static bool shows_low_accuracy(const measurement_f32_t *m)
{
    return m->status == VAL_OK && measurement_low_accuracy(m);
}

static void build_field(vm_field_view_t *out, const measurement_f32_t *m, const char *label,
                        const char *unit, unsigned decimals)
{
    memset(out, 0, sizeof(*out));

    out->label = label;
    out->unit = unit;
    out->status = m->status;
    out->mark = shows_low_accuracy(m) ? VM_MARK_LOW_ACCURACY : view_model_mark_for(m->status);
    out->ink = view_model_ink_for(m->status);
    out->has_value = measurement_has_value(m);

    if (out->has_value) {
        format_fixed(out->text, sizeof(out->text), m->value, decimals);
    } else {
        (void)str_append(out->text, sizeof(out->text), 0u, placeholder_for(m->status));
    }
}

// Raw gas resistance, in kOhm, for the IAQ cell (view_model.h). Only the
// number is rescaled; status, time and source are the measurement's own.
static void build_gas_field(vm_field_view_t *out, const measurement_f32_t *gas)
{
    measurement_f32_t kohm = *gas;
    kohm.value = gas->value / VM_OHM_PER_KOHM;
    const unsigned decimals = (kohm.value < VM_GAS_ONE_DECIMAL_BELOW_KOHM) ? 1u : 0u;
    // "Gas", not "Gas resistance": the label has a quarter of the panel at
    // 32px (screen_home.h), and the unit below the number says what it is.
    build_field(out, &kohm, "Gas", "kOhm", decimals);
}

// What the IAQ cell shows: IAQ wherever something provides it, else raw gas
// resistance if something provides that (view_model.h, "The IAQ cell").
static bool iaq_cell_shows_gas(const air_sample_t *air)
{
    return air->iaq.status == VAL_UNAVAILABLE && air->gas_resistance_ohm.status != VAL_UNAVAILABLE;
}

// --- CO2 band --------------------------------------------------------------

vm_level_t view_model_co2_level(const measurement_f32_t *co2)
{
    if (!measurement_has_value(co2)) {
        return VM_LEVEL_UNKNOWN;
    }
    if (co2->value < VM_CO2_GOOD_MAX_PPM) {
        return VM_LEVEL_GOOD;
    }
    if (co2->value < VM_CO2_MODERATE_MAX_PPM) {
        return VM_LEVEL_MODERATE;
    }
    if (co2->value < VM_CO2_POOR_MAX_PPM) {
        return VM_LEVEL_POOR;
    }
    return VM_LEVEL_VERY_POOR;
}

const char *view_model_level_text(vm_level_t level)
{
    switch (level) {
        case VM_LEVEL_GOOD:
            return "Good";
        case VM_LEVEL_MODERATE:
            return "Moderate";
        case VM_LEVEL_POOR:
            return "Poor";
        case VM_LEVEL_VERY_POOR:
            return "Very poor";
        case VM_LEVEL_UNKNOWN:
            break;
    }
    return "--";
}

// --- IAQ band --------------------------------------------------------------

const char *view_model_iaq_level_text(iaq_level_t level)
{
    switch (level) {
        case IAQ_LEVEL_EXCELLENT:
            return "Excellent";
        case IAQ_LEVEL_GOOD:
            return "Good";
        case IAQ_LEVEL_LIGHTLY_POLLUTED:
            return "Fair";  // Bosch's "Lightly polluted" does not fit the cell
        case IAQ_LEVEL_MODERATELY_POLLUTED:
            return "Moderate";
        case IAQ_LEVEL_POLLUTED:
            return "Poor";
        case IAQ_LEVEL_UNKNOWN:
            break;
    }
    return "";
}

// --- the link -----------------------------------------------------------------

const char *view_model_link_text(link_status_t link)
{
    switch (link) {
        case LINK_ONLINE:
            return "online";
        case LINK_NO_BROKER:
            return "no broker";
        case LINK_NO_WIFI:
            return "no Wi-Fi";
        case LINK_OFF:
        case LINK_UNKNOWN:
            break;
    }
    return "";
}

// Online is the claim the bar makes in black; the two ways of being offline
// are a weaker one.
static uint8_t link_ink(link_status_t link)
{
    return (link == LINK_ONLINE) ? VM_INK_PRIMARY : VM_INK_STALE;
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

// --- assembly --------------------------------------------------------------

static void count_status(const measurement_f32_t *m, uint8_t *errors, uint8_t *stales,
                         uint8_t *warmups, uint8_t *low_accuracy)
{
    if (shows_low_accuracy(m)) {
        (*low_accuracy)++;
    }
    switch (m->status) {
        case VAL_ERROR:
            (*errors)++;
            break;
        case VAL_STALE:
            (*stales)++;
            break;
        case VAL_WARMUP:
            (*warmups)++;
            break;
        case VAL_OK:
        case VAL_UNAVAILABLE:
            break;
    }
}

// The footer's line, worst news first: errors, warm-up, staleness, then a
// number its source has not calibrated -- named when there is one, "IAQ not
// calibrated", counted when there are several, "2 not calibrated" -- and only
// then "all sensors OK".
//
// Every one of them fits beside the widest "updated" text, "updated 01.01
// 00:04" (tests/unit/test_screen_home_layout.c). Two did not, and were
// shortened when the dated form arrived: "N readings not calibrated" and
// "Temperature not calibrated", both a few pixels too wide -- neither on
// the device yet, where only BSEC rates its IAQ
// (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md).
static void build_status_text(view_model_t *vm, const char *low_accuracy_label)
{
    char *dst = vm->status_text;
    const size_t cap = sizeof(vm->status_text);

    dst[0] = '\0';

    if (vm->error_count > 0u) {
        size_t len = str_append_u32(dst, cap, 0u, vm->error_count);
        (void)str_append(dst, cap, len,
                         (vm->error_count == 1u) ? " sensor error" : " sensor errors");
        return;
    }
    if (vm->warmup_count > 0u) {
        (void)str_append(dst, cap, 0u, "sensors warming up");
        return;
    }
    if (vm->stale_count > 0u) {
        (void)str_append(dst, cap, 0u, "data is stale");
        return;
    }
    if (vm->low_accuracy_count == 1u && low_accuracy_label != NULL) {
        const size_t len = str_append(dst, cap, 0u, low_accuracy_label);
        (void)str_append(dst, cap, len, " not calibrated");
        return;
    }
    if (vm->low_accuracy_count > 0u) {
        const size_t len = str_append_u32(dst, cap, 0u, vm->low_accuracy_count);
        (void)str_append(dst, cap, len, " not calibrated");
        return;
    }
    (void)str_append(dst, cap, 0u, "all sensors OK");
}

void view_model_build(view_model_t *vm, const air_reading_t *reading, uint64_t now_ms,
                      const time_zone_t *zone)
{
    memset(vm, 0, sizeof(*vm));
    const air_sample_t *air = &reading->air;

    build_field(&vm->fields[VM_FIELD_CO2], &air->co2_ppm, "CO2", "ppm", 0u);
    // No degree sign: the generated fonts cover printable ASCII only.
    build_field(&vm->fields[VM_FIELD_TEMPERATURE], &air->temperature_c, "Temperature", "C", 1u);
    build_field(&vm->fields[VM_FIELD_HUMIDITY], &air->humidity_rh, "Humidity", "%", 0u);
    build_field(&vm->fields[VM_FIELD_PRESSURE], &air->pressure_hpa, "Pressure", "hPa", 0u);
    const bool gas_shown = iaq_cell_shows_gas(air);
    if (gas_shown) {
        build_gas_field(&vm->fields[VM_FIELD_IAQ], &air->gas_resistance_ohm);
    } else {
        vm->iaq_level = air_quality_iaq_level(&air->iaq);
        build_field(&vm->fields[VM_FIELD_IAQ], &air->iaq, "IAQ",
                    view_model_iaq_level_text(vm->iaq_level), 0u);
    }
    build_field(&vm->battery, &reading->battery_percent, "Battery", "%", 0u);
    if (reading->power_source == POWER_SOURCE_USB) {
        vm->on_usb = true;
        vm->battery.text[0] = '\0';
        vm->battery.has_value = false;
        vm->battery.mark = VM_MARK_NONE;
        vm->battery.ink = VM_INK_PRIMARY;
        vm->battery.status = VAL_OK;
    }

    // The measurement behind each cell, so that the "updated" line and the
    // fault counts below follow the screen.
    const measurement_f32_t *shown[VM_FIELD_COUNT] = {
        [VM_FIELD_CO2] = &air->co2_ppm,
        [VM_FIELD_TEMPERATURE] = &air->temperature_c,
        [VM_FIELD_HUMIDITY] = &air->humidity_rh,
        [VM_FIELD_PRESSURE] = &air->pressure_hpa,
        [VM_FIELD_IAQ] = gas_shown ? &air->gas_resistance_ohm : &air->iaq,
    };

    vm->co2_level = view_model_co2_level(&air->co2_ppm);
    vm->co2_level_text = view_model_level_text(vm->co2_level);
    vm->co2_warning = (vm->co2_level == VM_LEVEL_POOR || vm->co2_level == VM_LEVEL_VERY_POOR);

    vm->link = reading->link;
    vm->link_text = view_model_link_text(reading->link);
    vm->link_ink = link_ink(reading->link);
    vm->link_slot = reading->link != LINK_OFF;
    vm->touch = reading->touch_works;

    // The "updated" line: when the freshest value carrying a number was
    // measured, on the wall clock the reading carries.
    uint64_t youngest_ms = MEASUREMENT_AGE_UNKNOWN;
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        if (!vm->fields[i].has_value) {
            continue;
        }
        const uint64_t age = measurement_age_ms(shown[i], now_ms);
        if (age < youngest_ms) {
            youngest_ms = age;
        }
    }

    const uint64_t wall_ms = reading->wall_time_ms;
    if (wall_ms != 0u && youngest_ms != MEASUREMENT_AGE_UNKNOWN && youngest_ms <= wall_ms) {
        vm->has_updated = true;
        view_model_local_time_text(vm->updated_text, sizeof(vm->updated_text),
                                   wall_ms - youngest_ms, wall_ms, zone);
    } else {
        vm->has_updated = false;
        (void)str_append(vm->updated_text, sizeof(vm->updated_text), 0u, VM_NO_TIME_TEXT);
    }

    // What the footer calls a reading: its label, but "Temp." for the one too
    // long to share the line with a dated "updated" text.
    static const char *const k_footer_names[VM_FIELD_COUNT] = {
        [VM_FIELD_TEMPERATURE] = "Temp.",
    };
    const char *low_accuracy_label = NULL;
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        count_status(shown[i], &vm->error_count, &vm->stale_count, &vm->warmup_count,
                     &vm->low_accuracy_count);
        if (low_accuracy_label == NULL && vm->fields[i].mark == VM_MARK_LOW_ACCURACY) {
            low_accuracy_label =
                (k_footer_names[i] != NULL) ? k_footer_names[i] : vm->fields[i].label;
        }
    }

    build_status_text(vm, low_accuracy_label);
}
