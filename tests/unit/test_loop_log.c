// SPDX-License-Identifier: Apache-2.0
//
// The event loop's lines as the console and the card get them:
// apps/firmware_esp32/main/loop_log.c through the board's own port_log
// (platform/esp32_t5s3/adp_log.c), both compiled from where the firmware
// compiles them. The expected lines are the board's own, copied from its logs:
// a day's log is compared with those of months before, so a name that changes
// here has to be meant.

#include "loop_log.h"

#include <stdio.h>
#include <string.h>

#include "adp_log.h"
#include "adp_power_sim.h"
#include "app/battery_gauge.h"
#include "app/power_status.h"
#include "domain/measurement.h"
#include "esp_log.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "hac_test.h"
#include "reporting/reporter.h"
#include "sensing/sensor_manager.h"

#define MINUTE_MS 60000u
#define HOUR_MS 3600000u

static fake_clock_t g_clock;
static adp_log_t g_adp_log;
static char g_lines[4096];  // what was logged since the last expect()

static sensor_manager_t g_sensors;
static adp_power_sim_t g_supply;
static power_status_t g_power;
static board_battery_burst_t g_burst;
static loop_log_t g_log;
static app_observer_t g_core_says;

// Keeps "L tag: message", without the time ESP-IDF puts between.
static int console_vprintf(const char *fmt, va_list args)
{
    char line[512];
    const int n = vsnprintf(line, sizeof(line), fmt, args);
    const char *after_time = strstr(line, ") ");
    const size_t used = strlen(g_lines);
    (void)snprintf(g_lines + used, sizeof(g_lines) - used, "%c %s", line[0],
                   (after_time != NULL) ? after_time + 2 : line);
    return n;
}

static void expect(const char *lines)
{
    if (strcmp(g_lines, lines) != 0) {
        printf("  expected:\n%s  logged:\n%s", lines, g_lines);
    }
    HAC_CHECK(strcmp(g_lines, lines) == 0);
    g_lines[0] = '\0';
}

// --- two sources as the board's BSEC image has them ----------------------------------

static hal_status_t accept(sensor_source_t *self)
{
    (void)self;
    return HAL_OK;
}

static uint32_t ready_at_once(const sensor_source_t *self)
{
    (void)self;
    return 0u;
}

static hal_status_t read_scd4x(sensor_source_t *self, sensor_sample_t *out)
{
    const uint64_t now = g_clock.now_ms;
    out->co2_ppm = measurement_ok(1293.0f, now, self->id);
    out->temperature_c = measurement_ok(23.705f, now, self->id);
    out->humidity_rh = measurement_ok(52.189f, now, self->id);
    return HAL_OK;
}

static hal_status_t read_bme68x(sensor_source_t *self, sensor_sample_t *out)
{
    const uint64_t now = g_clock.now_ms;
    out->temperature_c = measurement_ok(24.882f, now, self->id);
    out->humidity_rh = measurement_ok(48.284f, now, self->id);
    out->pressure_hpa = measurement_ok(991.912f, now, self->id);
    out->gas_resistance_ohm = measurement_status(VAL_WARMUP, now, self->id);
    out->iaq = measurement_status(VAL_WARMUP, now, self->id);
    return HAL_OK;
}

static sensor_source_t g_scd4x = {
    .name = "scd4x",
    .id = 1u,
    .caps = (sensor_caps_t)(SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY),
    .init = accept,
    .start = accept,
    .ready_in_ms = ready_at_once,
    .read = read_scd4x,
};
static sensor_source_t g_bme68x = {
    .name = "bme68x_bsec",
    .id = 2u,
    .caps = (sensor_caps_t)(SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY | SENS_CAP_PRESSURE |
                            SENS_CAP_GAS_RES | SENS_CAP_IAQ),
    .init = accept,
    .start = accept,
    .ready_in_ms = ready_at_once,
    .read = read_bme68x,
};

static const battery_curve_point_t CURVE[] = {{3300u, 0u}, {4220u, 100u}};

