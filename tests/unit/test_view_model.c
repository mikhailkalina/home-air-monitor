// SPDX-License-Identifier: Apache-2.0
//
// What the home screen says, checked as data rather than as pixels. The golden
// test in tests/golden covers the drawing; this covers the decisions behind it,
// above all the requirement that every value_status_t is representable and
// none of them renders as a blank.

#include <string.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "hac_test.h"
#include "ui/view_model.h"

// For the cases that are not about the clock: no reading here carries a wall
// time, so the zone is never consulted.
static const time_zone_t k_utc = {0, 0, {0u, 0u, 0u, 0}, {0u, 0u, 0u, 0}};

// The default one, for the cases that are not about the units.
static const look_t k_look = {{0u}};

// Vilnius, the device's zone, for the "updated" line (main.c).
#define VILNIUS_STANDARD_MIN 120

// 2026-10-16T11:07:30Z: 14:07:30 in Vilnius, summer time.
#define WALL_MS 1792148850000u
#define MINUTE_MS 60000u
#define HOUR_MS 3600000u

static bool text_is(const vm_field_view_t *f, const char *expected)
{
    return strcmp(f->text, expected) == 0;
}

static air_reading_t normal_reading(uint64_t ts_ms)
{
    air_reading_t r;

    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(738.0f, ts_ms, 1u);
    r.air.temperature_c = measurement_ok(23.44f, ts_ms, 2u);
    r.air.humidity_rh = measurement_ok(45.2f, ts_ms, 2u);
    r.air.pressure_hpa = measurement_ok(1012.8f, ts_ms, 2u);
    r.air.iaq = measurement_ok(84.0f, ts_ms, 2u);
    r.battery_percent = measurement_ok(87.0f, ts_ms, 3u);
    r.link = LINK_ONLINE;
    return r;
}

static void a_normal_reading_becomes_numbers_and_units(void)
{
    view_model_t vm;
    const air_reading_t r = normal_reading(1000u);

    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);

    HAC_CHECK(text_is(&vm.fields[VM_FIELD_CO2], "738"));
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_TEMPERATURE], "23.4"));
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_HUMIDITY], "45"));
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_PRESSURE], "1013"));
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_IAQ], "84"));
    HAC_CHECK(strcmp(vm.signs.battery.percent, "87") == 0);

    static const char *const k_names[VM_FIELD_COUNT][2] = {
        [VM_FIELD_CO2] = {"CO₂", "ppm"},       [VM_FIELD_TEMPERATURE] = {"Temp.", "°C"},
        [VM_FIELD_HUMIDITY] = {"Humid.", "%"}, [VM_FIELD_PRESSURE] = {"Press.", "hPa"},
        [VM_FIELD_IAQ] = {"IAQ", ""},
    };
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        HAC_CHECK(strcmp(vm.fields[i].name, k_names[i][0]) == 0);
        HAC_CHECK(strcmp(vm.fields[i].unit, k_names[i][1]) == 0);
        HAC_CHECK_EQ_INT(vm.fields[i].mark, VM_MARK_NONE);
    }
}

static void negative_and_rounded_values_format_correctly(void)
{
    view_model_t vm;
    air_reading_t r;

    air_reading_init(&r);
    r.air.temperature_c = measurement_ok(-4.25f, 0u, 2u);
    r.air.humidity_rh = measurement_ok(0.4f, 0u, 2u);
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);

    // Half away from zero, and a leading zero rather than a bare point.
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_TEMPERATURE], "-4.3"));
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_HUMIDITY], "0"));

    air_reading_init(&r);
    r.air.temperature_c = measurement_ok(0.42f, 0u, 2u);
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_TEMPERATURE], "0.4"));
}

// The requirement this file exists for: a number, or none and the status whose icon the
// screen then puts in its place (test_home_layouts.c); and the name and the unit in any case.
static void every_status_has_its_own_treatment(void)
{
    static const struct {
        value_status_t status;
        const char *text;
        vm_mark_t mark;
    } cases[VAL_STATUS_COUNT] = {
        {VAL_OK, "738", VM_MARK_NONE},       {VAL_STALE, "738", VM_MARK_STALE},
        {VAL_ERROR, "", VM_MARK_NONE},       {VAL_WARMUP, "", VM_MARK_NONE},
        {VAL_UNAVAILABLE, "", VM_MARK_NONE},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        air_reading_t r;
        air_reading_init(&r);
        r.air.co2_ppm = measurement_ok(738.0f, 0u, 1u);
        r.air.co2_ppm.status = cases[i].status;
        view_model_t vm;
        view_model_build(&vm, &r, 0u, &k_utc, &k_look);

        const vm_field_view_t *co2 = &vm.fields[VM_FIELD_CO2];
        HAC_CHECK(text_is(co2, cases[i].text));
        HAC_CHECK_EQ_INT(co2->status, cases[i].status);
        HAC_CHECK_EQ_INT(co2->mark, cases[i].mark);
        HAC_CHECK(strcmp(co2->name, "CO₂") == 0);
        HAC_CHECK(strcmp(co2->unit, "ppm") == 0);
        HAC_CHECK((co2->word != NULL) == (cases[i].text[0] != '\0'));  // no word without a number
    }
}

