// SPDX-License-Identifier: Apache-2.0
//
// update_policy decides when the panel is redrawn, which on real hardware is
// the difference between a readable screen and a damaged one. Every case here
// runs on the fake clock, so "a day passes" and "the partial budget runs out
// over twenty redraws" cost microseconds.

#include <string.h>

#include "app/update_policy.h"
#include "fake_clock.h"
#include "hac_test.h"

// Deliberately not the ED047TC1's numbers: the point of the module is that it
// holds none of its own, so the test states its own panel.
#define TEST_MIN_FULL_INTERVAL_MS 60000u
#define TEST_MAX_PARTIALS 5u

typedef struct {
    fake_clock_t clock;
    update_policy_t policy;
} fixture_t;

// Every layout shows every quantity that has a delta; what one would leave out has its own
// cases below.
static const home_layout_t *const k_shows_all = &home_layouts[STYLE_LINES][LAYOUT_AIR];

static void evaluate(update_policy_t *p, const air_reading_t *reading, update_decision_t *out)
{
    update_policy_evaluate(p, reading, k_shows_all, out);
}

static void fixture_init(fixture_t *f, uint32_t min_full_interval_ms, uint32_t max_partials)
{
    fake_clock_init(&f->clock);

    // Every redraw at once: the one-per-cycle limit has its own cases below,
    // and the others step the clock by less than a cycle.
    update_policy_config_t cfg = update_policy_config_default();
    cfg.min_redraw_interval_ms = 0u;
    const update_policy_limits_t limits = {
        .min_full_refresh_interval_ms = min_full_interval_ms,
        .max_partial_refreshes_before_full = max_partials,
    };
    update_policy_init(&f->policy, fake_clock_port(&f->clock), &cfg, &limits);
}

static air_reading_t reading_at(fixture_t *f, float co2, float temperature, float humidity)
{
    const uint64_t now = f->clock.now_ms;
    air_reading_t r;

    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(co2, now, 1u);
    r.air.temperature_c = measurement_ok(temperature, now, 2u);
    r.air.humidity_rh = measurement_ok(humidity, now, 2u);
    return r;
}

// Draws the first frame so that later cases start from a settled baseline.
static air_reading_t prime(fixture_t *f, float co2, float temperature, float humidity)
{
    air_reading_t r = reading_at(f, co2, temperature, humidity);
    update_decision_t d;

    evaluate(&f->policy, &r, &d);
    update_policy_commit(&f->policy, &r, &d);
    return r;
}

static air_reading_t with_iaq(fixture_t *f, float iaq, value_accuracy_t accuracy)
{
    air_reading_t r = reading_at(f, 620.0f, 22.0f, 45.0f);
    r.air.iaq = measurement_ok(iaq, f->clock.now_ms, 2u);
    r.air.iaq.accuracy = accuracy;
    return r;
}

// Draws `r` as the frame on the glass.
static void draw(fixture_t *f, const air_reading_t *r)
{
    update_decision_t d;
    evaluate(&f->policy, r, &d);
    update_policy_commit(&f->policy, r, &d);
}

// The decision's reason for `r` in `layout`, the frame on the glass staying as it is.
static update_reason_t reason_for(fixture_t *f, const home_layout_t *layout, const air_reading_t *r)
{
    update_decision_t d;
    update_policy_evaluate(&f->policy, r, layout, &d);
    return d.reason;
}

static void first_frame_is_a_full_refresh(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);

    const air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    // There is no previous image for a partial refresh to build on.
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_FIRST_FRAME);
    HAC_CHECK(!d.full_forced_by_budget);
    HAC_CHECK(!d.deferred_by_min_interval);
}

static void a_crossed_threshold_triggers_a_partial_refresh(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 5000u);

    // 620 -> 680 is 60 ppm, past the 50 ppm threshold of requirements 9.1.
    const air_reading_t r = reading_at(&f, 680.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, f.clock.now_ms);
}

static void a_threshold_not_crossed_leaves_the_panel_alone(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 5000u);

    // Every quantity moves, none of them by enough: 20 ppm, 0.05 C, 0.4 %.
    air_reading_t r = reading_at(&f, 640.0f, 22.05f, 45.4f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
    // Nothing to do until something moves, and no timer either: none of them
    // is more than half its delta off.
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);

    // 40 ppm is not enough to redraw either, but it is an offset: if it holds,
    // it is due in 15 minutes, and the loop is to wake for it.
    r = reading_at(&f, 660.0f, 22.05f, 45.4f);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, f.clock.now_ms + UPDATE_POLICY_DEFAULT_SETTLE_AFTER_MS);
}

static void the_temperature_and_humidity_thresholds_apply_too(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);
    fake_clock_advance(&f.clock, 5000u);

    update_decision_t d;

    const air_reading_t warmer = reading_at(&f, 620.0f, 22.3f, 45.0f);
    evaluate(&f.policy, &warmer, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_TEMPERATURE);

    const air_reading_t damper = reading_at(&f, 620.0f, 22.0f, 46.5f);
    evaluate(&f.policy, &damper, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_HUMIDITY);
}

// Pressure has a threshold of its own (docs/adr/0027-pressure-redraw-delta.md):
// before it, the weather moved it by 5-9 hPa a day and the screen followed
// only when something else redrew. Strictly more than the delta, either way.
static void the_pressure_threshold_applies_too(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.air.pressure_hpa = measurement_ok(1006.0f, f.clock.now_ms, 2u);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    const float delta = UPDATE_POLICY_DEFAULT_PRESSURE_DELTA_HPA;
    const float pressures[] = {1006.0f + delta, 1006.0f - delta, 1006.0f + delta + 0.01f,
                               1006.0f - delta - 0.01f};
    const update_reason_t want[] = {UPDATE_REASON_NONE, UPDATE_REASON_NONE, UPDATE_REASON_PRESSURE,
                                    UPDATE_REASON_PRESSURE};
    for (size_t i = 0u; i < 4u; ++i) {
        r = reading_at(&f, 620.0f, 22.0f, 45.0f);
        r.air.pressure_hpa = measurement_ok(pressures[i], f.clock.now_ms, 2u);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.reason, want[i]);
    }
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK(strcmp(update_policy_reason_name(d.reason), "pressure") == 0);
}

