// SPDX-License-Identifier: Apache-2.0
//
// Days on a battery, every wait of the core's loop that may be a deep sleep being
// one (docs/adr/0051-what-survives-a-deep-sleep.md): the RAM is wiped, the clock
// jumps, and everything is set up again as a boot does it. The board's own sensor
// drivers run over the device models, which stay powered, as the glass does.
//
// What they are held to is the same day of a device that never sleeps: the same
// readings and the same redraws at the same moments, and the same picture after
// each. Whatever a module forgets to keep shows here as a difference.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "adp_power_sim.h"
#include "adp_storage_host.h"
#include "app/app_core.h"
#include "app/persisted_state.h"
#include "app/power_status.h"
#include "bme68x_limits.h"
#include "bme68x_source.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "fake_clock.h"
#include "fake_device.h"
#include "hac_test.h"
#include "i2c_models/bme680_model.h"
#include "i2c_models/scd41_model.h"
#include "scd4x_source.h"
#include "scenario_world.h"
#include "sensing/sensor_manager.h"

#define HOUR_MS 3600000u
#define DAY_MS 86400000u

// The sensors' own addresses (SCD4x datasheet Table 8; BME680 datasheet 6.2, SDO
// high), the ids this file's.
#define SCD41_ADDR 0x62u
#define BME680_ADDR 0x77u
#define CO2_ID 1u
#define ENV_ID 2u
#define BATTERY_ID 3u

// docs/phase-5-plan.md: what the sensors are read at on a battery.
#define CYCLE_MS 300000u

// 2026-12-23T00:00:00Z: the footer has a time, and it passes midnight.
#define WALL_START_MS 1798070400000u

// A cell run down in the day, so that the gauge has something to follow.
#define FULL_CELL_MV 4150u
#define CELL_MV_PER_HOUR 20u

#define WIPED 0xA5

#define READINGS_MAX 4096u
#define REDRAWS_MAX 1024u

// --- what is there whether the chip is on or not -----------------------------------

static adp_clock_virtual_t g_clock;
static adp_i2c_fake_t g_bus;
static scd41_model_t g_scd41_model;
static bme680_model_t g_bme680_model;
static scenario_world_t g_world;
static adp_power_sim_t g_supply;
static adp_storage_host_t g_storage;
static fake_clock_t g_panel_clock;  // the panel's own: a refresh takes the core no time
static fake_panel_t g_panel;

// --- what its RAM holds ------------------------------------------------------------

static struct {
    scd4x_source_t scd4x;
    bme68x_source_t bme68x;
    sensor_manager_t sensors;
    power_status_t power;
    time_zone_t zone;
    persisted_state_t sleep_room;
    uint8_t glass_pixels[FAKE_PANEL_BYTES];
    app_core_t core;
} g_ram;

// --- what a day was -----------------------------------------------------------------

typedef struct {
    uint64_t at_ms;
    air_reading_t reading;
} reading_note_t;

typedef struct {
    uint64_t at_ms;
    update_action_t action;
    app_redraw_result_t result;
    uint32_t glass;  // a sum of what the panel shows after it
} redraw_note_t;

typedef struct {
    reading_note_t readings[READINGS_MAX];
    size_t reading_count;
    redraw_note_t redraws[REDRAWS_MAX];
    size_t redraw_count;
    uint32_t samples;
    uint32_t failures;
    uint32_t sleeps;
    uint64_t asleep_ms;
    uint32_t stayed[APP_SLEEP_NOT_STORED + 1];
} day_t;

typedef struct {
    uint32_t from_hour;
    uint32_t to_hour;
} stuck_t;

static day_t g_awake;
static day_t g_asleep;
static day_t *g_day;

static uint64_t now_ms(void)
{
    const port_clock_t *clock = adp_clock_virtual_port(&g_clock);
    return clock->now_ms(clock);
}