// The word of CO2 and IAQ, and from which on it warns; the bands themselves are
// test_air_quality.c's.
static void a_number_has_the_word_of_its_band(void)
{
    static const struct {
        float ppm;
        float iaq;
        const char *co2_word;
        const char *iaq_word;
        bool warns;
    } cases[] = {
        {400.0f, 50.0f, "Good", "Excellent", false}, {799.0f, 100.0f, "Good", "Good", false},
        {800.0f, 150.0f, "Fair", "Fair", false},     {1200.0f, 151.0f, "Poor", "Poor", true},
        {2000.0f, 201.0f, "Poor!", "Poor!", true},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        air_reading_t r = normal_reading(0u);
        r.air.co2_ppm = measurement_ok(cases[i].ppm, 0u, 1u);
        r.air.iaq = measurement_ok(cases[i].iaq, 0u, 2u);
        view_model_t vm;
        view_model_build(&vm, &r, 0u, &k_utc, &k_look);
        HAC_CHECK(strcmp(vm.fields[VM_FIELD_CO2].word, cases[i].co2_word) == 0);
        HAC_CHECK(strcmp(vm.fields[VM_FIELD_IAQ].word, cases[i].iaq_word) == 0);
        HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_CO2].warns, cases[i].warns);
        HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].warns, cases[i].warns);
        // The quantities without limits have none.
        HAC_CHECK(vm.fields[VM_FIELD_TEMPERATURE].word == NULL);
        HAC_CHECK(vm.fields[VM_FIELD_HUMIDITY].word == NULL);
        HAC_CHECK(vm.fields[VM_FIELD_PRESSURE].word == NULL);
    }
}

// Above all no warning on no evidence.
static void without_a_number_there_is_no_word(void)
{
    air_reading_t r = normal_reading(0u);
    r.air.co2_ppm = measurement_status(VAL_ERROR, 0u, 1u);
    r.air.iaq = measurement_status(VAL_WARMUP, 0u, 2u);
    view_model_t vm;
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(vm.fields[VM_FIELD_CO2].word == NULL && !vm.fields[VM_FIELD_CO2].warns);
    HAC_CHECK(vm.fields[VM_FIELD_IAQ].word == NULL && !vm.fields[VM_FIELD_IAQ].warns);

    // A stale number keeps its word: it is the air as it was then.
    r.air.iaq = measurement_ok(128.0f, 0u, 2u);
    r.air.iaq.status = VAL_STALE;
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(strcmp(vm.fields[VM_FIELD_IAQ].word, "Fair") == 0);
}

// --- the time of the last update ---------------------------------------------------------

// A reading of two values measured `co2_age_ms` and `t_age_ms` before the
// wall time WALL_MS, which was read at monotonic `now_ms`.
static air_reading_t measured_before(uint64_t now_ms, uint64_t co2_age_ms, uint64_t t_age_ms)
{
    air_reading_t r;
    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(738.0f, now_ms - co2_age_ms, 1u);
    r.air.temperature_c = measurement_ok(22.0f, now_ms - t_age_ms, 2u);
    r.wall_time_ms = WALL_MS;
    return r;
}

// The local date and minute the freshest value was measured, rounded down -- not an
// age, and the same whether it is fresh or stale.
static void the_update_line_is_when_the_freshest_value_was_measured(void)
{
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    view_model_t vm;

    air_reading_t r = measured_before(now, 90000u, 6000u);  // 14:06:00 and 14:07:24
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 14:07") == 0);

    // Rounded down: 14:07:00 exactly, and a millisecond before it.
    r = measured_before(now, 90000u, 30000u);
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 14:07") == 0);
    r = measured_before(now, 90000u, 30001u);
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 14:06") == 0);

    // Stale: the same line, an hour back, and nothing in it says "ago".
    r = measured_before(now, 2u * HOUR_MS, HOUR_MS + 10u * MINUTE_MS);
    r.air.co2_ppm.status = VAL_STALE;
    r.air.temperature_c.status = VAL_STALE;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 12:57") == 0);
}

// The same reading drawn later says the same: the line does not move with
// the clock, so nothing has to redraw it.
static void the_update_line_does_not_change_with_time_alone(void)
{
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    view_model_t vm;
    air_reading_t r = measured_before(now, 90000u, 6000u);
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 14:07") == 0);

    r.wall_time_ms += 3u * HOUR_MS;  // the loops read both clocks together
    view_model_build(&vm, &r, now + 3u * HOUR_MS, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 14:07") == 0);
}

// The date is the measurement's own -- local, not UTC, and not today's.
static void the_date_is_of_the_day_it_was_measured_on(void)
{
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    view_model_t vm;

    // 2026-10-16T21:00:30Z is 00:00:30 on the 17th in Vilnius; a value from
    // a minute earlier is from 23:59 on the 16th.
    air_reading_t r = measured_before(now, 61000u, 61000u);
    r.wall_time_ms = 1792184430000u;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 23:59") == 0);

    // The same instant read in UTC.
    view_model_build(&vm, &r, now, &k_utc, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 20:59") == 0);

    // Across a year end, and a leap day.
    r.wall_time_ms = 1798754400000u + 30000u;  // 2027-01-01T00:00:30 in Vilnius
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "31.12 23:59") == 0);
    r.wall_time_ms = 1835474400000u + 30000u;  // 2028-03-01T00:00:30 in Vilnius
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "29.02 23:59") == 0);

    // Days back, the day and month are still all it says.
    r = measured_before(now, 3u * 24u * HOUR_MS, 3u * 24u * HOUR_MS);
    r.air.co2_ppm.status = VAL_STALE;
    r.air.temperature_c.status = VAL_STALE;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "13.10 14:07") == 0);
}

// The hour that summer time repeats or skips is shown as the zone has it.
static void the_update_line_follows_summer_time(void)
{
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    view_model_t vm;
    air_reading_t r = measured_before(now, 0u, 0u);

    r.wall_time_ms = 1792889999000u;  // 2026-10-25T00:59:59Z
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "25.10 03:59") == 0);
    r.wall_time_ms = 1792890000000u;  // 01:00:00Z: clocks go back
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "25.10 03:00") == 0);
}

// A day and a month of one digit take no place less.
static void a_date_keeps_its_zeros(void)
{
    const uint64_t now = 1000000000u;
    view_model_t vm;
    air_reading_t r = measured_before(now, 0u, 0u);
    r.wall_time_ms = 1799139900000u;  // 2027-01-05T09:05:00Z
    view_model_build(&vm, &r, now, &k_utc, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "05.01 09:05") == 0);
}