// Strictly more than the delta, as the others, and only between two numbers: a
// gauge that gains or loses its number is a status change.
static void the_battery_threshold_applies_too(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.battery_percent = measurement_ok(80.0f, f.clock.now_ms, 3u);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    const float delta = UPDATE_POLICY_DEFAULT_BATTERY_DELTA_PERCENT;
    const float percents[] = {80.0f + delta, 80.0f - delta, 80.0f + delta + 1.0f,
                              80.0f - delta - 1.0f};
    const update_reason_t want[] = {UPDATE_REASON_NONE, UPDATE_REASON_NONE, UPDATE_REASON_BATTERY,
                                    UPDATE_REASON_BATTERY};
    for (size_t i = 0u; i < 4u; ++i) {
        r = reading_at(&f, 620.0f, 22.0f, 45.0f);
        r.battery_percent = measurement_ok(percents[i], f.clock.now_ms, 3u);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.reason, want[i]);
    }
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK(strcmp(update_policy_reason_name(d.reason), "battery") == 0);

    // The number gone: not a delta, a status.
    r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.battery_percent = measurement_status(VAL_UNAVAILABLE, f.clock.now_ms, 3u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// On USB the bar shows a bolt, not the percentage: the source changing is a
// status change, both ways, and on USB the percentage moves nothing -- a
// charging cell would otherwise redraw a frame whose diff is empty
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md).
static void on_usb_the_battery_redraws_nothing_but_the_source_does(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.battery_percent = measurement_ok(60.0f, f.clock.now_ms, 3u);
    r.power_source = POWER_SOURCE_BATTERY;
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    r.power_source = POWER_SOURCE_USB;  // plugged in
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    // Charging: the percentage climbs past its delta, its status changes,
    // its accuracy too -- none drawn.
    r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.power_source = POWER_SOURCE_USB;
    r.battery_percent = measurement_ok(95.0f, f.clock.now_ms, 3u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
    r.battery_percent = measurement_status(VAL_UNAVAILABLE, f.clock.now_ms, 3u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
    r.battery_percent = measurement_ok(99.0f, f.clock.now_ms, 3u);
    r.battery_percent.accuracy = ACC_LOW;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
    // Nor does it settle: an hour of it, no redraw.
    fake_clock_advance(&f.clock, 3600000u);
    r.battery_percent = measurement_ok(99.0f, f.clock.now_ms, 3u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);

    r.power_source = POWER_SOURCE_BATTERY;  // unplugged
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// The same reading with every quantity aged out: what the screen holds when
// the sensors have stopped delivering.
static air_reading_t stale(air_reading_t r)
{
    r.air.co2_ppm.status = VAL_STALE;
    r.air.temperature_c.status = VAL_STALE;
    r.air.humidity_rh.status = VAL_STALE;
    return r;
}

// Data going stale reaches the glass by itself: VAL_STALE is a status, and
// its arrival is a status change -- the stale ink and the clock mark are
// drawn. Nothing redraws after that while it stays stale: the bar says
// when the values were measured, which stays true
// (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md).
static void a_reading_going_stale_redraws_once(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    const air_reading_t fresh = prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 31000u);
    const air_reading_t r = stale(fresh);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    update_policy_commit(&f.policy, &r, &d);

    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
    fake_clock_advance(&f.clock, 24u * 3600u * 1000u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

// Fresh data that does not move: a redraw would draw the same picture, and
// there is no timer at all.
static void a_fresh_unchanged_reading_is_never_redrawn_on_a_timer(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    const air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);

    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);

    fake_clock_advance(&f.clock, 24u * 3600u * 1000u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

// Nothing carries a number -- every sensor failed: no timer either.
static void with_no_number_on_the_screen_there_is_no_timer(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r;
    air_reading_init(&r);
    r.air.co2_ppm = measurement_status(VAL_ERROR, 0u, 1u);
    r.air.temperature_c = measurement_status(VAL_ERROR, 0u, 2u);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    update_policy_commit(&f.policy, &r, &d);

    fake_clock_advance(&f.clock, 24u * 3600u * 1000u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

// The wall time becoming known turns the bar's "--:--" into a time, and
// that is a status change; the time itself moving on is not, or every poll
// would redraw.
static void the_wall_time_becoming_known_redraws_and_its_ticking_does_not(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);  // wall_time_ms 0: "--:--"

    fake_clock_advance(&f.clock, 5000u);
    r.wall_time_ms = 1792890000000u;  // set at the console
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    update_policy_commit(&f.policy, &r, &d);

    fake_clock_advance(&f.clock, 3600u * 1000u);
    r.wall_time_ms += 3600u * 1000u;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

static void a_status_change_alone_reaches_the_glass(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);
    fake_clock_advance(&f.clock, 5000u);

    // Requirements 15.1: the SCD41 failing must be visible even though no
    // number on the screen moved.
    air_reading_t faulted = reading_at(&f, 620.0f, 22.0f, 45.0f);
    faulted.air.co2_ppm = measurement_status(VAL_ERROR, f.clock.now_ms, 1u);

    update_decision_t d;
    evaluate(&f.policy, &faulted, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// Of any quantity on the screen, gas resistance among them, which has no delta.
static void every_shown_quantitys_status_and_accuracy_mark_redraws(void)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        fixture_t f;
        fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
        air_reading_t shown = reading_at(&f, 620.0f, 22.0f, 45.0f);
        shown.air.pressure_hpa = measurement_ok(1006.0f, f.clock.now_ms, 2u);
        shown.air.by_quantity[q] = measurement_ok(50.0f, f.clock.now_ms, 2u);
        draw(&f, &shown);
        fake_clock_advance(&f.clock, 5000u);

        // Nothing here gives an IAQ, so gas resistance has its place.
        const update_reason_t want =
            (q == (unsigned)QUANTITY_VOC_INDEX) ? UPDATE_REASON_NONE : UPDATE_REASON_STATUS;
        air_reading_t r = shown;
        r.air.by_quantity[q].status = VAL_ERROR;
        HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &r), want);

        r = shown;
        r.air.by_quantity[q].accuracy = ACC_LOW;
        HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &r), want);

        HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &shown), UPDATE_REASON_NONE);
    }
}

// --- what the layout does not show ------------------------------------------------

static const home_widget_t k_two_widgets[] = {
    {.field = VM_FIELD_CO2},
    {.field = VM_FIELD_TEMPERATURE},
};
static const home_layout_t k_two = {.widgets = k_two_widgets, .widget_count = 2u};

// An hour of a quantity that the layout leaves out: its number past its delta, settled
// elsewhere, failing, uncalibrated. Not one redraw, and no time to wake for.
static void a_quantity_that_is_not_shown_asks_for_nothing(void)
{
    static const quantity_t k_hidden[] = {QUANTITY_HUMIDITY, QUANTITY_PRESSURE, QUANTITY_IAQ,
                                          QUANTITY_VOC_INDEX, QUANTITY_GAS_RESISTANCE};
    for (size_t i = 0u; i < sizeof(k_hidden) / sizeof(k_hidden[0]); ++i) {
        fixture_t f;
        fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
        air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
        measurement_f32_t *hidden = &r.air.by_quantity[k_hidden[i]];
        *hidden = measurement_ok(50.0f, f.clock.now_ms, 2u);
        update_decision_t d;
        update_policy_evaluate(&f.policy, &r, &k_two, &d);
        update_policy_commit(&f.policy, &r, &d);

        hidden->value = 5000.0f;
        for (unsigned minute = 0u; minute < 60u; ++minute) {
            fake_clock_advance(&f.clock, 60000u);
            update_policy_evaluate(&f.policy, &r, &k_two, &d);
            HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
            HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
        }
        hidden->accuracy = ACC_LOW;
        HAC_CHECK_EQ_INT(reason_for(&f, &k_two, &r), UPDATE_REASON_NONE);
        hidden->status = VAL_ERROR;
        HAC_CHECK_EQ_INT(reason_for(&f, &k_two, &r), UPDATE_REASON_NONE);

        // What it does show still redraws.
        r.air.co2_ppm.value = 700.0f;
        HAC_CHECK_EQ_INT(reason_for(&f, &k_two, &r), UPDATE_REASON_CO2);
    }
}

// Gas resistance has a place only where nothing provides an IAQ. Beside one it warms up,
// fails and moves unseen: every one of those was a redraw that found its picture on the
// glass, with the rail raised for it.
static void gas_resistance_beside_an_iaq_asks_for_nothing(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    r.air.gas_resistance_ohm = measurement_status(VAL_WARMUP, f.clock.now_ms, 2u);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    r.air.gas_resistance_ohm = measurement_ok(180000.0f, f.clock.now_ms, 2u);
    HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &r), UPDATE_REASON_NONE);
    r.air.gas_resistance_ohm = measurement_unavailable();
    HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &r), UPDATE_REASON_NONE);
}

// IAQ's place passing to gas resistance, and back.
static void another_quantity_on_the_screen_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t with = with_iaq(&f, 50.0f, ACC_HIGH);
    with.air.gas_resistance_ohm = measurement_ok(180000.0f, f.clock.now_ms, 2u);
    air_reading_t without = with;
    without.air.iaq = measurement_unavailable();

    draw(&f, &with);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &without), UPDATE_REASON_STATUS);
    draw(&f, &without);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &without), UPDATE_REASON_NONE);
    HAC_CHECK_EQ_INT(reason_for(&f, k_shows_all, &with), UPDATE_REASON_STATUS);
}

// Whatever a layout can show has a delta of its own, or its number would stand still on the
// glass -- but for gas resistance, which nothing but a build without BSEC shows.
static void every_quantity_a_layout_can_show_has_a_delta(void)
{
    for (unsigned field = 0u; field < (unsigned)VM_FIELD_COUNT; ++field) {
        fixture_t f;
        fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
        const home_widget_t widget = {.field = (vm_field_t)field};
        const home_layout_t alone = {.widgets = &widget, .widget_count = 1u};
        air_reading_t r;
        air_reading_init(&r);
        measurement_f32_t *m = &r.air.by_quantity[view_model_quantity(widget.field, &r.air)];
        *m = measurement_ok(500.0f, f.clock.now_ms, 1u);
        update_decision_t d;
        update_policy_evaluate(&f.policy, &r, &alone, &d);
        update_policy_commit(&f.policy, &r, &d);
        fake_clock_advance(&f.clock, 5000u);
        m->value = 5000.0f;
        const update_reason_t reason = reason_for(&f, &alone, &r);
        HAC_CHECK(reason != UPDATE_REASON_NONE && reason != UPDATE_REASON_STATUS);
    }
}

// The link the status bar shows -- held already, so each change has lasted a
// minute -- redraws as any status does
// (docs/adr/0031-the-network-on-the-screen.md).
static void a_change_of_the_held_link_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);  // LINK_OFF
    update_decision_t d;

    static const link_status_t k_links[] = {LINK_UNKNOWN, LINK_ONLINE, LINK_NO_BROKER, LINK_NO_WIFI,
                                            LINK_SENT,    LINK_FAILED, LINK_ONLINE,    LINK_OFF};
    for (size_t i = 0u; i < sizeof(k_links) / sizeof(k_links[0]); ++i) {
        fake_clock_advance(&f.clock, 5000u);
        r.link = k_links[i];
        evaluate(&f.policy, &r, &d);
        hac_test_check(d.action == UPDATE_PARTIAL && d.reason == UPDATE_REASON_STATUS,
                       link_status_name(k_links[i]), __FILE__, __LINE__);
        update_policy_commit(&f.policy, &r, &d);
    }
}