static uint32_t sum_of(const uint8_t *bytes, size_t count)
{
    uint32_t hash = 2166136261u;  // FNV-1a
    for (size_t i = 0u; i < count; ++i) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

static void on_reading(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t at_ms)
{
    (void)ctx;
    for (size_t i = 0u; i < event_count; ++i) {
        g_day->samples += events[i].failed ? 0u : 1u;
        g_day->failures += events[i].failed ? 1u : 0u;
    }
    HAC_CHECK(g_day->reading_count < READINGS_MAX);
    if (g_day->reading_count < READINGS_MAX) {
        reading_note_t *n = &g_day->readings[g_day->reading_count++];
        n->at_ms = at_ms;
        n->reading = *reading;
    }
}

static void redraw_ended(void *ctx, const app_redraw_t *r)
{
    (void)ctx;
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK(g_day->redraw_count < REDRAWS_MAX);
    if (g_day->redraw_count < REDRAWS_MAX) {
        redraw_note_t *n = &g_day->redraws[g_day->redraw_count++];
        n->at_ms = now_ms();
        n->action = r->decision->action;
        n->result = r->result;
        n->glass = sum_of(g_panel.glass, FAKE_PANEL_BYTES);
    }
}

// --- the composition ----------------------------------------------------------------

static void power_on(void)
{
    char co2[512];
    char env[512];
    (void)snprintf(co2, sizeof(co2), "%s/co2_spike_meeting.csv", HAC_SCENARIOS_DIR);
    (void)snprintf(env, sizeof(env), "%s/normal_day.csv", HAC_SCENARIOS_DIR);
    adp_clock_virtual_init(&g_clock, 1.0);
    adp_clock_virtual_set_wall(&g_clock, WALL_START_MS);
    adp_i2c_fake_init(&g_bus, &g_clock);
    scd41_model_init(&g_scd41_model, 0u);
    bme680_model_init(&g_bme680_model, 0u);
    HAC_CHECK(adp_i2c_fake_attach(&g_bus, SCD41_ADDR, scd41_model_port(&g_scd41_model)));
    HAC_CHECK(adp_i2c_fake_attach(&g_bus, BME680_ADDR, bme680_model_port(&g_bme680_model)));
    HAC_CHECK_EQ_INT(scenario_world_init(&g_world, co2, env, true, HAC_BME68X_SELF_HEATING_C),
                     HAL_OK);
    scenario_world_attach(&g_world, &g_scd41_model, &g_bme680_model);
    adp_power_sim_init(&g_supply, POWER_SOURCE_BATTERY, FULL_CELL_MV);
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    fake_clock_init(&g_panel_clock);
    fake_panel_init(&g_panel, &g_panel_clock);
}

static void set_up_sensors(void)
{
    const port_clock_t *clock = adp_clock_virtual_port(&g_clock);
    const scd4x_source_config_t co2 = {
        .bus = adp_i2c_fake_port(&g_bus),
        .clock = clock,
        .address = SCD41_ADDR,
        .id = CO2_ID,
        .mode = SCD4X_MODE_SINGLE_SHOT,
    };
    const bme68x_source_config_t env = {
        .bus = adp_i2c_fake_port(&g_bus),
        .clock = clock,
        .address = BME680_ADDR,
        .id = ENV_ID,
    };
    HAC_CHECK_EQ_INT(scd4x_source_setup(&g_ram.scd4x, &co2), HAL_OK);
    HAC_CHECK_EQ_INT(bme68x_source_setup(&g_ram.bme68x, &env), HAL_OK);
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&g_ram.sensors, clock, NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_ram.sensors, &g_ram.scd4x.port, CYCLE_MS), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_ram.sensors, &g_ram.bme68x.port, CYCLE_MS), HAL_OK);
    static const uint8_t prefer_env[] = {ENV_ID, CO2_ID};
    (void)sensor_manager_set_priority(&g_ram.sensors, QUANTITY_TEMPERATURE, prefer_env, 2u);
    (void)sensor_manager_set_priority(&g_ram.sensors, QUANTITY_HUMIDITY, prefer_env, 2u);
}

static void set_up_power(void)
{
    static const battery_curve_point_t k_curve[] = {{3300u, 0u}, {4200u, 100u}};
    battery_gauge_config_t cfg = battery_gauge_config_default();
    cfg.curve = k_curve;
    cfg.curve_points = sizeof(k_curve) / sizeof(k_curve[0]);
    cfg.lowest_cell_mv = 2500u;
    cfg.highest_cell_mv = 4400u;
    cfg.source_id = BATTERY_ID;
    power_status_init(&g_ram.power, adp_power_sim_port(&g_supply), &cfg);
}

