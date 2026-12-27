// SPDX-License-Identifier: Apache-2.0

#include "battery_rig.h"

#include <stdio.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "adp_net_sim.h"
#include "adp_power_sim.h"
#include "adp_storage_host.h"
#include "adp_telemetry_loopback.h"
#include "app/persisted_state.h"
#include "app/power_status.h"
#include "bme68x_limits.h"
#include "bme68x_source.h"
#include "domain/civil_time.h"
#include "fake_clock.h"
#include "fake_device.h"
#include "hac_test.h"
#include "i2c_models/bme680_model.h"
#include "i2c_models/scd41_model.h"
#include "reporting/topics.h"
#include "scd4x_source.h"
#include "scenario_world.h"
#include "sensing/sensor_manager.h"

// The sensors' own addresses (SCD4x datasheet Table 8; BME680 datasheet 6.2, SDO
// high), the ids this file's.
#define SCD41_ADDR 0x62u
#define BME680_ADDR 0x77u
#define CO2_ID 1u
#define ENV_ID 2u
#define BATTERY_ID 3u

// 2026-12-23T00:00:00Z: the status bar has a time, and it passes midnight.
#define WALL_START_MS 1798070400000u

#define PRESSURE_HPA 1013.2f
#define GAS_OHM 180000.0f

#define WIPED 0xA5
#define STILL_MAX 20u  // steps in a row without the clock moving: a loop that spins

// --- what is there whether the chip is on or not -----------------------------------

static battery_rig_config_t g_cfg;
static battery_rig_day_t *g_day;
static adp_clock_virtual_t g_clock;
static adp_i2c_fake_t g_bus;
static scd41_model_t g_scd41_model;
static bme680_model_t g_bme680_model;
static scenario_world_t g_world;
static adp_power_sim_t g_supply;
static adp_storage_host_t g_storage;
static fake_clock_t g_panel_clock;  // the panel's own: a refresh takes the core no time
static fake_panel_t g_panel;
static adp_net_sim_t g_net;
static loopback_broker_t g_broker;
static mqtt_topics_t g_topics;
static adp_telemetry_loopback_t g_home_assistant;
static bool g_asleep;
static uint64_t g_wake_ms;
static power_mode_t g_mode;

// Its client is an adapter's, which holds nothing between two sessions:
// check_the_radio_is_off().
static adp_telemetry_loopback_t g_client;

// --- what its RAM holds ------------------------------------------------------------

static struct {
    scd4x_source_t scd4x;
    bme68x_source_t bme68x;
    sensor_manager_t sensors;
    power_status_t power;
    reporter_t reporter;
    time_zone_t zone;
    persisted_state_t sleep_room;
    uint8_t glass_pixels[FAKE_PANEL_BYTES];
    app_core_t core;
    uint64_t due_ms;  // the loop's: when the core wants its next step
    bool woken;       // the client has news
} g_ram;

uint64_t battery_rig_now_ms(void)
{
    const port_clock_t *clock = adp_clock_virtual_port(&g_clock);
    return clock->now_ms(clock);
}

// --- what a day was -----------------------------------------------------------------

static bool on_battery(void)
{
    return g_supply.source == POWER_SOURCE_BATTERY;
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
    energy_meter_samples(&g_day->meter, events, event_count);
    for (size_t i = 0u; i < event_count; ++i) {
        g_day->failures += events[i].failed ? 1u : 0u;
    }
    HAC_CHECK(g_day->reading_count < BATTERY_RIG_READINGS_MAX);
    if (g_day->reading_count < BATTERY_RIG_READINGS_MAX) {
        battery_rig_reading_t *n = &g_day->readings[g_day->reading_count++];
        n->at_ms = at_ms;
        n->reading = *reading;
    }
}