// A session kept and a report delivered are one picture.
static void a_session_after_a_report_asks_for_no_redraw(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    r.link = LINK_SENT;
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    r.link = LINK_ONLINE;
    HAC_CHECK_EQ_INT((int)reason_for(&f, k_shows_all, &r), (int)UPDATE_REASON_NONE);
}

// That the numbers are newer than the last report comes with a redraw of them; that it is
// over is a redraw of its own.
static void only_a_report_that_caught_up_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    fake_clock_advance(&f.clock, 5000u);
    r.unreported = true;
    HAC_CHECK_EQ_INT((int)reason_for(&f, k_shows_all, &r), (int)UPDATE_REASON_NONE);
    r.air.co2_ppm.value += 100.0f;
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    r.unreported = false;
    HAC_CHECK_EQ_INT((int)reason_for(&f, k_shows_all, &r), (int)UPDATE_REASON_STATUS);
}

// The signal trembles: it is drawn with what else is redrawn, and asks for nothing.
static void the_wifis_signal_asks_for_no_redraw(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    r.wifi_rssi_dbm = -80;
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT((int)reason_for(&f, k_shows_all, &r), (int)UPDATE_REASON_NONE);
}

// A charging cell's bars rise a few times in hours, and nothing else says so. On a battery
// they are the percentage's, which redraws by its own step.
static void the_batterys_bars_redraw_only_on_usb(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    fake_clock_advance(&f.clock, 5000u);
    r.battery_bars = 2u;
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT((int)d.action, (int)UPDATE_NONE);

    r.power_source = POWER_SOURCE_USB;
    evaluate(&f.policy, &r, &d);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);
    r.battery_bars = 3u;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK(d.action == UPDATE_PARTIAL && d.reason == UPDATE_REASON_STATUS);
}

// Whether a touch is answered is drawn, and says so at once, whatever it was before.
static void touch_coming_and_going_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    static const touch_status_t k_touch[] = {TOUCH_WORKS, TOUCH_FAILED, TOUCH_OFF, TOUCH_FAILED};
    for (unsigned i = 0u; i < sizeof(k_touch) / sizeof(k_touch[0]); ++i) {
        fake_clock_advance(&f.clock, 5000u);
        r.touch = k_touch[i];
        evaluate(&f.policy, &r, &d);
        HAC_CHECK(d.action == UPDATE_PARTIAL && d.reason == UPDATE_REASON_STATUS);
        update_policy_commit(&f.policy, &r, &d);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT((int)d.action, (int)UPDATE_NONE);
    }
}

// So is what the device is to a PC.
static void a_pc_coming_and_going_redraws(void)
{
    static const usb_link_t k_links[] = {USB_LINK_SERIAL, USB_LINK_DISK, USB_LINK_NONE};
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    for (size_t i = 0u; i < sizeof(k_links) / sizeof(k_links[0]); ++i) {
        fake_clock_advance(&f.clock, 5000u);
        r.usb = k_links[i];
        evaluate(&f.policy, &r, &d);
        HAC_CHECK(d.action == UPDATE_PARTIAL && d.reason == UPDATE_REASON_STATUS);
        update_policy_commit(&f.policy, &r, &d);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT((int)d.action, (int)UPDATE_NONE);
    }
}

// And what the device does with its card.
static void another_sign_of_the_card_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, CARD_STATUS_COUNT + 1u);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    for (int status = CARD_STATUS_COUNT - 1; status >= 0; --status) {
        fake_clock_advance(&f.clock, 5000u);
        r.card = (card_status_t)status;
        evaluate(&f.policy, &r, &d);
        HAC_CHECK(d.action == UPDATE_PARTIAL && d.reason == UPDATE_REASON_STATUS);
        update_policy_commit(&f.policy, &r, &d);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT((int)d.action, (int)UPDATE_NONE);
    }
}

// --- an offset that persists (docs/adr/0028-redraw-a-persistent-offset.md) --

#define SETTLE_MS UPDATE_POLICY_DEFAULT_SETTLE_AFTER_MS

// Evaluates `r` every 5 s, the sensor cycle, for `duration_ms`, the frame on
// the glass staying as it is; returns how many evaluations said SETTLE, and
// the first time one did through `first_ms` (0 if none).
static unsigned settles_over(fixture_t *f, const air_reading_t *r, uint64_t duration_ms,
                             uint64_t *first_ms)
{
    unsigned n = 0u;
    *first_ms = 0u;
    for (uint64_t t = 0u; t < duration_ms; t += 5000u) {
        fake_clock_advance(&f->clock, 5000u);
        update_decision_t d;
        evaluate(&f->policy, r, &d);
        if (d.reason == UPDATE_REASON_SETTLE) {
            if (n++ == 0u) {
                *first_ms = f->clock.now_ms;
            }
        }
    }
    return n;
}

// 30 ppm from the frame: under CO2's 50, over half of it. Held for 15
// minutes, it redraws -- a partial refresh like any other.
static void a_small_offset_held_for_the_interval_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 5000u);
    const uint64_t since = f.clock.now_ms;
    const air_reading_t r = reading_at(&f, 650.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, since + SETTLE_MS);

    uint64_t first = 0u;
    (void)settles_over(&f, &r, SETTLE_MS, &first);
    HAC_CHECK_EQ_U64(first, since + SETTLE_MS);

    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_SETTLE);
    HAC_CHECK(strcmp(update_policy_reason_name(d.reason), "settle") == 0);

    // Drawn: the offset is gone, and with it the timer.
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

// Without a break: one reading back within half the delta starts it over.
static void an_offset_that_breaks_starts_over(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    const air_reading_t off = reading_at(&f, 650.0f, 22.0f, 45.0f);
    const air_reading_t back = reading_at(&f, 640.0f, 22.0f, 45.0f);
    uint64_t first = 0u;
    HAC_CHECK_EQ_INT(settles_over(&f, &off, SETTLE_MS - 10000u, &first), 0);
    HAC_CHECK_EQ_INT(settles_over(&f, &back, 5000u, &first), 0);
    const uint64_t restart = f.clock.now_ms + 5000u;
    (void)settles_over(&f, &off, SETTLE_MS + 5000u, &first);
    HAC_CHECK_EQ_U64(first, restart + SETTLE_MS);
}