// Everything that a boot of the chip does, in the board's order.
static void boot(bool sleeps)
{
    set_up_sensors();
    set_up_power();
    g_ram.zone = time_zone_eu(120);
    const app_core_deps_t deps = {
        .clock = adp_clock_virtual_port(&g_clock),
        .display = &g_panel.port,
        .zone = &g_ram.zone,
        .sensors = &g_ram.sensors,
        .power = &g_ram.power,
        .glass_pixels = g_ram.glass_pixels,
        .glass_pixels_size = sizeof(g_ram.glass_pixels),
        .storage = sleeps ? adp_storage_host_port(&g_storage) : NULL,
        .sleep_room = sleeps ? &g_ram.sleep_room : NULL,
        .observer = {.redraw_ended = redraw_ended},
        .hooks = {.ctx = &g_panel, .on_reading = on_reading, .around_redraw = fake_panel_supply},
    };
    const app_core_config_t cfg = app_core_config_default();
    HAC_CHECK_EQ_INT(app_core_init(&g_ram.core, &deps, &cfg), HAL_OK);
}

static void sleep_until(uint64_t wake_ms)
{
    // The Sensirion HAL's one instance is a static in its driver, which a reset takes
    // with the rest.
    g_ram.scd4x.port.deinit(&g_ram.scd4x.port);
    memset(&g_ram, WIPED, sizeof(g_ram));
    fake_panel_restart(&g_panel);
    g_day->sleeps++;
    g_day->asleep_ms += wake_ms - now_ms();
    adp_clock_virtual_advance(&g_clock, wake_ms - now_ms());
}

// From power-on for `length_ms`, the bus stuck through the hours given.
static void run_day(day_t *day, bool sleeps, uint64_t length_ms, stuck_t stuck)
{
    memset(day, 0, sizeof(*day));
    g_day = day;
    power_on();
    memset(&g_ram, WIPED, sizeof(g_ram));
    boot(sleeps);
    while (now_ms() < length_ms) {
        const uint32_t hour = (uint32_t)(now_ms() / HOUR_MS);
        adp_power_sim_set(&g_supply, POWER_SOURCE_BATTERY,
                          (uint16_t)(FULL_CELL_MV - hour * CELL_MV_PER_HOUR));
        adp_i2c_fake_hold_scl(&g_bus, hour >= stuck.from_hour && hour < stuck.to_hour);
        const uint64_t due = app_core_step(&g_ram.core);
        uint64_t wake_ms = 0u;
        const app_sleep_t sleep = app_core_prepare_sleep(&g_ram.core, &wake_ms);
        day->stayed[sleep]++;
        if (sleep == APP_SLEEP_READY) {
            HAC_CHECK_EQ_U64(wake_ms, due);
            sleep_until(wake_ms);
            boot(sleeps);
        } else if (due > now_ms()) {
            adp_clock_virtual_advance(&g_clock, due - now_ms());
        }
    }
    g_ram.scd4x.port.deinit(&g_ram.scd4x.port);
    scenario_world_dispose(&g_world);
}

// --- the comparison -----------------------------------------------------------------

static bool same_measurement(const measurement_f32_t *a, const measurement_f32_t *b)
{
    return a->status == b->status && a->ts_ms == b->ts_ms && a->source_id == b->source_id &&
           a->accuracy == b->accuracy && memcmp(&a->value, &b->value, sizeof(a->value)) == 0;
}

static bool same_reading(const air_reading_t *a, const air_reading_t *b)
{
    bool same = a->power_source == b->power_source && a->link == b->link &&
                a->wall_time_ms == b->wall_time_ms &&
                same_measurement(&a->battery_percent, &b->battery_percent) &&
                same_measurement(&a->battery_mv, &b->battery_mv);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        same = same && same_measurement(&a->air.by_quantity[q], &b->air.by_quantity[q]);
    }
    return same;
}