static void redraw_ended(void *ctx, const app_redraw_t *r)
{
    (void)ctx;
    HAC_CHECK(r->result == APP_REDRAW_FAILED || fake_panel_shows_the_last_frame(&g_panel));
    energy_meter_redrawn(&g_day->meter, r);
    HAC_CHECK(g_day->redraw_count < BATTERY_RIG_REDRAWS_MAX);
    if (g_day->redraw_count < BATTERY_RIG_REDRAWS_MAX) {
        battery_rig_redraw_t *n = &g_day->redraws[g_day->redraw_count++];
        n->at_ms = battery_rig_now_ms();
        n->action = r->decision->action;
        n->result = r->result;
        n->glass = sum_of(g_panel.glass, FAKE_PANEL_BYTES);
    }
}

static void paced(void *ctx, const duty_cycle_note_t *note, uint64_t now_ms)
{
    (void)ctx;
    (void)now_ms;
    energy_meter_paced(&g_day->meter, note);
    g_day->looks_that_found += note->moved ? 1u : 0u;
    g_day->extra_measurements += (note->extra == POWER_EXTRA_MEASUREMENT) ? 1u : 0u;
}

static void reported(void *ctx, const reporter_t *reporter, const reporter_note_t *note,
                     uint64_t now_ms)
{
    (void)ctx;
    (void)reporter;
    energy_meter_reported(&g_day->meter, note, now_ms);
    g_day->failed_reports += (note->report_ended && note->outcome != LINK_SENT) ? 1u : 0u;
}

static void broker_took(void *ctx, loopback_event_t event, const char *client_id,
                        const loopback_message_t *msg, uint64_t at_ms)
{
    (void)ctx;
    (void)client_id;
    (void)at_ms;
    if (event == LOOPBACK_EVENT_WILL) {
        g_day->wills++;
    }
    if (event == LOOPBACK_EVENT_MESSAGE) {
        g_day->states += (strcmp(msg->topic, g_topics.state) == 0) ? 1u : 0u;
        g_day->discovery += (strstr(msg->topic, "/config") != NULL) ? 1u : 0u;
    }
}

// --- the room of a test's -------------------------------------------------------------

static void scd41_measures(void *ctx, uint64_t at_ms, scd41_model_reading_t *out)
{
    (void)ctx;
    const battery_rig_air_t air = g_cfg.room(at_ms);
    out->co2_ppm = air.co2_ppm;
    out->temperature_c = air.temperature_c;
    out->humidity_rh = air.humidity_rh;
}

static void bme680_measures(void *ctx, uint64_t at_ms, bme680_model_reading_t *out)
{
    (void)ctx;
    const battery_rig_air_t air = g_cfg.room(at_ms);
    out->temperature_c = air.temperature_c + HAC_BME68X_SELF_HEATING_C;
    out->humidity_rh = air.humidity_rh;
    out->pressure_hpa = PRESSURE_HPA;
    out->gas_resistance_ohm = GAS_OHM;
}

static void make_the_room(void)
{
    if (g_cfg.room != NULL) {
        scd41_model_set_reading(&g_scd41_model, scd41_measures, NULL);
        g_scd41_model.shot_colder_c = SCD41_MODEL_SHOT_COLDER_C;
        bme680_model_set_reading(&g_bme680_model, bme680_measures, NULL);
        return;
    }
    char co2[512];
    char env[512];
    (void)snprintf(co2, sizeof(co2), "%s/co2_spike_meeting.csv", HAC_SCENARIOS_DIR);
    (void)snprintf(env, sizeof(env), "%s/normal_day.csv", HAC_SCENARIOS_DIR);
    HAC_CHECK_EQ_INT(scenario_world_init(&g_world, co2, env, true, HAC_BME68X_SELF_HEATING_C),
                     HAL_OK);
    scenario_world_attach(&g_world, &g_scd41_model, &g_bme680_model);
}

// --- the composition ----------------------------------------------------------------

static void client_has_news(void *ctx)
{
    (void)ctx;
    g_ram.woken = true;
}