// Strictly more than half the delta, as every threshold here: 25 ppm, held
// for an hour, is no offset.
static void exactly_half_the_delta_is_no_offset(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    const air_reading_t r =
        reading_at(&f, 620.0f + UPDATE_POLICY_DEFAULT_CO2_DELTA_PPM * 0.5f, 22.0f, 45.0f);
    uint64_t first = 0u;
    HAC_CHECK_EQ_INT(settles_over(&f, &r, 4u * SETTLE_MS, &first), 0);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

// Every reading with a delta has an offset of its own, at half its delta.
static void each_reading_with_a_delta_settles(void)
{
    for (unsigned field = 0u; field < UPDATE_POLICY_DELTA_FIELDS; ++field) {
        fixture_t f;
        fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
        air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
        r.air.pressure_hpa = measurement_ok(1006.0f, f.clock.now_ms, 2u);
        r.air.iaq = measurement_ok(50.0f, f.clock.now_ms, 2u);
        r.battery_percent = measurement_ok(80.0f, f.clock.now_ms, 3u);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        update_policy_commit(&f.policy, &r, &d);

        // Three quarters of the delta: an offset, not a redraw of its own.
        switch (field) {
            case 0u:
                r.air.co2_ppm.value += 0.75f * UPDATE_POLICY_DEFAULT_CO2_DELTA_PPM;
                break;
            case 1u:
                r.air.temperature_c.value += 0.75f * UPDATE_POLICY_DEFAULT_TEMPERATURE_DELTA_C;
                break;
            case 2u:
                r.air.humidity_rh.value -= 0.75f * UPDATE_POLICY_DEFAULT_HUMIDITY_DELTA_RH;
                break;
            case 3u:
                r.air.pressure_hpa.value -= 0.75f * UPDATE_POLICY_DEFAULT_PRESSURE_DELTA_HPA;
                break;
            case 4u:
                r.air.iaq.value += 0.75f * UPDATE_POLICY_DEFAULT_IAQ_DELTA;
                break;
            default:
                r.battery_percent.value -= 0.75f * UPDATE_POLICY_DEFAULT_BATTERY_DELTA_PERCENT;
                break;
        }
        uint64_t first = 0u;
        HAC_CHECK(settles_over(&f, &r, SETTLE_MS + 5000u, &first) > 0u);
        HAC_CHECK_EQ_U64(first, SETTLE_MS + 5000u);  // the offset began at the first 5 s
    }
}

// A redraw for anything else draws the reading as it is: the offset is gone,
// and the next one is measured from that frame.
static void a_redraw_for_anything_else_ends_the_offset(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    air_reading_t r = reading_at(&f, 650.0f, 22.0f, 45.0f);
    uint64_t first = 0u;
    HAC_CHECK_EQ_INT(settles_over(&f, &r, SETTLE_MS - 60000u, &first), 0);

    r = reading_at(&f, 650.0f, 22.3f, 45.0f);  // the temperature redraws
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_TEMPERATURE);
    update_policy_commit(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(settles_over(&f, &r, 2u * SETTLE_MS, &first), 0);
}

// And timed from that frame: an offset the very next reading begins has its
// own 15 minutes, not what was left of the last one's.
static void an_offset_right_after_a_redraw_is_timed_from_its_own_start(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    air_reading_t r = reading_at(&f, 650.0f, 22.0f, 45.0f);
    uint64_t first = 0u;
    HAC_CHECK_EQ_INT(settles_over(&f, &r, SETTLE_MS - 60000u, &first), 0);
    r = reading_at(&f, 650.0f, 22.3f, 45.0f);  // the temperature redraws
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    update_policy_commit(&f.policy, &r, &d);

    const uint64_t since = f.clock.now_ms + 5000u;
    r = reading_at(&f, 620.0f, 22.3f, 45.0f);
    (void)settles_over(&f, &r, SETTLE_MS + 5000u, &first);
    HAC_CHECK_EQ_U64(first, since + SETTLE_MS);
}

// 45.6 and 46.3 % both draw "46 %": the redraw for the held offset finds its
// picture on the glass (docs/adr/0044-how-a-redraw-ends.md). It is not due
// again -- offsets are measured from 46.3 now -- and it cost nothing: no
// partial refresh spent, and what moves right after it does not wait out
// min_redraw_interval_ms as it would after a flush.
static void a_redraw_already_on_the_glass_is_done_and_costs_nothing(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    f.policy.cfg.min_redraw_interval_ms = UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS;
    (void)prime(&f, 620.0f, 22.0f, 45.6f);

    air_reading_t r = reading_at(&f, 620.0f, 22.0f, 46.3f);
    uint64_t first = 0u;
    HAC_CHECK(settles_over(&f, &r, SETTLE_MS + 5000u, &first) > 0u);
    update_policy_already_shown(&f.policy, &r);
    HAC_CHECK_EQ_INT(settles_over(&f, &r, 4u * SETTLE_MS, &first), 0);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&f.policy), 0);

    // 0.7 % from 45.6 but 0.1 from 46.3: no offset. As far below it: one.
    r = reading_at(&f, 620.0f, 22.0f, 46.4f);
    HAC_CHECK_EQ_INT(settles_over(&f, &r, 2u * SETTLE_MS, &first), 0);
    r = reading_at(&f, 620.0f, 22.0f, 45.6f);
    HAC_CHECK(settles_over(&f, &r, SETTLE_MS + 5000u, &first) > 0u);

    update_policy_already_shown(&f.policy, &r);
    r = reading_at(&f, 700.0f, 22.0f, 45.6f);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
}

// settle_after_ms of 0: an offset is never redrawn, and never woken for.
static void a_settle_interval_of_zero_never_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    f.policy.cfg.settle_after_ms = 0u;
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    const air_reading_t r = reading_at(&f, 650.0f, 22.0f, 45.0f);
    uint64_t first = 0u;
    HAC_CHECK_EQ_INT(settles_over(&f, &r, 4u * SETTLE_MS, &first), 0);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);
}

// --- IAQ: its delta, and the accuracy mark ------------------------------------

// The decision's reason for `iaq`, the frame on the glass staying as it is.
static update_reason_t iaq_reason(fixture_t *f, float iaq)
{
    const air_reading_t r = with_iaq(f, iaq, ACC_HIGH);
    update_decision_t d;
    evaluate(&f->policy, &r, &d);
    return d.reason;
}

// IAQ redraws as CO2, temperature and humidity do: when its number has moved
// by more than its delta, in its band or out of it
// (docs/adr/0026-iaq-redraw-delta.md).
static void an_iaq_moving_past_its_delta_redraws_whatever_its_band(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 51.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    // "Good" both.
    const float within = 51.0f + UPDATE_POLICY_DEFAULT_IAQ_DELTA + 0.5f;
    update_decision_t d;
    r = with_iaq(&f, within, ACC_HIGH);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_IAQ);
    HAC_CHECK(strcmp(update_policy_reason_name(d.reason), "iaq") == 0);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    // "Good" to "Fair".
    r = with_iaq(&f, 100.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 100.0f + UPDATE_POLICY_DEFAULT_IAQ_DELTA + 0.5f),
                     UPDATE_REASON_IAQ);
}

// A change of band is not a reason of its own: 50 to 51 is "Excellent" to
// "Good", and one point.
static void a_change_of_band_alone_does_not_redraw(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 51.0f), UPDATE_REASON_NONE);

    r = with_iaq(&f, 100.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 101.0f), UPDATE_REASON_NONE);
}

// BSEC's clean air is 50, the Excellent/Good boundary, and on the board the
// index trembles across it all day: most of its excursions stay within 5 of
// it, and dip to 48 below. None of that redraws.
static void an_iaq_trembling_on_a_boundary_never_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);

    static const float noise[] = {51.0f, 50.0f, 51.4f, 49.6f, 52.3f, 50.0f, 55.0f,
                                  50.4f, 50.5f, 48.1f, 54.8f, 50.0f, 53.7f, 50.2f};
    for (unsigned loop = 0u; loop < 10u; ++loop) {
        for (size_t i = 0u; i < sizeof(noise) / sizeof(noise[0]); ++i) {
            fake_clock_advance(&f.clock, 3000u);  // BSEC's sample period
            HAC_CHECK_EQ_INT(iaq_reason(&f, noise[i]), UPDATE_REASON_NONE);
        }
    }
}

// Strictly more, as every delta here.
static void exactly_the_iaq_delta_does_not_redraw(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f + UPDATE_POLICY_DEFAULT_IAQ_DELTA), UPDATE_REASON_NONE);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f + UPDATE_POLICY_DEFAULT_IAQ_DELTA + 0.01f),
                     UPDATE_REASON_IAQ);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f - UPDATE_POLICY_DEFAULT_IAQ_DELTA), UPDATE_REASON_NONE);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f - UPDATE_POLICY_DEFAULT_IAQ_DELTA - 0.01f),
                     UPDATE_REASON_IAQ);
}

// A slow rise redraws each time it has left the last frame behind by more
// than the delta, and not in between.
static void a_slow_drift_redraws_each_time_it_passes_the_delta(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);

    float drawn = 50.0f;
    unsigned redraws = 0u;
    for (float iaq = 51.0f; iaq <= 80.0f; iaq += 1.0f) {
        fake_clock_advance(&f.clock, 5000u);
        r = with_iaq(&f, iaq, ACC_HIGH);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        const bool due = iaq - drawn > UPDATE_POLICY_DEFAULT_IAQ_DELTA;
        HAC_CHECK_EQ_INT(d.reason, due ? UPDATE_REASON_IAQ : UPDATE_REASON_NONE);
        if (d.action != UPDATE_NONE) {
            update_policy_commit(&f.policy, &r, &d);
            drawn = iaq;
            redraws++;
        }
    }
    HAC_CHECK_EQ_INT(redraws, 5);  // at 56, 62, 68, 74 and 80 with a delta of 5
}

// The rarer excursions that pass the delta are what it costs: a redraw up,
// and one back once the index is down by more than the delta again.
static void an_excursion_past_the_delta_redraws_up_and_back(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 3000u);

    const float up = 50.0f + UPDATE_POLICY_DEFAULT_IAQ_DELTA + 1.6f;  // 56.6 with 5
    HAC_CHECK_EQ_INT(iaq_reason(&f, up), UPDATE_REASON_IAQ);
    r = with_iaq(&f, up, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 3000u);

    HAC_CHECK_EQ_INT(iaq_reason(&f, up - 1.0f), UPDATE_REASON_NONE);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.2f), UPDATE_REASON_IAQ);
}

// Within the delta the glass keeps its frame, band and all: "54 Good" while
// the air reads "50 Excellent" -- a number and its band that agree, 4 points
// behind the air, as any field may be within its delta.
static void within_the_delta_the_frame_keeps_its_band(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 54.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f), UPDATE_REASON_NONE);
}