static air_reading_t setup(void)
{
    fake_clock_init(&g_clock);
    const port_clock_t *clock = fake_clock_port(&g_clock);
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&g_sensors, clock, NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &g_scd4x, 5000u), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &g_bme68x, 3000u), HAL_OK);
    air_reading_t reading;
    air_reading_init(&reading);
    (void)sensor_manager_poll(&g_sensors, &reading.air);

    adp_power_sim_init(&g_supply, POWER_SOURCE_USB, 4220u);
    battery_gauge_config_t gauge = battery_gauge_config_default();
    gauge.curve = CURVE;
    gauge.curve_points = sizeof(CURVE) / sizeof(CURVE[0]);
    gauge.lowest_cell_mv = 2500u;
    gauge.highest_cell_mv = 4400u;
    gauge.source_id = 3u;
    power_status_init(&g_power, adp_power_sim_port(&g_supply), &gauge);
    power_status_step(&g_power, 0u, &reading);
    g_burst = (board_battery_burst_t){.battery_mv = 4214u, .refused = 0u, .took_us = 1267u};

    loop_log_init(&g_log, adp_log_port(&g_adp_log), &g_sensors, &g_power, &g_burst);
    g_core_says = loop_log_observer(&g_log);
    g_lines[0] = '\0';
    return reading;
}

// --- the readings --------------------------------------------------------------------

#define A_MINUTES_SAMPLES                                                                 \
    "I scd4x: sample state=idle co2_ppm=1293.000 t_c=23.705 rh=52.189\n"                  \
    "I bme68x_bsec: sample state=idle t_c=24.882 rh=48.284 p_hpa=991.912 gas_ohm=warmup " \
    "iaq=warmup\n"

static void once_a_minute_the_battery_and_each_source(void)
{
    air_reading_t reading = setup();
    loop_log_reading(&g_log, &reading, 900u);
    expect("I battery: power source from=unknown to=usb\n"
           "I battery: sample source=usb state=cell percent=100.000 median_mv=4220.000 "
           "burst_mv=4214 refused=0 took_us=1267\n" A_MINUTES_SAMPLES);
    loop_log_reading(&g_log, &reading, 900u + MINUTE_MS - 1u);
    expect("");
    loop_log_reading(&g_log, &reading, 900u + MINUTE_MS);
    expect("I battery: sample source=usb state=cell percent=100.000 median_mv=4220.000 "
           "burst_mv=4214 refused=0 took_us=1267\n" A_MINUTES_SAMPLES);
}

static void a_change_of_the_supply_is_logged_when_it_comes(void)
{
    air_reading_t reading = setup();
    loop_log_reading(&g_log, &reading, 0u);
    g_lines[0] = '\0';
    reading.power_source = POWER_SOURCE_BATTERY;
    loop_log_reading(&g_log, &reading, 1000u);
    expect("I battery: power source from=usb to=battery\n");
    loop_log_reading(&g_log, &reading, 2000u);
    expect("");
}

// --- the redraws ---------------------------------------------------------------------

static void a_redraw_and_how_it_ended(void)
{
    (void)setup();
    update_decision_t d = {.action = UPDATE_PARTIAL, .reason = UPDATE_REASON_STATUS};
    app_redraw_t r = {.result = APP_REDRAW_SHOWN, .partials = 2u, .decision = &d};
    g_core_says.redraw_begins(g_core_says.ctx, &d, 1u, 275u, 182303u);
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("I event_loop: decision action=partial reason=status partials=1 forced_full=false "
           "past_budget=false held_ms=275 now_ms=182303\n");

    r.result = APP_REDRAW_ALREADY_SHOWN;
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("I event_loop: redraw skipped: the glass shows this frame already\n");

    r = (app_redraw_t){
        .result = APP_REDRAW_FAILED, .status = HAL_ERR_IO, .failures = 3u, .decision = &d};
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("E event_loop: flush failed status=2 consecutive_failures=3\n");

    r.status = HAL_OK;
    r.no_framebuffer = true;
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("E event_loop: get_framebuffer returned NULL; skipping redraw\n");
}

static void a_change_of_screen_names_who_asked(void)
{
    (void)setup();
    const input_event_t up = {.kind = INPUT_TOUCH_UP, .x = 613u, .y = 370u, .ts_ms = 148045u};
    g_core_says.tapped(g_core_says.ctx, &up, SCREEN_DIAGNOSTICS);
    expect("I event_loop: tap next=diagnostics x=613 y=370 up_ms=148045\n");

    const update_decision_t d = {.action = UPDATE_FULL, .reason = UPDATE_REASON_REQUEST};
    app_redraw_t r = {
        .result = APP_REDRAW_SHOWN,
        .decision = &d,
        .screen = {.screen_changed = true,
                   .by_tap = true,
                   .screen = SCREEN_DIAGNOSTICS,
                   .latency_ms = 1952u},
    };
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("I event_loop: screen changed screen=diagnostics by=tap latency_ms=1952 action=full "
           "partials=0\n");
    r.screen = (screen_redraw_note_t){.screen_changed = true, .screen = SCREEN_HOME};
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("I event_loop: screen changed screen=home by=timeout latency_ms=0 action=full "
           "partials=0\n");
    r.screen.screen = SCREEN_FIRMWARE_UPDATE;
    g_core_says.redraw_ended(g_core_says.ctx, &r);
    expect("I event_loop: screen changed screen=firmware_update by=firmware latency_ms=0 "
           "action=full partials=0\n");
}