static void set_up_sensors(void)
{
    const port_clock_t *clock = adp_clock_virtual_port(&g_clock);
    const scd4x_source_config_t co2 = {
        .bus = adp_i2c_fake_port(&g_bus),
        .clock = clock,
        .address = SCD41_ADDR,
        .id = CO2_ID,
        .mode = SCD4X_MODE_PERIODIC,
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
    (void)sensor_manager_add(&g_ram.sensors, &g_ram.scd4x.port, SENSOR_MANAGER_DEFAULT_INTERVAL_MS);
    (void)sensor_manager_add(&g_ram.sensors, &g_ram.bme68x.port,
                             SENSOR_MANAGER_DEFAULT_INTERVAL_MS);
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

static void set_up_reporter(void)
{
    reporter_deps_t deps = {
        .telemetry = adp_telemetry_loopback_port(&g_client),
        .net = adp_net_sim_port(&g_net),
        .topics = &g_topics,
    };
    deps.discovery.device.name = "Battery";
    deps.discovery.caps =
        (sensor_caps_t)((unsigned)g_ram.scd4x.port.caps | (unsigned)g_ram.bme68x.port.caps);
    deps.discovery.has_rssi = true;
    deps.discovery.has_battery = true;
    deps.discovery.has_power_source = true;
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g_ram.reporter, &deps, &cfg), HAL_OK);
}

// Everything that a boot of the chip does, in the board's order.
static void boot(void)
{
    set_up_sensors();
    set_up_power();
    set_up_reporter();
    g_ram.woken = false;
    g_ram.due_ms = 0u;
    g_ram.zone = time_zone_eu(120);
    const app_core_deps_t deps = {
        .clock = adp_clock_virtual_port(&g_clock),
        .display = &g_panel.port,
        .zone = &g_ram.zone,
        .sensors = &g_ram.sensors,
        .power = &g_ram.power,
        .reporter = g_cfg.reports ? &g_ram.reporter : NULL,
        .glass_pixels = g_ram.glass_pixels,
        .glass_pixels_size = sizeof(g_ram.glass_pixels),
        .storage = adp_storage_host_port(&g_storage),
        .sleep_room = &g_ram.sleep_room,
        .observer = {.redraw_ended = redraw_ended, .paced = paced, .reported = reported},
        .hooks = {.ctx = &g_panel, .on_reading = on_reading, .around_redraw = fake_panel_supply},
    };
    const app_core_config_t cfg = app_core_config_default();
    HAC_CHECK_EQ_INT(app_core_init(&g_ram.core, &deps, &cfg), HAL_OK);
}

static void set_up_the_broker(void)
{
    const port_clock_t *clock = adp_clock_virtual_port(&g_clock);
    adp_net_sim_init(&g_net, clock);
    loopback_broker_init(&g_broker, clock);
    loopback_broker_set_tap(&g_broker, broker_took, NULL);
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g_client, &g_broker), HAL_OK);
    adp_telemetry_loopback_set_waker(&g_client, client_has_news, NULL);
    adp_net_sim_set_listener(&g_net, adp_telemetry_loopback_net_listener, &g_client);
    HAC_CHECK_EQ_INT(
        mqtt_topics_init(&g_topics, "homeair", "battery", MQTT_DISCOVERY_PREFIX_DEFAULT), HAL_OK);
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g_home_assistant, &g_broker), HAL_OK);
}