// A redraw for anything else draws the IAQ as it is then, and that frame is
// what the next move is measured from.
static void another_fields_redraw_is_the_new_iaq_baseline(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    HAC_CHECK_EQ_INT(iaq_reason(&f, 55.0f), UPDATE_REASON_NONE);

    // CO2 moves past its delta: the frame now shows "55 Good".
    r = with_iaq(&f, 55.0f, ACC_HIGH);
    r.air.co2_ppm.value = 700.0f;
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    // Measured from 55, not from the first frame's 50. with_iaq()'s CO2 is
    // back at 620 -- keep the frame's 700 so only IAQ is judged.
    const float iaqs[] = {50.0f, 60.0f, 49.9f};
    const update_reason_t want[] = {UPDATE_REASON_NONE, UPDATE_REASON_NONE, UPDATE_REASON_IAQ};
    for (size_t i = 0u; i < 3u; ++i) {
        r = with_iaq(&f, iaqs[i], ACC_HIGH);
        r.air.co2_ppm.value = 700.0f;
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.reason, want[i]);
    }
}

// The delta holds back a number only: a number lost, or the question mark
// going, reaches the glass at once, however little the index moved.
static void status_and_accuracy_changes_ignore_the_iaq_delta(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 50.0f, ACC_LOW);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    update_decision_t d;
    r = with_iaq(&f, 51.0f, ACC_MEDIUM);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    r = with_iaq(&f, 50.0f, ACC_MEDIUM);
    r.air.iaq = measurement_status(VAL_ERROR, f.clock.now_ms, 2u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// The first frame and a person's request draw the trembling index as it is;
// a delta of 0 redraws on any change, as for the other fields.
static void the_first_frame_requests_and_a_zero_delta(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 51.0f), UPDATE_REASON_FIRST_FRAME);
    air_reading_t r = with_iaq(&f, 51.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    update_policy_request(&f.policy);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f), UPDATE_REASON_REQUEST);
    r = with_iaq(&f, 50.0f, ACC_HIGH);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 51.0f), UPDATE_REASON_NONE);

    f.policy.cfg.iaq_delta = 0.0f;
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.4f), UPDATE_REASON_IAQ);
    HAC_CHECK_EQ_INT(iaq_reason(&f, 50.0f), UPDATE_REASON_NONE);
}

static void an_iaq_gaining_its_number_is_a_status_change(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.air.iaq = measurement_status(VAL_WARMUP, f.clock.now_ms, 2u);
    r.air.iaq.accuracy = ACC_UNRELIABLE;
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    r = with_iaq(&f, 50.0f, ACC_LOW);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// Low to medium takes the question mark off the screen; medium to high, and
// back, draws the same -- BSEC goes back and forth between them every few
// minutes on the host, and none of that may cost a partial refresh.
static void only_an_accuracy_change_the_screen_shows_redraws(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = with_iaq(&f, 60.0f, ACC_LOW);
    draw(&f, &r);
    fake_clock_advance(&f.clock, 5000u);

    update_decision_t d;
    r = with_iaq(&f, 60.0f, ACC_MEDIUM);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, 5000u);

    r = with_iaq(&f, 60.0f, ACC_HIGH);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    r = with_iaq(&f, 60.0f, ACC_MEDIUM);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);

    // A source that gives no verdict and one that rates itself high draw the
    // same too.
    r = with_iaq(&f, 60.0f, ACC_NOT_REPORTED);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
}

static void the_partial_budget_forces_a_full_refresh(void)
{
    fixture_t f;
    fixture_init(&f, /*min_full_interval_ms=*/0u, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    // Spend the budget: TEST_MAX_PARTIALS redraws, each triggered by CO2.
    float co2 = 620.0f;
    for (uint32_t i = 0u; i < TEST_MAX_PARTIALS; ++i) {
        fake_clock_advance(&f.clock, 5000u);
        co2 += 100.0f;

        const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        update_policy_commit(&f.policy, &r, &d);
    }
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&f.policy), (int)TEST_MAX_PARTIALS);

    // The next redraw would be the sixth partial in a row, which is what the
    // vendor warns damages the panel. It comes out full instead.
    fake_clock_advance(&f.clock, 5000u);
    co2 += 100.0f;
    const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
    HAC_CHECK(d.full_forced_by_budget);

    update_policy_commit(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&f.policy), 0);
}

// docs/adr/0019-partials-past-the-budget.md: the budget is spent and a full
// refresh is due, but the panel's minimum interval has not elapsed. The
// screen is not frozen: the redraw goes out partially, past the budget. Once
// the interval has elapsed nothing is redrawn for that alone; the next redraw
// that is due anyway comes out full.
static void past_the_budget_it_refreshes_partially_until_a_full_refresh_is_allowed(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);

    // The first frame is a full refresh, and starts the minimum-interval
    // clock at t = 0.
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    float co2 = 620.0f;
    for (uint32_t i = 0u; i < TEST_MAX_PARTIALS; ++i) {
        fake_clock_advance(&f.clock, 1000u);
        co2 += 100.0f;
        const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK(!d.partial_past_budget);
        update_policy_commit(&f.policy, &r, &d);
    }

    // The budget is spent, so this redraw would be full -- but only six
    // seconds have passed since the last full refresh.
    fake_clock_advance(&f.clock, 1000u);
    co2 += 100.0f;
    air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK(d.partial_past_budget);
    HAC_CHECK(!d.full_forced_by_budget);
    HAC_CHECK(!d.deferred_by_min_interval);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
    update_policy_commit(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&f.policy), (int)TEST_MAX_PARTIALS + 1);

    // The interval elapses with nothing new to show: nothing is redrawn for
    // that alone, and with fresh data there is no timer to wait for.
    fake_clock_advance(&f.clock, TEST_MIN_FULL_INTERVAL_MS);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);

    // The next change comes out full.
    co2 += 100.0f;
    r = reading_at(&f, co2, 22.0f, 45.0f);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
    HAC_CHECK(d.full_forced_by_budget);
    update_policy_commit(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&f.policy), 0);
}

// Past the budget, the data going stale once the interval has elapsed is the
// redraw that comes out full: a status change like any other.
static void past_the_budget_data_going_stale_is_the_full_one(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    float co2 = 620.0f;
    air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
    update_decision_t d;
    for (uint32_t i = 0u; i <= TEST_MAX_PARTIALS; ++i) {  // one past the budget
        fake_clock_advance(&f.clock, 1000u);
        co2 += 100.0f;
        r = reading_at(&f, co2, 22.0f, 45.0f);
        evaluate(&f.policy, &r, &d);
        update_policy_commit(&f.policy, &r, &d);
    }

    fake_clock_advance(&f.clock, TEST_MIN_FULL_INTERVAL_MS);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);

    r = stale(r);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    HAC_CHECK(d.full_forced_by_budget);
}

// Past the budget with fresh data that stops moving: nothing is redrawn until
// something changes, however long that takes -- and then fully.
static void past_the_budget_with_fresh_data_the_next_change_is_the_full_one(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    float co2 = 620.0f;
    air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
    update_decision_t d;
    for (uint32_t i = 0u; i <= TEST_MAX_PARTIALS; ++i) {  // one past the budget
        fake_clock_advance(&f.clock, 1000u);
        co2 += 100.0f;
        r = reading_at(&f, co2, 22.0f, 45.0f);
        evaluate(&f.policy, &r, &d);
        update_policy_commit(&f.policy, &r, &d);
    }

    fake_clock_advance(&f.clock, 24u * 3600u * 1000u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);

    r = reading_at(&f, co2 + 100.0f, 22.0f, 45.0f);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
}

// A clock that starts over holds nothing: the last refreshes are in its future
// then, and their times mean nothing.
static void a_clock_that_starts_over_holds_nothing(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, 1u);
    f.policy.cfg.min_redraw_interval_ms = UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS;
    fake_clock_advance(&f.clock, 100000u);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    // Not for the sensors' cycle.
    f.clock.now_ms = 1000u;
    air_reading_t r = reading_at(&f, 680.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK(!d.held_for_redraw_interval);
    update_policy_commit(&f.policy, &r, &d);

    // Nor, the budget of one spent, for the panel's interval.
    fake_clock_advance(&f.clock, UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS);
    r = reading_at(&f, 740.0f, 22.0f, 45.0f);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK(d.full_forced_by_budget);
}