// The seconds are there on USB alone, charging or not, with a PC or without one; and the rest is
// the same with them.
static void on_usb_the_time_has_its_seconds(void)
{
    static const struct {
        power_source_t source;
        usb_link_t usb;
        uint64_t ago_ms;  // from 14:07:30
        const char *text;
        const char *seconds;
    } k_cases[] = {
        {POWER_SOURCE_BATTERY, USB_LINK_NONE, 0u, "16.10 14:07", ""},
        {POWER_SOURCE_UNKNOWN, USB_LINK_NONE, 0u, "16.10 14:07", ""},
        {POWER_SOURCE_USB, USB_LINK_NONE, 0u, "16.10 14:07", ":30"},
        {POWER_SOURCE_USB, USB_LINK_SERIAL, 0u, "16.10 14:07", ":30"},
        {POWER_SOURCE_USB, USB_LINK_DISK, 0u, "16.10 14:07", ":30"},
        {POWER_SOURCE_USB, USB_LINK_NONE, 25000u, "16.10 14:07", ":05"},
        {POWER_SOURCE_USB, USB_LINK_NONE, 30000u, "16.10 14:07", ":00"},
        {POWER_SOURCE_USB, USB_LINK_NONE, 30001u, "16.10 14:06", ":59"},
    };
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        air_reading_t r = measured_before(now, k_cases[i].ago_ms, HOUR_MS);
        r.power_source = k_cases[i].source;
        r.usb = k_cases[i].usb;
        r.battery_percent = measurement_ok(100.0f, now, 3u);
        view_model_t vm;
        view_model_build(&vm, &r, now, &vilnius, &k_look);
        hac_test_check(strcmp(vm.updated_text, k_cases[i].text) == 0, "text", k_cases[i].seconds,
                       __LINE__);
        hac_test_check(strcmp(vm.updated_seconds, k_cases[i].seconds) == 0, "seconds",
                       k_cases[i].text, __LINE__);
    }
}

// Dashes where the digits would be, in the language's own order and with its own signs.
static void a_time_that_is_not_known_keeps_its_places(void)
{
    static const struct {
        language_id_t language;
        const char *text;
    } k_cases[] = {{LANGUAGE_RUSSIAN, "--.-- --:--"},
                   {LANGUAGE_GERMAN, "--.--. --:--"},
                   {LANGUAGE_FRENCH, "--/-- --:--"},
                   {LANGUAGE_LITHUANIAN, "----- --:--"}};
    air_reading_t r;
    air_reading_init(&r);
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        look_t look = look_default();
        look.chosen[LOOK_LANGUAGE] = (uint8_t)k_cases[i].language;
        view_model_t vm;
        r.power_source = POWER_SOURCE_USB;
        const time_zone_t west = time_zone_fixed(-600);
        view_model_build(&vm, &r, 0u, &west, &look);
        HAC_CHECK(strcmp(vm.updated_text, k_cases[i].text) == 0);
        HAC_CHECK(strcmp(vm.updated_seconds, ":--") == 0);
        r.power_source = POWER_SOURCE_BATTERY;
        view_model_build(&vm, &r, 0u, &west, &look);
        HAC_CHECK(strcmp(vm.updated_text, k_cases[i].text) == 0);
        HAC_CHECK(vm.updated_seconds[0] == '\0');
    }
}

// No wall time, or nothing carrying a number: no digits.
static void without_a_time_to_give_the_line_says_so(void)
{
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    view_model_t vm;

    air_reading_t r = measured_before(now, 6000u, 6000u);
    r.wall_time_ms = 0u;  // the clock is not set
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "--.-- --:--") == 0);

    air_reading_init(&r);  // nothing has ever been read
    r.wall_time_ms = WALL_MS;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "--.-- --:--") == 0);

    r.air.co2_ppm = measurement_status(VAL_ERROR, now, 1u);  // a failure carries no number
    r.air.temperature_c = measurement_status(VAL_WARMUP, now, 2u);
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "--.-- --:--") == 0);

    // A value stamped after the wall time was read, or before the clock's
    // origin: its age is unknown, and no time is made up for it.
    r = measured_before(now, 6000u, 6000u);
    r.air.co2_ppm.ts_ms = now + 1u;
    r.air.temperature_c.ts_ms = now + 1u;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "--.-- --:--") == 0);
}

// --- the IAQ cell without BSEC ------------------------------------------------

// What the device reads with no BSEC linked: a BME68x reporting gas
// resistance, and nothing reporting IAQ.
static air_reading_t without_bsec(float gas_ohm, value_status_t gas_status)
{
    air_reading_t r = normal_reading(1000u);
    r.air.iaq = measurement_unavailable();
    if (gas_status == VAL_OK || gas_status == VAL_STALE) {
        r.air.gas_resistance_ohm = measurement_ok(gas_ohm, 1000u, 2u);
        r.air.gas_resistance_ohm.status = gas_status;
    } else {
        r.air.gas_resistance_ohm = measurement_status(gas_status, 1000u, 2u);
    }
    return r;
}

static void without_iaq_the_cell_shows_gas_resistance(void)
{
    view_model_t vm;
    const air_reading_t r = without_bsec(182000.0f, VAL_OK);
    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);

    const vm_field_view_t *cell = &vm.fields[VM_FIELD_IAQ];
    HAC_CHECK(strcmp(cell->name, "Gas") == 0);
    HAC_CHECK(strcmp(cell->unit, "kΩ") == 0);
    HAC_CHECK(text_is(cell, "182"));
    HAC_CHECK_EQ_INT(cell->status, VAL_OK);
    HAC_CHECK_EQ_INT(cell->mark, VM_MARK_NONE);
    HAC_CHECK(cell->word == NULL);  // what is good is not known of it
}