void battery_rig_begin(const battery_rig_config_t *cfg, battery_rig_day_t *day)
{
    g_cfg = *cfg;
    g_day = day;
    memset(day, 0, sizeof(*day));
    energy_meter_init(&day->meter, CO2_ID);
    energy_meter_supply(&day->meter, POWER_SOURCE_BATTERY);
    adp_clock_virtual_init(&g_clock, 1.0);
    adp_clock_virtual_set_wall(&g_clock, WALL_START_MS);
    adp_i2c_fake_init(&g_bus, &g_clock);
    scd41_model_init(&g_scd41_model, 0u);
    bme680_model_init(&g_bme680_model, 0u);
    HAC_CHECK(adp_i2c_fake_attach(&g_bus, SCD41_ADDR, scd41_model_port(&g_scd41_model)));
    HAC_CHECK(adp_i2c_fake_attach(&g_bus, BME680_ADDR, bme680_model_port(&g_bme680_model)));
    make_the_room();
    adp_power_sim_init(&g_supply, POWER_SOURCE_BATTERY, BATTERY_RIG_CELL_MV);
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    HAC_CHECK_EQ_INT(settings_save(adp_storage_host_port(&g_storage), &cfg->settings), HAL_OK);
    fake_clock_init(&g_panel_clock);
    fake_panel_init(&g_panel, &g_panel_clock);
    set_up_the_broker();
    g_asleep = false;
    memset(&g_ram, WIPED, sizeof(g_ram));
    boot();
    if (cfg->reports) {
        // The composition's, once: from its first report on the reporter asks for it.
        (void)g_net.port.up(&g_net.port);
    }
}

void battery_rig_end(void)
{
    if (!g_asleep) {
        g_ram.scd4x.port.deinit(&g_ram.scd4x.port);
    }
    if (g_cfg.room == NULL) {
        scenario_world_dispose(&g_world);
    }
    HAC_CHECK_EQ_INT(g_day->verdicts[APP_SLEEP_NOT_STORED], 0);
    HAC_CHECK_EQ_INT(g_broker.retained_overflow, 0);
    g_day = NULL;
}

// --- the sleep ------------------------------------------------------------------------

// Nothing on the air, and nothing in the adapters that the sleep would lose.
static void check_the_radio_is_off(void)
{
    HAC_CHECK(!g_net.wanted);
    HAC_CHECK(!g_client.connected && !g_client.attempting);
    HAC_CHECK_EQ_U64(g_client.out_count, 0u);
    HAC_CHECK_EQ_U64(g_client.in_count, 0u);
}

static void fall_asleep(uint64_t wake_ms)
{
    if (g_cfg.reports) {
        check_the_radio_is_off();
    }
    g_mode = g_ram.core.duty.policy.kept.mode;
    g_wake_ms = wake_ms;
    g_asleep = true;
    if (g_cfg.keeps_its_ram) {
        return;
    }
    // The Sensirion HAL's one instance is a static in its driver, which a reset takes
    // with the rest.
    g_ram.scd4x.port.deinit(&g_ram.scd4x.port);
    memset(&g_ram, WIPED, sizeof(g_ram));
    fake_panel_restart(&g_panel);
}

static void wake_up(void)
{
    g_asleep = false;
    energy_meter_woke(&g_day->meter);
    if (g_cfg.keeps_its_ram) {
        sensor_manager_stay_awake(&g_ram.sensors);
        g_ram.due_ms = 0u;
        return;
    }
    boot();
}

static uint64_t earlier(uint64_t a, uint64_t b)
{
    return (a < b) ? a : b;
}

static void pass_until(uint64_t at_ms)
{
    const uint64_t now_ms = battery_rig_now_ms();
    if (at_ms <= now_ms) {
        return;
    }
    g_day->asleep_ms += g_asleep ? at_ms - now_ms : 0u;
    energy_meter_time(&g_day->meter, at_ms - now_ms);
    adp_clock_virtual_advance(&g_clock, at_ms - now_ms);
}

// --- the loop -------------------------------------------------------------------------

// One step if anything calls for it, and the wait after it: for the core, the network
// or the broker, or asleep.
static void live(uint64_t end_ms)
{
    const uint64_t now_ms = battery_rig_now_ms();
    loopback_broker_service(&g_broker);
    if (now_ms >= adp_net_sim_next_ms(&g_net)) {
        (void)g_net.port.state(&g_net.port);  // it moves on when it is asked
        g_ram.woken = true;
    }
    if (now_ms < g_ram.due_ms && !g_ram.woken) {
        pass_until(
            earlier(earlier(g_ram.due_ms, end_ms),
                    earlier(adp_net_sim_next_ms(&g_net), loopback_broker_next_ms(&g_broker))));
        return;
    }
    g_ram.woken = false;
    g_ram.due_ms = app_core_step(&g_ram.core);
    // What the drivers waited for while it stepped.
    energy_meter_time(&g_day->meter, battery_rig_now_ms() - now_ms);
    uint64_t wake_ms = 0u;
    const app_sleep_t verdict = app_core_prepare_sleep(&g_ram.core, &wake_ms);
    g_day->verdicts[verdict]++;
    if (verdict == APP_SLEEP_READY) {
        fall_asleep(wake_ms);
    }
}