// At the firmware's pace the budget is passed by one. The two sensors are read
// at different moments of each 5 s cycle (phase 3c's log: CO2 at x.08 s, the
// BME68x at x.70 s), so readings move up to every 2.5 s -- but one redraw per
// cycle (UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS) takes them both, every
// 5 s: the board's budget of 10 is spent at 50 s, inside the 60 s interval;
// the redraw at 55 s goes past it, and the one at 60 s is full. Eleven partial
// refreshes between full ones, 60 s apart, when readings move in every cycle.
static void at_the_firmwares_pace_the_budget_is_passed_by_one(void)
{
    const uint32_t budget = 10u;
    const uint32_t interval_ms = 60000u;
    const uint32_t step_ms = 2500u;

    fixture_t f;
    fixture_init(&f, interval_ms, budget);
    f.policy.cfg.min_redraw_interval_ms = UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS;
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    uint32_t most_partials = 0u;
    uint32_t past_budget = 0u;
    uint32_t fulls = 0u;
    uint64_t last_full_ms = 0u;
    uint64_t shortest_gap_ms = UINT64_MAX;
    float co2 = 620.0f;
    for (uint32_t step = 0u; step < 1440u; ++step) {  // an hour
        fake_clock_advance(&f.clock, step_ms);
        co2 = (co2 > 1500.0f) ? 620.0f : co2 + 60.0f;  // past the 50 ppm threshold every time
        const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        if (d.action == UPDATE_NONE) {
            continue;
        }
        HAC_CHECK(!d.deferred_by_min_interval);
        past_budget += d.partial_past_budget ? 1u : 0u;
        update_policy_commit(&f.policy, &r, &d);
        const uint32_t partials = update_policy_partials_since_full(&f.policy);
        most_partials = (partials > most_partials) ? partials : most_partials;
        if (d.action == UPDATE_FULL) {
            const uint64_t gap = f.clock.now_ms - last_full_ms;
            shortest_gap_ms = (gap < shortest_gap_ms) ? gap : shortest_gap_ms;
            last_full_ms = f.clock.now_ms;
            fulls++;
        }
    }
    HAC_CHECK_EQ_INT((int)most_partials, (int)budget + 1);
    HAC_CHECK_EQ_INT((int)past_budget, (int)fulls);  // one before each full one
    HAC_CHECK_EQ_INT((int)fulls, 60);                // in the hour
    HAC_CHECK_EQ_U64(shortest_gap_ms, 60000u);
}

// Without the one-per-cycle limit, and readings moving every 2.5 s, the
// budget is spent at 25 s and the budget again at 50 s: 20 partial refreshes,
// and the redraws after them wait for the full one at 60 s. What bounds
// past-the-budget refreshes when redraws come faster than the sensors' cycle.
static void past_the_budget_is_bounded_by_the_budget_again(void)
{
    const uint32_t budget = 10u;
    const uint32_t interval_ms = 60000u;
    const uint32_t step_ms = 2500u;

    fixture_t f;
    fixture_init(&f, interval_ms, budget);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    uint32_t most_partials = 0u;
    uint64_t last_full_ms = 0u;
    uint64_t longest_gap_ms = 0u;
    float co2 = 620.0f;
    for (uint32_t step = 0u; step < 1440u; ++step) {  // an hour
        fake_clock_advance(&f.clock, step_ms);
        co2 = (co2 > 1500.0f) ? 620.0f : co2 + 60.0f;
        const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        if (d.action == UPDATE_NONE) {
            continue;
        }
        update_policy_commit(&f.policy, &r, &d);
        const uint32_t partials = update_policy_partials_since_full(&f.policy);
        most_partials = (partials > most_partials) ? partials : most_partials;
        if (d.action == UPDATE_FULL) {
            const uint64_t gap = f.clock.now_ms - last_full_ms;
            longest_gap_ms = (gap > longest_gap_ms) ? gap : longest_gap_ms;
            last_full_ms = f.clock.now_ms;
        }
    }
    HAC_CHECK_EQ_INT((int)most_partials, 20);
    HAC_CHECK(longest_gap_ms <= interval_ms);
}

// --- one redraw per cycle -------------------------------------------------

// The CO2 reading moves and is drawn; 0.6 s later, in the same cycle, the
// temperature moves too. It waits for the cycle to end, and goes out then.
static void a_second_redraw_within_one_cycle_waits_for_the_cycle(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    f.policy.cfg.min_redraw_interval_ms = UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS;
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 5000u);
    air_reading_t r = reading_at(&f, 700.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    update_policy_commit(&f.policy, &r, &d);
    const uint64_t drawn_at = f.clock.now_ms;

    fake_clock_advance(&f.clock, 600u);
    r = reading_at(&f, 700.0f, 22.5f, 45.0f);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK(d.held_for_redraw_interval);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_TEMPERATURE);  // what was wanted, and why it waits
    HAC_CHECK_EQ_U64(d.next_deadline_ms, drawn_at + UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS);

    fake_clock_advance(&f.clock, d.next_deadline_ms - f.clock.now_ms);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK(!d.held_for_redraw_interval);
}

// A sensor error waits for the cycle too -- at most 5 s, well inside
// requirements 15.1's "shown on screen".
static void a_status_change_waits_no_longer_than_one_cycle(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    f.policy.cfg.min_redraw_interval_ms = UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS;
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 1000u);
    r.air.co2_ppm = measurement_status(VAL_ERROR, f.clock.now_ms, 1u);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK(d.held_for_redraw_interval);
    HAC_CHECK(d.next_deadline_ms - f.clock.now_ms <= UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS);

    fake_clock_advance(&f.clock, d.next_deadline_ms - f.clock.now_ms);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// A spent budget alone is no reason to redraw: with exactly the budget used
// and no change to show, nothing happens when a full refresh becomes allowed.
static void a_budget_spent_exactly_waits_for_the_next_change(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    float co2 = 620.0f;
    air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
    for (uint32_t i = 0u; i < TEST_MAX_PARTIALS; ++i) {
        fake_clock_advance(&f.clock, 1000u);
        co2 += 100.0f;
        r = reading_at(&f, co2, 22.0f, 45.0f);
        update_decision_t d;
        evaluate(&f.policy, &r, &d);
        update_policy_commit(&f.policy, &r, &d);
    }

    fake_clock_advance(&f.clock, TEST_MIN_FULL_INTERVAL_MS);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
}

// The only case left where the screen waits: a panel with no partial mode
// has nothing to keep it current with while a full refresh is not allowed.
static void a_panel_without_a_partial_mode_defers_until_a_full_refresh_is_allowed(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, /*max_partials=*/0u);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 5000u);
    const air_reading_t r = reading_at(&f, 800.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK(d.deferred_by_min_interval);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, TEST_MIN_FULL_INTERVAL_MS);

    // Committing a deferred decision must not move the baseline: nothing
    // reached the panel.
    update_policy_commit(&f.policy, &r, &d);
    fake_clock_advance(&f.clock, TEST_MIN_FULL_INTERVAL_MS);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
}

static void a_panel_without_a_partial_mode_only_ever_refreshes_fully(void)
{
    fixture_t f;
    fixture_init(&f, /*min_full_interval_ms=*/0u, /*max_partials=*/0u);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 5000u);
    const air_reading_t r = reading_at(&f, 800.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);

    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK(d.full_forced_by_budget);
}