// Never more than the three digits that IAQ's place has room for.
static void gas_resistance_has_the_unit_that_keeps_it_short(void)
{
    static const struct {
        float ohm;
        const char *text;
        const char *unit;
    } cases[] = {
        {950.0f, "1.0", "kΩ"},     {8400.0f, "8.4", "kΩ"},    {9940.0f, "9.9", "kΩ"},
        {9960.0f, "10", "kΩ"},     {87000.0f, "87", "kΩ"},    {182499.0f, "182", "kΩ"},
        {182500.0f, "183", "kΩ"},  {999400.0f, "999", "kΩ"},  {999600.0f, "1.0", "MΩ"},
        {1234567.0f, "1.2", "MΩ"}, {12946860.0f, "13", "MΩ"},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        view_model_t vm;
        const air_reading_t r = without_bsec(cases[i].ohm, VAL_OK);
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        HAC_CHECK(text_is(&vm.fields[VM_FIELD_IAQ], cases[i].text));
        HAC_CHECK(strcmp(vm.fields[VM_FIELD_IAQ].unit, cases[i].unit) == 0);
    }
}

static void gas_resistance_brings_its_own_status(void)
{
    static const value_status_t k_statuses[] = {VAL_WARMUP, VAL_ERROR, VAL_STALE};
    for (size_t i = 0u; i < sizeof(k_statuses) / sizeof(k_statuses[0]); ++i) {
        view_model_t vm;
        const air_reading_t r = without_bsec(87000.0f, k_statuses[i]);
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        const vm_field_view_t *cell = &vm.fields[VM_FIELD_IAQ];
        HAC_CHECK(strcmp(cell->name, "Gas") == 0);
        HAC_CHECK(strcmp(cell->unit, "kΩ") == 0);
        HAC_CHECK_EQ_INT(cell->status, k_statuses[i]);
        HAC_CHECK(text_is(cell, (k_statuses[i] == VAL_STALE) ? "87" : ""));
    }
}

static void an_iaq_that_is_provided_keeps_the_cell(void)
{
    view_model_t vm;
    air_reading_t r = without_bsec(87000.0f, VAL_OK);

    // BSEC is there but not settled, or failing: still IAQ's cell.
    r.air.iaq = measurement_status(VAL_WARMUP, 1000u, 2u);
    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
    HAC_CHECK(strcmp(vm.fields[VM_FIELD_IAQ].name, "IAQ") == 0);
    HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].status, VAL_WARMUP);

    r.air.iaq = measurement_status(VAL_ERROR, 1000u, 2u);
    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
    HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].status, VAL_ERROR);
    HAC_CHECK(strcmp(vm.fields[VM_FIELD_IAQ].unit, "") == 0);

    r.air.iaq = measurement_ok(84.0f, 1000u, 2u);
    r.air.gas_resistance_ohm = measurement_status(VAL_ERROR, 1000u, 2u);
    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
    HAC_CHECK(text_is(&vm.fields[VM_FIELD_IAQ], "84"));
    HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].status, VAL_OK);  // the gas is not on the screen

    // Neither: the cell is IAQ's, and says it is not available.
    r.air.iaq = measurement_unavailable();
    r.air.gas_resistance_ohm = measurement_unavailable();
    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
    HAC_CHECK(strcmp(vm.fields[VM_FIELD_IAQ].name, "IAQ") == 0);
    HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].status, VAL_UNAVAILABLE);
}

static void the_update_line_follows_the_gas_in_the_cell(void)
{
    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    const uint64_t now = 1000000000u;
    view_model_t vm;
    air_reading_t r;
    air_reading_init(&r);
    r.wall_time_ms = WALL_MS;                                                // 14:07:30
    r.air.co2_ppm = measurement_ok(738.0f, now - 2u * HOUR_MS, 1u);          // 12:07:30
    r.air.gas_resistance_ohm = measurement_ok(87000.0f, now - HOUR_MS, 2u);  // 13:07:30
    r.air.co2_ppm.status = VAL_STALE;
    r.air.gas_resistance_ohm.status = VAL_STALE;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 13:07") == 0);

    r.air.iaq =
        measurement_ok(84.0f, now - 3u * HOUR_MS, 2u);  // now IAQ's cell: the gas is off screen
    r.air.iaq.status = VAL_STALE;
    view_model_build(&vm, &r, now, &vilnius, &k_look);
    HAC_CHECK(strcmp(vm.updated_text, "16.10 12:07") == 0);
}

// --- the word and the accuracy mark -----------------------------------------

// The word of a whole number, written out from the bounds rather than taken
// from air_quality.c, which is what is under test.
static const char *word_of_whole_iaq(int shown)
{
    if (shown <= AIR_QUALITY_IAQ_EXCELLENT_MAX) {
        return "Excellent";
    }
    if (shown <= AIR_QUALITY_IAQ_GOOD_MAX) {
        return "Good";
    }
    if (shown <= AIR_QUALITY_IAQ_FAIR_MAX) {
        return "Fair";
    }
    return (shown <= AIR_QUALITY_IAQ_POOR_MAX) ? "Poor" : "Poor!";
}

// The number and its word never disagree: across the whole range,
// in steps finer than the rounding, the word is that of the number shown.
static void the_word_always_matches_the_number_shown(void)
{
    for (int step = 0; step <= 6000; ++step) {
        const float iaq = (float)step * 0.05f;
        view_model_t vm;
        air_reading_t r = normal_reading(1000u);
        r.air.iaq = measurement_ok(iaq, 1000u, 2u);
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);

        int shown = 0;
        for (const char *p = vm.fields[VM_FIELD_IAQ].text; *p != '\0'; ++p) {
            shown = shown * 10 + (*p - '0');
        }
        if (strcmp(vm.fields[VM_FIELD_IAQ].word, word_of_whole_iaq(shown)) != 0) {
            HAC_CHECK(false);  // one failure, not six thousand
            return;
        }
    }
}