static void a_deferral_says_until_when(void)
{
    (void)setup();
    const update_decision_t d = {
        .action = UPDATE_NONE, .reason = UPDATE_REASON_CO2, .next_deadline_ms = 61800u};
    g_core_says.redraw_deferred(g_core_says.ctx, &d, 20000u);
    expect("I event_loop: deferred: panel minimum full-refresh interval not elapsed reason=co2 "
           "now_ms=20000 next_deadline_abs_ms=61800 next_deadline_in_ms=41800\n");
}

static void the_first_frame(void)
{
    (void)setup();
    loop_log_first_frame(&g_log, true, 2785u);
    expect("I event_loop: first frame over now_ms=2785 shown=true\n");
}

// --- the network ---------------------------------------------------------------------

static void what_the_reporter_published(void)
{
    (void)setup();
    static reporter_t r;
    memset(&r, 0, sizeof(r));
    const reporter_note_t quiet = {.session = 1u};
    g_core_says.reported(g_core_says.ctx, &r, &quiet, 1000u);
    expect("");

    const reporter_note_t start = {
        .session = 1u, .online_published = true, .discovery_published = 9u};
    g_core_says.reported(g_core_says.ctx, &r, &start, 18489u);
    expect("I event_loop: published online=true discovery=9 session=1 now_ms=18489\n");

    const reporter_note_t state = {
        .session = 1u, .state_published = true, .reason = PUBLISH_REASON_HEARTBEAT};
    g_core_says.reported(g_core_says.ctx, &r, &state, 78489u);
    expect("");  // a DEBUG line, one a minute: not for the card
}

// Differences since the last such line, the first an hour after the first step.
static void the_hours_counts(void)
{
    (void)setup();
    static reporter_t r;
    memset(&r, 0, sizeof(r));
    const reporter_note_t quiet = {.session = 1u};
    r.state_messages = 5u;
    r.discovery_messages = 9u;
    r.sessions = 1u;
    g_core_says.reported(g_core_says.ctx, &r, &quiet, 1000u);
    r.state_messages += 63u;
    r.state_by_reason[PUBLISH_REASON_HEARTBEAT] += 56u;
    g_core_says.reported(g_core_says.ctx, &r, &quiet, 1000u + HOUR_MS - 1u);
    expect("");
    g_core_says.reported(g_core_says.ctx, &r, &quiet, 1000u + HOUR_MS);
    expect("I event_loop: published in the hour state=63 heartbeats=56 discovery=0 sessions=0 "
           "lost=0 refused=0\n");

    r.sessions_lost = 1u;
    r.sessions = 2u;
    r.refusals = 4u;
    r.discovery_messages += 9u;
    g_core_says.reported(g_core_says.ctx, &r, &quiet, 1000u + 2u * HOUR_MS + 700u);
    expect("I event_loop: published in the hour state=0 heartbeats=0 discovery=9 sessions=1 "
           "lost=1 refused=4\n");
    // An hour after the line was due, not after it came.
    g_core_says.reported(g_core_says.ctx, &r, &quiet, 1000u + 3u * HOUR_MS);
    expect("I event_loop: published in the hour state=0 heartbeats=0 discovery=0 sessions=0 "
           "lost=0 refused=0\n");
}

static void the_link_on_the_screen(void)
{
    (void)setup();
    g_core_says.link_changed(g_core_says.ctx, LINK_ONLINE, 2u, 78552u);
    expect("I event_loop: link on the screen shown=online changes=2 now_ms=78552\n");
}

int main(void)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    (void)esp_log_set_vprintf(console_vprintf);
    adp_log_init(&g_adp_log);
    HAC_RUN(once_a_minute_the_battery_and_each_source);
    HAC_RUN(a_change_of_the_supply_is_logged_when_it_comes);
    HAC_RUN(a_redraw_and_how_it_ended);
    HAC_RUN(a_change_of_screen_names_who_asked);
    HAC_RUN(a_deferral_says_until_when);
    HAC_RUN(the_first_frame);
    HAC_RUN(what_the_reporter_published);
    HAC_RUN(the_hours_counts);
    HAC_RUN(the_link_on_the_screen);
    fake_rtos_stop();
    return hac_test_summary();
}