// An update waits for each of its milestones to be shown (ADR 0039), so no
// interval holds one, not even where only a full refresh can show it.
static void an_updates_progress_waits_for_no_interval(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, /*max_partials=*/0u);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);

    fake_clock_advance(&f.clock, 1u);
    update_decision_t d;
    update_policy_evaluate_progress(&f.policy, /*changed=*/true, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK(!d.deferred_by_min_interval);

    update_policy_evaluate_progress(&f.policy, /*changed=*/false, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
}

// --- a person's redraw (docs/adr/0025-touch-input-gt911.md) ----------------------

// A fixture with the firmware's one-redraw-per-cycle limit in place.
static void fixture_init_with_cycle(fixture_t *f, uint32_t min_full_interval_ms,
                                    uint32_t max_partials)
{
    fake_clock_init(&f->clock);
    const update_policy_config_t cfg = update_policy_config_default();
    const update_policy_limits_t limits = {
        .min_full_refresh_interval_ms = min_full_interval_ms,
        .max_partial_refreshes_before_full = max_partials,
    };
    update_policy_init(&f->policy, fake_clock_port(&f->clock), &cfg, &limits);
}

static void a_request_goes_out_at_once_without_waiting_for_the_cycle(void)
{
    fixture_t f;
    fixture_init_with_cycle(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    const air_reading_t r0 = prime(&f, 620.0f, 22.0f, 45.0f);
    fake_clock_advance(&f.clock, 1000u);

    // A reading change this soon after the first frame waits for the cycle...
    const air_reading_t moved = reading_at(&f, 700.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &moved, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK(d.held_for_redraw_interval);

    // ...a request does not, and is a full refresh -- a second after the
    // first frame, well inside the panel's minimum interval.
    update_policy_request(&f.policy);
    evaluate(&f.policy, &r0, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK(!d.held_for_redraw_interval);
    HAC_CHECK(!d.deferred_by_min_interval);
    HAC_CHECK(!d.full_forced_by_budget);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, f.clock.now_ms);

    // Answered by the commit, which starts the budget over.
    update_policy_commit(&f.policy, &r0, &d);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), 0);
    evaluate(&f.policy, &r0, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
}

static void a_request_stays_due_until_a_redraw_reaches_the_panel(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    const air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_policy_request(&f.policy);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    // A flush that failed commits nothing: still due.
    fake_clock_advance(&f.clock, 1000u);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    // Nor does a picture that was there already answer it.
    update_policy_already_shown(&f.policy, &r);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
}

// Taps without pause, each a second after the last full refresh: every one
// full, none held by the panel's interval, the budget never touched.
static void requests_are_full_however_soon_after_a_full_refresh(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    const air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    for (uint32_t i = 0u; i < 3u * TEST_MAX_PARTIALS; ++i) {
        fake_clock_advance(&f.clock, 1000u);
        update_policy_request(&f.policy);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
        HAC_CHECK(!d.deferred_by_min_interval);
        update_policy_commit(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), 0);
    }
}

// The budget spent by the readings and a full refresh not yet allowed: the
// readings go on partially past the budget, a request is full, and the
// readings start a fresh budget after it.
static void a_request_past_the_budget_is_full_and_starts_the_budget_over(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    float co2 = 620.0f;
    for (uint32_t i = 0u; i <= TEST_MAX_PARTIALS; ++i) {
        fake_clock_advance(&f.clock, 1000u);
        co2 += 60.0f;
        const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        update_policy_commit(&f.policy, &r, &d);
    }
    HAC_CHECK(d.partial_past_budget);

    fake_clock_advance(&f.clock, 1000u);
    const air_reading_t r = reading_at(&f, co2, 22.0f, 45.0f);
    update_policy_request(&f.policy);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK(!d.partial_past_budget && !d.full_forced_by_budget);
    update_policy_commit(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), 0);

    fake_clock_advance(&f.clock, 1000u);
    const air_reading_t moved = reading_at(&f, co2 + 60.0f, 22.0f, 45.0f);
    evaluate(&f.policy, &moved, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK(!d.partial_past_budget);
}

static void a_request_before_the_first_frame_is_the_first_frame(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    update_policy_request(&f.policy);
    const air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_FIRST_FRAME);
    update_policy_commit(&f.policy, &r, &d);
    evaluate(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);  // the first frame answered it
}

// Readings that move faster than a sensor's cycle -- every 1.2 s from just after
// a full refresh, with nothing holding a redraw to the cycle: past the budget by
// the budget again, then the redraw waits for the full refresh, which it then
// is. A request meanwhile does not wait.
static void past_the_budget_by_the_budget_again_a_redraw_waits(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);
    const uint32_t most = TEST_MAX_PARTIALS * UPDATE_POLICY_MOST_PARTIALS_PER_BUDGET;
    update_decision_t d;
    for (uint32_t i = 0u; i < most; ++i) {
        fake_clock_advance(&f.clock, 1200u);
        const air_reading_t r = reading_at(&f, (i % 2u == 0u) ? 700.0f : 620.0f, 22.0f, 45.0f);
        evaluate(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK(d.partial_past_budget == (i >= TEST_MAX_PARTIALS));
        update_policy_commit(&f.policy, &r, &d);
    }
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), (int)most);

    fake_clock_advance(&f.clock, 1200u);
    const air_reading_t moved = reading_at(&f, 900.0f, 22.0f, 45.0f);
    evaluate(&f.policy, &moved, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK(d.deferred_by_min_interval);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_CO2);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, TEST_MIN_FULL_INTERVAL_MS);  // the first frame was at 0

    update_policy_request(&f.policy);
    evaluate(&f.policy, &moved, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK(strcmp(update_policy_reason_name(d.reason), "request") == 0);
    update_policy_commit(&f.policy, &moved, &d);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), 0);
}

// What a screen of the menu's has to say stays partial beyond the budget and the former bound,
// even after the minimum full-refresh interval, and goes out at once -- not
// held to the sensor cycle (docs/adr/0038's amendment). The way to them from home and back is
// full.
static void content_stays_partial_without_a_count_limit(void)
{
    fixture_t f;
    fixture_init_with_cycle(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    update_decision_t d;
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_CHANGED, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_FIRST_FRAME);
    const air_reading_t r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    update_policy_commit(&f.policy, &r, &d);

    // Entering a second later: full at once, even with unchanged content.
    fake_clock_advance(&f.clock, 1000u);
    update_policy_request(&f.policy);
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_SAME, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK(!d.full_forced_by_budget);
    update_policy_commit(&f.policy, &r, &d);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), 0);

    // Far beyond the old bound, with enough time for full refreshes: every
    // content change still goes out partially, without a frozen screen --
    // at once, each a second after the last, well inside the sensor cycle.
    HAC_CHECK(UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS > 1000u);
    const uint32_t redraws = TEST_MAX_PARTIALS * UPDATE_POLICY_MOST_PARTIALS_PER_BUDGET * 10u;
    for (uint32_t i = 0u; i < redraws; ++i) {
        fake_clock_advance(&f.clock, 1000u);
        update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_CHANGED, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
        HAC_CHECK(!d.full_forced_by_budget);
        HAC_CHECK(!d.deferred_by_min_interval);
        HAC_CHECK(d.partial_past_budget == (i >= TEST_MAX_PARTIALS));
        HAC_CHECK(!d.held_for_redraw_interval);
        HAC_CHECK_EQ_U64(d.next_deadline_ms, f.clock.now_ms);
        update_policy_commit(&f.policy, &r, &d);
    }
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), (int)redraws);
    HAC_CHECK(f.clock.now_ms > TEST_MIN_FULL_INTERVAL_MS);  // the panel's interval passed too

    // No change means no redraw, even beyond the budget and interval.
    fake_clock_advance(&f.clock, UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS);
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_SAME, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK_EQ_U64(d.next_deadline_ms, UPDATE_POLICY_NO_DEADLINE);

    // A screen change still goes out full and resets the count. Another
    // request immediately afterwards also stays full, inside both intervals.
    for (uint32_t i = 0u; i < 2u; ++i) {
        update_policy_request(&f.policy);
        update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_SAME, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
        update_policy_commit(&f.policy, &r, &d);
        HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&f.policy), 0);
    }
}

// On a panel with no partial mode, partial-only means nothing: full, once the
// panel's minimum full-refresh interval allows it, a guard of the panel's, where
// the sensor cycle's pacing is gone (docs/adr/0038's amendment).
static void partial_only_on_a_panel_without_partials_is_full(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, 0u);
    const air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    update_policy_request(&f.policy);
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_SAME, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    update_policy_commit(&f.policy, &r, &d);

    fake_clock_advance(&f.clock, 1000u);
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_CHANGED, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    HAC_CHECK(d.deferred_by_min_interval);
    HAC_CHECK(!d.held_for_redraw_interval);
    HAC_CHECK_EQ_U64(d.next_deadline_ms,
                     f.policy.kept.last_full_refresh_ms + TEST_MIN_FULL_INTERVAL_MS);
    fake_clock_advance(&f.clock, d.next_deadline_ms - f.clock.now_ms);
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_CHANGED, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
}

// Another of the menu's screens is a partial refresh too, however many there are, with a name of
// its own in the log.
static void one_page_after_another_is_partial_and_at_once(void)
{
    fixture_t f;
    fixture_init_with_cycle(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    const air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    update_decision_t d;
    for (uint32_t i = 0u; i < 10u * TEST_MAX_PARTIALS; ++i) {
        fake_clock_advance(&f.clock, 1000u);
        update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_PAGE, &d);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_PAGE);
        HAC_CHECK(strcmp(update_policy_reason_name(d.reason), "page") == 0);
        update_policy_commit(&f.policy, &r, &d);
    }
    // What is on the glass after a flush that failed nobody knows: that takes a full one.
    update_policy_request(&f.policy);
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_PAGE, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
}

// Whoever taps on such a panel does not wait for its minute.
static void a_page_on_a_panel_without_partials_is_full_and_at_once(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, 0u);
    (void)prime(&f, 620.0f, 22.0f, 45.0f);
    fake_clock_advance(&f.clock, 1000u);
    update_decision_t d;
    update_policy_evaluate_partial_content(&f.policy, UPDATE_CONTENT_PAGE, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_PAGE);
    HAC_CHECK(!d.deferred_by_min_interval);
}

static bool moved(const fixture_t *f, const air_reading_t *r)
{
    return update_policy_readings_moved(&f->policy, r, &home_layouts[STYLE_CARDS][LAYOUT_AIR]);
}