static void a_number_not_yet_calibrated_gets_the_question_mark(void)
{
    view_model_t vm;
    air_reading_t r = normal_reading(1000u);
    r.air.iaq.accuracy = ACC_LOW;
    view_model_build(&vm, &r, 1000u, &k_utc, &k_look);

    const vm_field_view_t *cell = &vm.fields[VM_FIELD_IAQ];
    HAC_CHECK_EQ_INT(cell->mark, VM_MARK_LOW_ACCURACY);
    HAC_CHECK_EQ_INT(cell->status, VAL_OK);  // a reading, not a weaker one
    HAC_CHECK(text_is(cell, "84"));
    HAC_CHECK(strcmp(cell->word, "Good") == 0);
}

static void a_calibrated_or_unrated_number_has_no_mark(void)
{
    const value_accuracy_t accuracies[] = {ACC_NOT_REPORTED, ACC_MEDIUM, ACC_HIGH};
    for (size_t i = 0u; i < sizeof(accuracies) / sizeof(accuracies[0]); ++i) {
        view_model_t vm;
        air_reading_t r = normal_reading(1000u);
        r.air.iaq.accuracy = accuracies[i];
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].mark, VM_MARK_NONE);
    }
}

// An old number says so, whatever its source thought of it; what is no number has no mark.
static void only_a_fresh_number_is_marked_not_calibrated(void)
{
    static const struct {
        value_status_t status;
        vm_mark_t mark;
    } cases[] = {{VAL_STALE, VM_MARK_STALE}, {VAL_WARMUP, VM_MARK_NONE}, {VAL_ERROR, VM_MARK_NONE}};
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        view_model_t vm;
        air_reading_t r = normal_reading(1000u);
        r.air.iaq.accuracy = ACC_UNRELIABLE;
        r.air.iaq.status = cases[i].status;
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        HAC_CHECK_EQ_INT(vm.fields[VM_FIELD_IAQ].mark, cases[i].mark);
    }
}

// --- the bar --------------------------------------------------------------------

static void the_bar_says_what_the_card_is_at(void)
{
    for (unsigned card = 0u; card < CARD_STATUS_COUNT; ++card) {
        air_reading_t r = normal_reading(0u);
        r.card = (card_status_t)card;
        view_model_t vm;
        view_model_build(&vm, &r, 0u, &k_utc, &k_look);
        HAC_CHECK_EQ_INT(vm.signs.card, card);
    }
}

// What each held state is in the bar (docs/adr/0031-the-network-on-the-screen.md), with the
// signal known as it was when the network was last up.
static void the_link_is_two_icons(void)
{
    static const struct {
        link_status_t link;
        vm_broker_t broker;
        vm_wifi_t wifi;
    } cases[] = {
        {LINK_OFF, VM_BROKER_NONE, VM_WIFI_UNKNOWN},
        {LINK_UNKNOWN, VM_BROKER_UNKNOWN, VM_WIFI_STRONG},
        {LINK_NO_WIFI, VM_BROKER_FAILED, VM_WIFI_LOST},
        {LINK_NO_BROKER, VM_BROKER_NONE, VM_WIFI_STRONG},
        {LINK_FAILED, VM_BROKER_FAILED, VM_WIFI_STRONG},
        {LINK_SENT, VM_BROKER_SENT, VM_WIFI_STRONG},
        {LINK_ONLINE, VM_BROKER_SENT, VM_WIFI_STRONG},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        air_reading_t r = normal_reading(1000u);
        r.link = cases[i].link;
        r.wifi_rssi_dbm = -50;
        view_model_t vm;
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        const char *name = link_status_name(cases[i].link);
        hac_test_check(vm.signs.broker == cases[i].broker, name, __FILE__, __LINE__);
        hac_test_check(vm.signs.wifi == cases[i].wifi, name, __FILE__, __LINE__);
    }
}

// Newer numbers than the last report's are news only while that one got through.
static void a_report_behind_the_numbers_has_an_icon(void)
{
    static const struct {
        link_status_t link;
        vm_broker_t broker;
    } cases[] = {
        {LINK_SENT, VM_BROKER_BEHIND},     {LINK_FAILED, VM_BROKER_FAILED},
        {LINK_NO_WIFI, VM_BROKER_FAILED},  {LINK_NO_BROKER, VM_BROKER_NONE},
        {LINK_UNKNOWN, VM_BROKER_UNKNOWN}, {LINK_OFF, VM_BROKER_NONE},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        air_reading_t r = normal_reading(1000u);
        r.link = cases[i].link;
        r.unreported = true;
        view_model_t vm;
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        hac_test_check(vm.signs.broker == cases[i].broker, link_status_name(cases[i].link),
                       __FILE__, __LINE__);
    }
}

// As they are drawn, in the units chosen: what the screen does not tell apart is the same.
static void the_same_numbers_are_those_that_read_the_same(void)
{
    const air_sample_t a = normal_reading(1000u).air;
    air_sample_t b = a;
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        b.by_quantity[q].ts_ms += 300000u;
    }
    b.temperature_c.value -= 0.01f;
    b.co2_ppm.status = VAL_STALE;
    HAC_CHECK(view_model_same_numbers(&a, &b, &k_look));

    b = a;
    b.pressure_hpa.value += 0.4f;
    look_t inches = k_look;
    inches.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    HAC_CHECK(view_model_same_numbers(&a, &b, &k_look));
    HAC_CHECK(!view_model_same_numbers(&a, &b, &inches));

    const quantity_t shown[] = {QUANTITY_CO2, QUANTITY_TEMPERATURE, QUANTITY_HUMIDITY,
                                QUANTITY_PRESSURE, QUANTITY_IAQ};
    for (size_t i = 0u; i < sizeof(shown) / sizeof(shown[0]); ++i) {
        b = a;
        b.by_quantity[shown[i]].value += 1.0f;
        HAC_CHECK(!view_model_same_numbers(&a, &b, &k_look));
        b = a;
        b.by_quantity[shown[i]].status = VAL_ERROR;  // the number is gone
        HAC_CHECK(!view_model_same_numbers(&a, &b, &k_look));
    }
}