void battery_rig_run_until(uint64_t end_ms)
{
    uint32_t still = 0u;
    while (battery_rig_now_ms() < end_ms && still < STILL_MAX) {
        const uint64_t before = battery_rig_now_ms();
        if (!g_asleep) {
            live(end_ms);
        } else if (before >= g_wake_ms || !on_battery()) {
            wake_up();
        } else {
            pass_until(earlier(g_wake_ms, end_ms));
        }
        still = (battery_rig_now_ms() == before) ? still + 1u : 0u;
    }
    HAC_CHECK(battery_rig_now_ms() >= end_ms);
}

// --- what a test changes, and what it asks --------------------------------------------

void battery_rig_set_supply(power_source_t source, uint16_t cell_mv)
{
    adp_power_sim_set(&g_supply, source, cell_mv);
    energy_meter_supply(&g_day->meter, source);
}

void battery_rig_set_network(bool present)
{
    adp_net_sim_set_link(&g_net, present);
}

void battery_rig_hold_bus(bool held)
{
    adp_i2c_fake_hold_scl(&g_bus, held);
}

void battery_rig_break_panel(bool broken)
{
    g_panel.failures_left = broken ? FAKE_PANEL_FAILS_FOR_EVER : 0u;
}

void battery_rig_press_button(void)
{
    g_wake_ms = battery_rig_now_ms();
}

static const char *command_topic(setting_t setting)
{
    static char topic[PORT_TELEMETRY_TOPIC_MAX];
    (void)mqtt_topics_command(&g_topics, setting_name(setting), topic, sizeof(topic));
    return topic;
}

void battery_rig_ask(setting_t setting, const char *text)
{
    port_telemetry_t *ha = adp_telemetry_loopback_port(&g_home_assistant);
    const telemetry_session_t session = {.client_id = "home-assistant"};
    if (!ha->is_connected(ha)) {
        HAC_CHECK_EQ_INT(ha->connect(ha, &session), HAL_OK);
    }
    HAC_CHECK_EQ_INT(
        ha->publish(ha, command_topic(setting), (const uint8_t *)text, strlen(text), 1u, true),
        HAL_OK);
    loopback_broker_service(&g_broker);
}

bool battery_rig_asleep(void)
{
    return g_asleep;
}

bool battery_rig_scd41_asleep(void)
{
    return g_scd41_model.state == SCD41_MODEL_SLEEP;
}

power_mode_t battery_rig_mode(void)
{
    return g_asleep ? g_mode : g_ram.core.duty.policy.kept.mode;
}

static const char *kept(const char *topic, char *text, size_t size)
{
    const loopback_message_t *m = loopback_broker_retained(&g_broker, topic);
    (void)snprintf(text, size, "%.*s", (m != NULL) ? (int)m->len : 0,
                   (m != NULL) ? (const char *)m->payload : "");
    return text;
}

const char *battery_rig_kept_status(void)
{
    static char text[PORT_TELEMETRY_PAYLOAD_MAX + 1u];
    return kept(g_topics.status, text, sizeof(text));
}

const char *battery_rig_kept_state(void)
{
    static char text[PORT_TELEMETRY_PAYLOAD_MAX + 1u];
    return kept(g_topics.state, text, sizeof(text));
}

const char *battery_rig_kept_command(setting_t setting)
{
    static char text[PORT_TELEMETRY_PAYLOAD_MAX + 1u];
    return kept(command_topic(setting), text, sizeof(text));
}