static void check_the_days_are_the_same(const day_t *a, const day_t *b)
{
    HAC_CHECK_EQ_U64(a->reading_count, b->reading_count);
    HAC_CHECK_EQ_INT(a->samples, b->samples);
    HAC_CHECK_EQ_INT(a->failures, b->failures);
    for (size_t i = 0u; i < a->reading_count && i < b->reading_count; ++i) {
        const bool same = a->readings[i].at_ms == b->readings[i].at_ms &&
                          same_reading(&a->readings[i].reading, &b->readings[i].reading);
        HAC_CHECK(same);
        if (!same) {
            printf("  the readings part at the %zu-th, %llu ms and %llu ms\n", i,
                   (unsigned long long)a->readings[i].at_ms,
                   (unsigned long long)b->readings[i].at_ms);
            break;  // one tells enough
        }
    }
    HAC_CHECK_EQ_U64(a->redraw_count, b->redraw_count);
    for (size_t i = 0u; i < a->redraw_count && i < b->redraw_count; ++i) {
        HAC_CHECK_EQ_U64(a->redraws[i].at_ms, b->redraws[i].at_ms);
        HAC_CHECK_EQ_INT(a->redraws[i].action, b->redraws[i].action);
        HAC_CHECK_EQ_INT(a->redraws[i].result, b->redraws[i].result);
        HAC_CHECK_EQ_U64(a->redraws[i].glass, b->redraws[i].glass);
    }
}

static void report(const char *what, const day_t *d, uint64_t length_ms)
{
    size_t fulls = 0u;
    for (size_t i = 0u; i < d->redraw_count; ++i) {
        fulls += (d->redraws[i].action == UPDATE_FULL) ? 1u : 0u;
    }
    printf("  %s: %u sleeps, asleep %.1f %% of the time, %u samples, %u failures, %zu redraws, "
           "%zu of them full\n",
           what, d->sleeps, 100.0 * (double)d->asleep_ms / (double)length_ms, d->samples,
           d->failures, d->redraw_count, fulls);
}

// --- the days -------------------------------------------------------------------------

static void a_day_asleep_is_a_day_awake(void)
{
    const stuck_t never = {0u, 0u};
    run_day(&g_awake, false, DAY_MS, never);
    run_day(&g_asleep, true, DAY_MS, never);
    report("a day on a battery", &g_asleep, DAY_MS);
    check_the_days_are_the_same(&g_awake, &g_asleep);

    HAC_CHECK_EQ_INT(g_awake.sleeps, 0);
    HAC_CHECK_EQ_INT(g_asleep.sleeps, DAY_MS / CYCLE_MS);  // one a cycle
    HAC_CHECK(g_asleep.asleep_ms > DAY_MS / 100u * 95u);
    HAC_CHECK_EQ_INT(g_asleep.failures, 0);
    HAC_CHECK(g_asleep.redraw_count > 24u);
    // The SCD41 measured once a cycle, and was never started over.
    HAC_CHECK_EQ_INT(g_asleep.samples, 2u * (DAY_MS / CYCLE_MS));
}

// Two hours with nothing answering on the bus: the attempts at a doubling backoff,
// the errors on the screen and the coming back, all across the sleeps between.
static void hours_with_a_stuck_bus_are_the_same_too(void)
{
    const uint64_t length_ms = 6u * HOUR_MS;
    const stuck_t stuck = {2u, 4u};
    run_day(&g_awake, false, length_ms, stuck);
    run_day(&g_asleep, true, length_ms, stuck);
    report("six hours, two of them with a stuck bus", &g_asleep, length_ms);
    check_the_days_are_the_same(&g_awake, &g_asleep);
    HAC_CHECK(g_asleep.failures > 0u);
    HAC_CHECK(g_asleep.sleeps > length_ms / CYCLE_MS);
    const air_reading_t *last = &g_asleep.readings[g_asleep.reading_count - 1u].reading;
    HAC_CHECK_EQ_INT(last->air.co2_ppm.status, VAL_OK);
    HAC_CHECK_EQ_INT(last->air.temperature_c.status, VAL_OK);
}

int main(void)
{
    HAC_RUN(a_day_asleep_is_a_day_awake);
    HAC_RUN(hours_with_a_stuck_bus_are_the_same_too);
    return hac_test_summary();
}