static void wifi_has_a_level_by_its_signal(void)
{
    static const struct {
        int8_t rssi_dbm;
        vm_wifi_t wifi;
    } cases[] = {
        {0, VM_WIFI_UNKNOWN},  // never up yet
        {-30, VM_WIFI_STRONG}, {-67, VM_WIFI_STRONG}, {-68, VM_WIFI_GOOD}, {-75, VM_WIFI_GOOD},
        {-76, VM_WIFI_FAIR},   {-82, VM_WIFI_FAIR},   {-83, VM_WIFI_WEAK}, {-100, VM_WIFI_WEAK},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        air_reading_t r = normal_reading(1000u);
        r.wifi_rssi_dbm = cases[i].rssi_dbm;
        view_model_t vm;
        view_model_build(&vm, &r, 1000u, &k_utc, &k_look);
        HAC_CHECK_EQ_INT(vm.signs.wifi, cases[i].wifi);
    }
}

// The local time of day both screens write: the minute, and the date before
// it from an earlier day.
static void the_local_time_text_is_the_minute_and_a_date_from_another_day(void)
{
    const uint64_t now = 1792148862000u;  // 2026-10-16T11:07:42Z
    char text[VM_UPDATED_TEXT_MAX];
    const language_t *english = &languages[LANGUAGE_ENGLISH];
    view_model_local_time_text(text, sizeof(text), now - 30000u, now, &k_utc, english);
    HAC_CHECK(strcmp(text, "11:07") == 0);
    view_model_local_time_text(text, sizeof(text), now - 12u * 3600000u, now, &k_utc, english);
    HAC_CHECK(strcmp(text, "15.10 23:07") == 0);
    const time_zone_t vilnius = time_zone_eu(120);
    view_model_local_time_text(text, sizeof(text), now, now, &vilnius, english);
    HAC_CHECK(strcmp(text, "14:07") == 0);
    view_model_local_time_text(text, 4u, now, now, &vilnius, english);  // cut short, terminated
    HAC_CHECK(strcmp(text, "14:") == 0);
    // For what is read days later the date is always there.
    view_model_local_date_time_text(text, sizeof(text), now, &vilnius, english);
    HAC_CHECK(strcmp(text, "16.10 14:07") == 0);
    view_model_local_date_time_text(text, sizeof(text), now + 10u * 3600000u, &vilnius, english);
    HAC_CHECK(strcmp(text, "17.10 00:07") == 0);
}

// On USB a bolt and no percentage: the cell's node reads the charger's float, a full cell's
// voltage with or without one (docs/adr/0043). The bars are the reading's either way.
static void the_battery_has_a_percentage_a_bolt_or_neither(void)
{
    view_model_t vm;
    air_reading_t r = normal_reading(0u);
    r.battery_bars = 3u;
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(!vm.signs.battery.on_usb);  // a reading without a power port
    HAC_CHECK(strcmp(vm.signs.battery.percent, "87") == 0);
    HAC_CHECK_EQ_INT(vm.signs.battery.bars, 3);

    r.power_source = POWER_SOURCE_USB;
    r.battery_bars = 2u;
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(vm.signs.battery.on_usb);
    HAC_CHECK(strcmp(vm.signs.battery.percent, "") == 0);
    HAC_CHECK_EQ_INT(vm.signs.battery.bars, 2);

    r.power_source = POWER_SOURCE_BATTERY;
    r.battery_percent = measurement_ok(100.0f, 0u, 3u);
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(!vm.signs.battery.on_usb);
    HAC_CHECK(strcmp(vm.signs.battery.percent, "100") == 0);

    r.battery_percent = measurement_status(VAL_ERROR, 0u, 3u);  // the gauge silent
    r.battery_bars = 0u;
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK(!vm.signs.battery.on_usb);
    HAC_CHECK(strcmp(vm.signs.battery.percent, "") == 0);
}

static void the_bar_says_whether_touch_works(void)
{
    view_model_t vm;
    air_reading_t r = normal_reading(0u);
    for (unsigned t = 0u; t < TOUCH_STATUS_COUNT; ++t) {
        r.touch = (touch_status_t)t;
        view_model_build(&vm, &r, 0u, &k_utc, &k_look);
        HAC_CHECK_EQ_INT(vm.signs.touch, t);
    }
}

static void the_bar_says_what_the_device_is_to_a_pc(void)
{
    view_model_t vm;
    air_reading_t r = normal_reading(0u);
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK_EQ_INT(vm.signs.usb, USB_LINK_NONE);
    r.usb = USB_LINK_DISK;
    view_model_build(&vm, &r, 0u, &k_utc, &k_look);
    HAC_CHECK_EQ_INT(vm.signs.usb, USB_LINK_DISK);
}

// --- the units --------------------------------------------------------------------

static void temperature_can_be_in_fahrenheit(void)
{
    look_t look = look_default();
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    static const struct {
        float celsius;
        const char *text;
    } k_cases[] = {
        {23.44f, "74.2"},  {0.0f, "32.0"},   {-17.8f, "0.0"},  // not "-0.0"
        {-40.0f, "-40.0"}, {37.74f, "99.9"}, {37.76f, "100"},  // "100.0" would need more room
        {40.0f, "104"},    {85.0f, "185"},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        view_model_t vm;
        air_reading_t r = normal_reading(1000u);
        r.air.temperature_c.value = k_cases[i].celsius;
        view_model_build(&vm, &r, 1000u, &k_utc, &look);
        hac_test_check(text_is(&vm.fields[VM_FIELD_TEMPERATURE], k_cases[i].text), k_cases[i].text,
                       __FILE__, __LINE__);
        HAC_CHECK(strcmp(vm.fields[VM_FIELD_TEMPERATURE].unit, "°F") == 0);
        HAC_CHECK(text_is(&vm.fields[VM_FIELD_PRESSURE], "1013"));  // pressure's is its own
    }
}