// A screen beside home that shows the readings is told of what would redraw them there, and of
// nothing else that home shows.
static void the_readings_have_moved_as_far_as_home_would_redraw(void)
{
    fixture_t f;
    fixture_init(&f, TEST_MIN_FULL_INTERVAL_MS, TEST_MAX_PARTIALS);
    air_reading_t r = prime(&f, 620.0f, 22.0f, 45.0f);
    HAC_CHECK(!moved(&f, &r));
    r = reading_at(&f, 670.0f, 22.1f, 46.0f);  // no further than the deltas
    HAC_CHECK(!moved(&f, &r));
    r = reading_at(&f, 671.0f, 22.0f, 45.0f);
    HAC_CHECK(moved(&f, &r));
    r = reading_at(&f, 620.0f, 22.3f, 45.0f);
    HAC_CHECK(moved(&f, &r));
    r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.air.pressure_hpa.status = VAL_ERROR;
    HAC_CHECK(moved(&f, &r));
    r = reading_at(&f, 620.0f, 22.0f, 45.0f);
    r.link = LINK_NO_WIFI;
    r.power_source = POWER_SOURCE_BATTERY;
    r.touch = TOUCH_FAILED;
    HAC_CHECK(!moved(&f, &r));
}

static void limits_come_from_the_display_port(void)
{
    static port_display_t display;  // static: the unread members start zeroed
    display.min_full_refresh_interval_ms = 12345u;
    display.max_partial_refreshes_before_full = 17u;

    const update_policy_limits_t limits = update_policy_limits_from_display(&display);
    HAC_CHECK_EQ_U64(limits.min_full_refresh_interval_ms, 12345u);
    HAC_CHECK_EQ_U64(limits.max_partial_refreshes_before_full, 17u);

    // No panel to ask: refuse partial refreshes rather than guess a budget.
    const update_policy_limits_t none = update_policy_limits_from_display(NULL);
    HAC_CHECK_EQ_U64(none.max_partial_refreshes_before_full, 0u);
}

static void the_defaults_are_the_thresholds_from_the_requirements(void)
{
    const update_policy_config_t cfg = update_policy_config_default();

    HAC_CHECK_EQ_F32(cfg.co2_delta_ppm, 50.0f, 0.001f);
    HAC_CHECK_EQ_F32(cfg.temperature_delta_c, 0.2f, 0.001f);
    HAC_CHECK_EQ_F32(cfg.humidity_delta_rh, 1.0f, 0.001f);
    // ADR 0027, not a requirement.
    HAC_CHECK_EQ_F32(cfg.pressure_delta_hpa, 1.0f, 0.001f);
    // ADR 0028, not a requirement.
    HAC_CHECK_EQ_U64(cfg.settle_after_ms, 15u * 60u * 1000u);
    // ADR 0026, not a requirement.
    HAC_CHECK_EQ_F32(cfg.iaq_delta, 5.0f, 0.001f);
    HAC_CHECK_EQ_U64(cfg.min_redraw_interval_ms, 5000u);  // one sensor cycle, not a requirement
}

int main(void)
{
    HAC_RUN(first_frame_is_a_full_refresh);
    HAC_RUN(a_crossed_threshold_triggers_a_partial_refresh);
    HAC_RUN(a_threshold_not_crossed_leaves_the_panel_alone);
    HAC_RUN(the_temperature_and_humidity_thresholds_apply_too);
    HAC_RUN(the_pressure_threshold_applies_too);
    HAC_RUN(the_battery_threshold_applies_too);
    HAC_RUN(on_usb_the_battery_redraws_nothing_but_the_source_does);
    HAC_RUN(a_small_offset_held_for_the_interval_redraws);
    HAC_RUN(an_offset_that_breaks_starts_over);
    HAC_RUN(exactly_half_the_delta_is_no_offset);
    HAC_RUN(each_reading_with_a_delta_settles);
    HAC_RUN(a_redraw_for_anything_else_ends_the_offset);
    HAC_RUN(an_offset_right_after_a_redraw_is_timed_from_its_own_start);
    HAC_RUN(a_redraw_already_on_the_glass_is_done_and_costs_nothing);
    HAC_RUN(a_settle_interval_of_zero_never_redraws);
    HAC_RUN(a_reading_going_stale_redraws_once);
    HAC_RUN(a_fresh_unchanged_reading_is_never_redrawn_on_a_timer);
    HAC_RUN(with_no_number_on_the_screen_there_is_no_timer);
    HAC_RUN(the_wall_time_becoming_known_redraws_and_its_ticking_does_not);
    HAC_RUN(a_status_change_alone_reaches_the_glass);
    HAC_RUN(every_shown_quantitys_status_and_accuracy_mark_redraws);
    HAC_RUN(a_quantity_that_is_not_shown_asks_for_nothing);
    HAC_RUN(gas_resistance_beside_an_iaq_asks_for_nothing);
    HAC_RUN(another_quantity_on_the_screen_redraws);
    HAC_RUN(every_quantity_a_layout_can_show_has_a_delta);
    HAC_RUN(a_change_of_the_held_link_redraws);
    HAC_RUN(a_session_after_a_report_asks_for_no_redraw);
    HAC_RUN(only_a_report_that_caught_up_redraws);
    HAC_RUN(the_wifis_signal_asks_for_no_redraw);
    HAC_RUN(the_batterys_bars_redraw_only_on_usb);
    HAC_RUN(touch_coming_and_going_redraws);
    HAC_RUN(a_pc_coming_and_going_redraws);
    HAC_RUN(another_sign_of_the_card_redraws);
    HAC_RUN(an_iaq_moving_past_its_delta_redraws_whatever_its_band);
    HAC_RUN(a_change_of_band_alone_does_not_redraw);
    HAC_RUN(an_iaq_trembling_on_a_boundary_never_redraws);
    HAC_RUN(exactly_the_iaq_delta_does_not_redraw);
    HAC_RUN(a_slow_drift_redraws_each_time_it_passes_the_delta);
    HAC_RUN(an_excursion_past_the_delta_redraws_up_and_back);
    HAC_RUN(within_the_delta_the_frame_keeps_its_band);
    HAC_RUN(another_fields_redraw_is_the_new_iaq_baseline);
    HAC_RUN(status_and_accuracy_changes_ignore_the_iaq_delta);
    HAC_RUN(the_first_frame_requests_and_a_zero_delta);
    HAC_RUN(an_iaq_gaining_its_number_is_a_status_change);
    HAC_RUN(only_an_accuracy_change_the_screen_shows_redraws);
    HAC_RUN(the_partial_budget_forces_a_full_refresh);
    HAC_RUN(past_the_budget_it_refreshes_partially_until_a_full_refresh_is_allowed);
    HAC_RUN(a_budget_spent_exactly_waits_for_the_next_change);
    HAC_RUN(past_the_budget_data_going_stale_is_the_full_one);
    HAC_RUN(past_the_budget_with_fresh_data_the_next_change_is_the_full_one);
    HAC_RUN(a_clock_that_starts_over_holds_nothing);
    HAC_RUN(at_the_firmwares_pace_the_budget_is_passed_by_one);
    HAC_RUN(a_second_redraw_within_one_cycle_waits_for_the_cycle);
    HAC_RUN(a_status_change_waits_no_longer_than_one_cycle);
    HAC_RUN(past_the_budget_is_bounded_by_the_budget_again);
    HAC_RUN(a_panel_without_a_partial_mode_defers_until_a_full_refresh_is_allowed);
    HAC_RUN(a_panel_without_a_partial_mode_only_ever_refreshes_fully);
    HAC_RUN(an_updates_progress_waits_for_no_interval);
    HAC_RUN(a_request_goes_out_at_once_without_waiting_for_the_cycle);
    HAC_RUN(a_request_stays_due_until_a_redraw_reaches_the_panel);
    HAC_RUN(requests_are_full_however_soon_after_a_full_refresh);
    HAC_RUN(a_request_past_the_budget_is_full_and_starts_the_budget_over);
    HAC_RUN(a_request_before_the_first_frame_is_the_first_frame);
    HAC_RUN(past_the_budget_by_the_budget_again_a_redraw_waits);
    HAC_RUN(content_stays_partial_without_a_count_limit);
    HAC_RUN(partial_only_on_a_panel_without_partials_is_full);
    HAC_RUN(one_page_after_another_is_partial_and_at_once);
    HAC_RUN(a_page_on_a_panel_without_partials_is_full_and_at_once);
    HAC_RUN(the_readings_have_moved_as_far_as_home_would_redraw);
    HAC_RUN(limits_come_from_the_display_port);
    HAC_RUN(the_defaults_are_the_thresholds_from_the_requirements);
    return hac_test_summary();
}