static void pressure_has_four_units(void)
{
    static const struct {
        const char *unit;
        const char *at_sea_level;  // 1013.25 hPa: 760 mmHg by definition
        const char *at_1000_hpa;
        const char *on_a_mountain;  // 300 hPa, the least the BME68x measures
    } k_cases[PRESSURE_UNIT_COUNT] = {
        [PRESSURE_HPA] = {"hPa", "1013", "1000", "300"},
        [PRESSURE_MMHG] = {"mmHg", "760", "750", "225"},
        [PRESSURE_INHG] = {"inHg", "29.92", "29.53", "8.86"},
        [PRESSURE_KPA] = {"kPa", "101.3", "100.0", "30.0"},
    };
    for (unsigned unit = 0u; unit < PRESSURE_UNIT_COUNT; ++unit) {
        look_t look = look_default();
        look.chosen[LOOK_PRESSURE] = (uint8_t)unit;
        const float hpa[] = {1013.25f, 1000.0f, 300.0f};
        const char *const texts[] = {k_cases[unit].at_sea_level, k_cases[unit].at_1000_hpa,
                                     k_cases[unit].on_a_mountain};
        for (size_t i = 0u; i < sizeof(hpa) / sizeof(hpa[0]); ++i) {
            view_model_t vm;
            air_reading_t r = normal_reading(1000u);
            r.air.pressure_hpa.value = hpa[i];
            view_model_build(&vm, &r, 1000u, &k_utc, &look);
            hac_test_check(text_is(&vm.fields[VM_FIELD_PRESSURE], texts[i]), texts[i], __FILE__,
                           __LINE__);
            HAC_CHECK(strcmp(vm.fields[VM_FIELD_PRESSURE].unit, k_cases[unit].unit) == 0);
            HAC_CHECK(text_is(&vm.fields[VM_FIELD_TEMPERATURE], "23.4"));
        }
        const vm_quantity_t of = view_model_describe(QUANTITY_PRESSURE, &look);
        HAC_CHECK(strcmp(of.unit, k_cases[unit].unit) == 0);
        HAC_CHECK_EQ_INT(of.chosen_by, LOOK_PRESSURE);
    }
}

// One quantity by itself, as the sensors' pages and the histories have it: its name in full, its
// unit, and the number that the home screen would show for it.
static void a_quantity_by_itself_is_as_on_the_home_screen(void)
{
    look_t look = look_default();
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    static const struct {
        vm_field_t field;
        look_item_t chosen_by;
    } k_cases[VM_FIELD_COUNT] = {
        {VM_FIELD_CO2, LOOK_ITEM_COUNT},      {VM_FIELD_TEMPERATURE, LOOK_TEMPERATURE},
        {VM_FIELD_HUMIDITY, LOOK_ITEM_COUNT}, {VM_FIELD_PRESSURE, LOOK_PRESSURE},
        {VM_FIELD_IAQ, LOOK_ITEM_COUNT},
    };
    view_model_t vm;
    const air_reading_t r = normal_reading(1000u);
    view_model_build(&vm, &r, 1000u, &k_utc, &look);
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const quantity_t quantity = view_model_own_quantity(k_cases[i].field);
        const vm_field_view_t *shown = &vm.fields[k_cases[i].field];
        const vm_quantity_t of = view_model_describe(quantity, &look);
        const float value = r.air.by_quantity[quantity].value;
        char text[VM_TEXT_MAX];
        view_model_value_text(text, sizeof(text), quantity, value, &look);
        HAC_CHECK_EQ_INT(shown->quantity, quantity);
        HAC_CHECK(strcmp(text, shown->text) == 0);
        HAC_CHECK(strcmp(of.name, shown->full_name) == 0);
        HAC_CHECK(strcmp(of.unit, shown->unit) == 0);
        HAC_CHECK_EQ_INT(of.chosen_by, k_cases[i].chosen_by);
    }
    const vm_quantity_t degrees = view_model_describe(QUANTITY_TEMPERATURE, &look);
    HAC_CHECK_EQ_F32(100.0f * degrees.scale + degrees.offset, 212.0f, 0.001f);
}

static void a_number_and_a_time_can_be_written_alone(void)
{
    char text[VM_TEXT_MAX];
    view_model_number_text(text, sizeof(text), 29.75f, 2u, &languages[LANGUAGE_ENGLISH]);
    HAC_CHECK(strcmp(text, "29.75") == 0);
    view_model_number_text(text, sizeof(text), -2.5f, 1u, &languages[LANGUAGE_FRENCH]);
    HAC_CHECK(strcmp(text, "-2,5") == 0);
    view_model_number_text(text, sizeof(text), 1200.0f, 0u, &languages[LANGUAGE_FRENCH]);
    HAC_CHECK(strcmp(text, "1200") == 0);
    const civil_time_t t = {.year = 2026, .month = 1u, .day = 5u, .hour = 7u, .minute = 3u};
    view_model_time_text(text, sizeof(text), &t);
    HAC_CHECK(strcmp(text, "07:03") == 0);
    view_model_date_text(text, sizeof(text), &t, &languages[LANGUAGE_FRENCH]);
    HAC_CHECK(strcmp(text, "05/01") == 0);
    view_model_date_text(text, sizeof(text), &t, &languages[LANGUAGE_GERMAN]);
    HAC_CHECK(strcmp(text, "05.01.") == 0);
}

// What a reading is besides its number is the same in every unit.
static void a_unit_changes_the_number_alone(void)
{
    look_t look = look_default();
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    view_model_t vm;
    air_reading_t r = normal_reading(1000u);
    r.air.temperature_c.status = VAL_STALE;
    r.air.pressure_hpa = measurement_status(VAL_ERROR, 1000u, 2u);
    view_model_build(&vm, &r, 1000u, &k_utc, &look);
    const vm_field_view_t *t = &vm.fields[VM_FIELD_TEMPERATURE];
    HAC_CHECK_EQ_INT(t->status, VAL_STALE);
    HAC_CHECK_EQ_INT(t->mark, VM_MARK_STALE);
    HAC_CHECK(text_is(t, "74.2"));
    const vm_field_view_t *p = &vm.fields[VM_FIELD_PRESSURE];
    HAC_CHECK_EQ_INT(p->status, VAL_ERROR);
    HAC_CHECK(text_is(p, ""));
    HAC_CHECK(strcmp(p->unit, "inHg") == 0);
}

// --- the languages ------------------------------------------------------------------

// A number, a date and a word are the language's; the number behind them is not.
static void a_language_writes_its_numbers_words_and_dates(void)
{
    static const struct {
        language_id_t language;
        const char *temperature;
        const char *name;
        const char *word;
        const char *mmhg;
        const char *updated;  // of the day before
    } k_cases[] = {
        {LANGUAGE_ENGLISH, "23.4", "Temp.", "Good", "mmHg", "15.10 23:07"},
        {LANGUAGE_GERMAN, "23,4", "Temp.", "Gut", "mmHg", "15.10. 23:07"},
        {LANGUAGE_FRENCH, "23,4", "Temp.", "Bon", "mmHg", "15/10 23:07"},
        {LANGUAGE_LITHUANIAN, "23,4", "Temp.", "Gerai", "mmHg", "10-15 23:07"},
        {LANGUAGE_RUSSIAN, "23,4", "Темп.", "Хорошо", "мм", "15.10 23:07"},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        look_t look = look_default();
        look.chosen[LOOK_LANGUAGE] = (uint8_t)k_cases[i].language;
        look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;
        const uint64_t now_ms = 12u * HOUR_MS;
        air_reading_t r = normal_reading(0u);
        r.wall_time_ms = WALL_MS;
        view_model_t vm;
        view_model_build(&vm, &r, now_ms, &k_utc, &look);
        const vm_field_view_t *temperature = &vm.fields[VM_FIELD_TEMPERATURE];
        const char *id = look_option_name(LOOK_LANGUAGE, look.chosen[LOOK_LANGUAGE]);
        hac_test_check(text_is(temperature, k_cases[i].temperature), "number", id, __LINE__);
        hac_test_check(strcmp(temperature->name, k_cases[i].name) == 0, "name", id, __LINE__);
        hac_test_check(strcmp(vm.fields[VM_FIELD_CO2].word, k_cases[i].word) == 0, "word", id,
                       __LINE__);
        hac_test_check(strcmp(vm.fields[VM_FIELD_PRESSURE].unit, k_cases[i].mmhg) == 0, "unit", id,
                       __LINE__);
        hac_test_check(strcmp(vm.updated_text, k_cases[i].updated) == 0, "date", id, __LINE__);
        HAC_CHECK(text_is(&vm.fields[VM_FIELD_CO2], "738"));
        HAC_CHECK(strcmp(vm.fields[VM_FIELD_CO2].name, "CO₂") == 0);
    }
}

int main(void)
{
    HAC_RUN(a_normal_reading_becomes_numbers_and_units);
    HAC_RUN(the_battery_has_a_percentage_a_bolt_or_neither);
    HAC_RUN(the_bar_says_whether_touch_works);
    HAC_RUN(the_bar_says_what_the_device_is_to_a_pc);
    HAC_RUN(the_bar_says_what_the_card_is_at);
    HAC_RUN(the_link_is_two_icons);
    HAC_RUN(a_report_behind_the_numbers_has_an_icon);
    HAC_RUN(the_same_numbers_are_those_that_read_the_same);
    HAC_RUN(wifi_has_a_level_by_its_signal);
    HAC_RUN(negative_and_rounded_values_format_correctly);
    HAC_RUN(every_status_has_its_own_treatment);
    HAC_RUN(a_number_has_the_word_of_its_band);
    HAC_RUN(without_a_number_there_is_no_word);
    HAC_RUN(the_word_always_matches_the_number_shown);
    HAC_RUN(the_update_line_is_when_the_freshest_value_was_measured);
    HAC_RUN(the_update_line_does_not_change_with_time_alone);
    HAC_RUN(the_date_is_of_the_day_it_was_measured_on);
    HAC_RUN(a_date_keeps_its_zeros);
    HAC_RUN(on_usb_the_time_has_its_seconds);
    HAC_RUN(a_time_that_is_not_known_keeps_its_places);
    HAC_RUN(the_update_line_follows_summer_time);
    HAC_RUN(without_a_time_to_give_the_line_says_so);
    HAC_RUN(without_iaq_the_cell_shows_gas_resistance);
    HAC_RUN(gas_resistance_has_the_unit_that_keeps_it_short);
    HAC_RUN(gas_resistance_brings_its_own_status);
    HAC_RUN(an_iaq_that_is_provided_keeps_the_cell);
    HAC_RUN(the_update_line_follows_the_gas_in_the_cell);
    HAC_RUN(a_number_not_yet_calibrated_gets_the_question_mark);
    HAC_RUN(a_calibrated_or_unrated_number_has_no_mark);
    HAC_RUN(only_a_fresh_number_is_marked_not_calibrated);
    HAC_RUN(the_local_time_text_is_the_minute_and_a_date_from_another_day);
    HAC_RUN(temperature_can_be_in_fahrenheit);
    HAC_RUN(pressure_has_four_units);
    HAC_RUN(a_quantity_by_itself_is_as_on_the_home_screen);
    HAC_RUN(a_number_and_a_time_can_be_written_alone);
    HAC_RUN(a_unit_changes_the_number_alone);
    HAC_RUN(a_language_writes_its_numbers_words_and_dates);
    return hac_test_summary();
}
