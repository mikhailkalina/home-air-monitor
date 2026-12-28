// SPDX-License-Identifier: Apache-2.0
//
// Days of the device in a few seconds (docs/architecture.md 9.3): the core's
// loop (core/app/app_core.h) jumping from deadline to deadline over the
// scenario files the simulator plays, a panel in memory, and a broker model
// behind a network that can be cut.
//
// What a day is held to are bounds, not counts: how often the panel may be
// driven and by which refresh (docs/requirements.md 9.1, docs/adr/0019), how
// much goes over MQTT, that a sensor's fault or a night without Wi-Fi stops
// nothing else (15.1), and that the loop sleeps in between. The simulator's
// CLI tests hold the exact redraws; a change that moves one of these numbers
// far is what this is for.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "adp_net_sim.h"
#include "adp_telemetry_loopback.h"
#include "app/app_core.h"
#include "app/update_policy.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "fake_clock.h"
#include "fake_device.h"
#include "hac_test.h"
#include "replay/replay_source.h"
#include "reporting/report_limits.h"
#include "reporting/reporter.h"
#include "reporting/topics.h"
#include "sensing/sensor_manager.h"

#define SECOND_MS 1000u
#define MINUTE_MS 60000u
#define HOUR_MS 3600000u
#define DAY_MS 86400000u
#define NO_LIMIT DAY_MS  // to a step: its own deadline is

#define CO2_ID 1u
#define ENV_ID 2u
#define CYCLE_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS

// 2026-12-23T00:00:00Z: the status bar has a time, and it passes midnight.
#define WALL_START_MS 1798070400000u

#define MESSAGE_MAX 1024u
#define FLUSHES_MAX 4096u

typedef struct {
    refresh_mode_t mode;
    uint64_t at_ms;
} flush_t;

static fake_clock_t g_clock;
static fake_panel_t g_panel;
static replay_source_t g_co2;
static bool g_has_co2;
static replay_source_t g_env;
static sensor_manager_t g_sensors;
static adp_net_sim_t g_net;
static loopback_broker_t g_broker;
static adp_telemetry_loopback_t g_client;
static mqtt_topics_t g_topics;
static reporter_t g_reporter;
static app_core_t g_core;
static uint8_t g_glass_pixels[FAKE_PANEL_BYTES];
static time_zone_t g_zone;
static bool g_woken;  // between two deadlines: the client of the broker has news

// What a run did.
static struct {
    uint32_t steps;
    uint32_t fulls;
    uint32_t partials;
    uint32_t most_partials;  // in a row
    uint64_t last_full_ms;
    uint64_t least_between_fulls_ms;
    uint32_t by_reason[UPDATE_REASON_STATUS + 1];
    uint32_t failed_events;
    uint32_t states;
    uint32_t error_states;  // of them, with a CO2 that failed
    flush_t flushes[FLUSHES_MAX];
    size_t flush_count;
} g_day;

static void redraw_begins(void *ctx, const update_decision_t *d, uint32_t partials, bool unreported,
                          uint64_t now_ms)
{
    (void)ctx;
    (void)partials;
    (void)unreported;
    if (d->reason <= UPDATE_REASON_STATUS) {
        g_day.by_reason[d->reason]++;
    }
    if (g_day.flush_count < FLUSHES_MAX) {
        g_day.flushes[g_day.flush_count++] = (flush_t){
            .mode = (d->action == UPDATE_FULL) ? REFRESH_FULL : REFRESH_PARTIAL, .at_ms = now_ms};
    }
    if (d->action != UPDATE_FULL) {
        return;
    }
    const uint64_t since = now_ms - g_day.last_full_ms;
    if (g_day.fulls > 0u && since < g_day.least_between_fulls_ms) {
        g_day.least_between_fulls_ms = since;
    }
    g_day.fulls++;
    g_day.last_full_ms = now_ms;
}

static void redraw_ended(void *ctx, const app_redraw_t *r)
{
    (void)ctx;
    HAC_CHECK(r->result != APP_REDRAW_FAILED);
    g_day.partials += (r->decision->action == UPDATE_PARTIAL) ? 1u : 0u;
    g_day.most_partials = (r->partials > g_day.most_partials) ? r->partials : g_day.most_partials;
}

static void on_reading(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t now_ms)
{
    (void)ctx;
    (void)reading;
    (void)now_ms;
    for (size_t i = 0u; i < event_count; ++i) {
        g_day.failed_events += events[i].failed ? 1u : 0u;
    }
}

static void broker_took(void *ctx, loopback_event_t event, const char *client_id,
                        const loopback_message_t *msg, uint64_t at_ms)
{
    (void)ctx;
    (void)client_id;
    (void)at_ms;
    if (event != LOOPBACK_EVENT_MESSAGE || strcmp(msg->topic, g_topics.state) != 0) {
        return;
    }
    char text[MESSAGE_MAX];
    (void)snprintf(text, sizeof(text), "%.*s", (int)msg->len, (const char *)msg->payload);
    g_day.states++;
    g_day.error_states += (strstr(text, "\"co2_status\":\"error\"") != NULL) ? 1u : 0u;
}

static void load(replay_source_t *r, const char *file, sensor_caps_t caps, uint8_t id)
{
    char path[512];
    (void)snprintf(path, sizeof(path), "%s/%s", HAC_SCENARIOS_DIR, file);
    HAC_CHECK_EQ_INT(replay_source_init(r, path, caps, id, fake_clock_port(&g_clock), true),
                     HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &r->port, CYCLE_MS), HAL_OK);
}

static void make_sensors(const char *co2_file)
{
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&g_sensors, fake_clock_port(&g_clock), NULL, &cfg);
    g_has_co2 = (co2_file != NULL);
    if (g_has_co2) {
        load(&g_co2, co2_file, SENS_CAP_CO2, CO2_ID);
    }
    load(&g_env, "normal_day.csv",
         (sensor_caps_t)(SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY | SENS_CAP_PRESSURE |
                         SENS_CAP_GAS_RES),
         ENV_ID);
}

static void client_has_news(void *ctx)
{
    (void)ctx;
    g_woken = true;
}

static void make_reporter(void)
{
    const port_clock_t *clock = fake_clock_port(&g_clock);
    adp_net_sim_init(&g_net, clock);
    loopback_broker_init(&g_broker, clock);
    loopback_broker_set_tap(&g_broker, broker_took, NULL);
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g_client, &g_broker), HAL_OK);
    adp_telemetry_loopback_set_waker(&g_client, client_has_news, NULL);
    adp_net_sim_set_listener(&g_net, adp_telemetry_loopback_net_listener, &g_client);
    HAC_CHECK_EQ_INT(mqtt_topics_init(&g_topics, "homeair", "day", MQTT_DISCOVERY_PREFIX_DEFAULT),
                     HAL_OK);
    reporter_deps_t deps = {
        .telemetry = adp_telemetry_loopback_port(&g_client),
        .net = adp_net_sim_port(&g_net),
        .topics = &g_topics,
    };
    deps.discovery.device.name = "Scenario";
    deps.discovery.caps =
        (sensor_caps_t)((unsigned)g_env.port.caps | (g_has_co2 ? (unsigned)SENS_CAP_CO2 : 0u));
    deps.discovery.has_rssi = true;
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g_reporter, &deps, &cfg), HAL_OK);
    port_net_t *net = adp_net_sim_port(&g_net);
    HAC_CHECK_EQ_INT(net->up(net), HAL_OK);
}

// NULL: no CO2 sensor.
static void begin(const char *co2_file)
{
    memset(&g_day, 0, sizeof(g_day));
    g_day.least_between_fulls_ms = UINT64_MAX;
    fake_clock_init(&g_clock);
    fake_clock_set_wall(&g_clock, WALL_START_MS);
    fake_panel_init(&g_panel, &g_clock);
    g_zone = time_zone_eu(120);
    make_sensors(co2_file);
    make_reporter();
    const app_core_deps_t deps = {
        .clock = fake_clock_port(&g_clock),
        .display = &g_panel.port,
        .zone = &g_zone,
        .sensors = &g_sensors,
        .reporter = &g_reporter,
        .glass_pixels = g_glass_pixels,
        .glass_pixels_size = sizeof(g_glass_pixels),
        .observer = {.redraw_begins = redraw_begins, .redraw_ended = redraw_ended},
        .hooks = {.ctx = &g_panel, .on_reading = on_reading, .around_redraw = fake_panel_supply},
    };
    const app_core_config_t cfg = app_core_config_default();
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &deps, &cfg), HAL_OK);
}

static void end(void)
{
    if (g_has_co2) {
        replay_source_deinit(&g_co2);
    }
    replay_source_deinit(&g_env);
}

static uint64_t earlier(uint64_t a, uint64_t b)
{
    return (a < b) ? a : b;
}

// Steps until `end_ms`, never further than `longest_ms` at a time. The network
// and the broker do things by themselves meanwhile, and a client with news
// wakes the loop, as every composition's does.
static void run_until(uint64_t end_ms, uint64_t longest_ms)
{
    uint64_t due = 0u;
    uint64_t net_at = 0u;
    uint32_t standing_still = 0u;
    while (g_clock.now_ms < end_ms && standing_still < 10u) {
        const uint64_t before = g_clock.now_ms;
        loopback_broker_service(&g_broker);
        if (before >= due || before >= net_at || g_woken) {
            g_woken = false;
            due = app_core_step(&g_core);
            due = earlier(due, g_clock.now_ms + longest_ms);
            g_day.steps++;
        }
        net_at = adp_net_sim_next_ms(&g_net);
        const uint64_t next =
            earlier(earlier(net_at, loopback_broker_next_ms(&g_broker)), earlier(due, end_ms));
        if (!g_woken && next > g_clock.now_ms) {
            fake_clock_advance(&g_clock, next - g_clock.now_ms);
        }
        standing_still = (g_clock.now_ms == before) ? standing_still + 1u : 0u;
    }
    HAC_CHECK(g_clock.now_ms >= end_ms);
}

// The panel is driven as its limits allow, whatever the day brings.
static void check_the_panel_was_spared(void)
{
    HAC_CHECK(g_day.most_partials <= FAKE_PANEL_MAX_PARTIALS + 1u);
    HAC_CHECK(g_day.least_between_fulls_ms >= FAKE_PANEL_MIN_FULL_INTERVAL_MS);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

static void report(const char *what)
{
    printf("  %s: %u steps, %u full and %u partial refreshes, %u states\n", what, g_day.steps,
           g_day.fulls, g_day.partials, g_day.states);
}

// --- the days ----------------------------------------------------------------------

// The room as scenarios/normal_day.csv has it, without the CO2 sensor.
static void a_quiet_day(void)
{
    begin(NULL);
    run_until(DAY_MS, NO_LIMIT);
    report("a quiet day");
    check_the_panel_was_spared();
    // The day's swing by a fifth of a degree and a percent at a time, no more.
    HAC_CHECK(g_day.fulls + g_day.partials >= 24u);
    HAC_CHECK(g_day.fulls + g_day.partials <= 240u);
    HAC_CHECK(g_day.fulls >= g_day.partials / (FAKE_PANEL_MAX_PARTIALS + 1u));

    // A message a minute, and those a changed reading brought forward.
    HAC_CHECK(g_day.states >= DAY_MS / REPORT_HEARTBEAT_MS);
    HAC_CHECK(g_day.states <= 2u * (DAY_MS / REPORT_HEARTBEAT_MS));
    HAC_CHECK_EQ_INT(g_reporter.sessions, 1);
    HAC_CHECK_EQ_INT(g_day.failed_events, 0);

    // Awake for the sensors, a redraw and the reporter, and asleep between.
    HAC_CHECK(g_day.steps <= DAY_MS / CYCLE_MS + 2u * g_day.states);
    end();
}

// An extra step is only a look: whatever wakes the loop early -- a touch that
// was none, a FreeRTOS tick, the network -- the day comes out the same.
static void stepping_early_changes_nothing(void)
{
    static flush_t flushes[FLUSHES_MAX];
    begin(NULL);
    run_until(DAY_MS / 2u, NO_LIMIT);
    const size_t count = g_day.flush_count;
    const uint32_t states = g_day.states;
    memcpy(flushes, g_day.flushes, sizeof(flushes));
    end();

    begin(NULL);
    run_until(DAY_MS / 2u, 370u);
    HAC_CHECK_EQ_U64(g_day.flush_count, count);
    for (size_t i = 0u; i < count; ++i) {
        HAC_CHECK_EQ_INT(g_day.flushes[i].mode, flushes[i].mode);
        HAC_CHECK_EQ_U64(g_day.flushes[i].at_ms, flushes[i].at_ms);
    }
    HAC_CHECK_EQ_INT(g_day.states, states);
    end();
}

// CO2 past its delta in nearly every cycle, for hours on end.
static void an_afternoon_of_meetings(void)
{
    const uint64_t length_ms = 4u * HOUR_MS;
    begin("co2_spike_meeting.csv");
    run_until(length_ms, NO_LIMIT);
    report("an afternoon of meetings");
    check_the_panel_was_spared();
    HAC_CHECK(g_day.fulls + g_day.partials <= length_ms / CYCLE_MS);
    HAC_CHECK(g_day.states <= length_ms / CYCLE_MS);
    HAC_CHECK(g_day.by_reason[UPDATE_REASON_CO2] > (g_day.fulls + g_day.partials) / 2u);
    end();
}

// The CO2 sensor goes and comes back every eight minutes. It is said on the
// screen and over MQTT, and the other sensor is read as ever.
static void a_sensor_that_keeps_failing(void)
{
    const uint64_t length_ms = 6u * HOUR_MS;
    begin("sensor_scd41_fault.csv");
    run_until(length_ms, NO_LIMIT);
    report("a sensor that keeps failing");
    check_the_panel_was_spared();
    HAC_CHECK(g_day.error_states >= length_ms / (8u * MINUTE_MS));
    HAC_CHECK(g_day.error_states < g_day.states);
    const sensor_manager_slot_t *env = sensor_manager_slot(&g_sensors, 1u);
    HAC_CHECK(env != NULL && env->reads >= length_ms / CYCLE_MS - 1u);
    HAC_CHECK(env != NULL && env->failures == 0u);
    end();
}

// Eight hours without Wi-Fi: two redraws for the link, its going and its
// coming back; the measuring and the rest of the screen as on any other day;
// and nothing kept for later -- the card has the history (ADR 0030).
static void a_night_without_wifi(void)
{
    begin(NULL);
    run_until(DAY_MS, NO_LIMIT);
    const uint32_t usual_status = g_day.by_reason[UPDATE_REASON_STATUS];
    const uint32_t usual_redraws = g_day.fulls + g_day.partials;
    const uint32_t usual_states = g_day.states;
    end();

    begin(NULL);
    run_until(2u * HOUR_MS, NO_LIMIT);
    adp_net_sim_set_link(&g_net, false);
    const uint32_t before = g_day.states;
    run_until(10u * HOUR_MS, NO_LIMIT);
    HAC_CHECK_EQ_INT(g_day.states, before);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_NO_WIFI);
    const uint32_t steps = g_day.steps;
    HAC_CHECK(steps < 12u * HOUR_MS / CYCLE_MS);

    adp_net_sim_set_link(&g_net, true);
    run_until(10u * HOUR_MS + 5u * MINUTE_MS, NO_LIMIT);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_ONLINE);
    HAC_CHECK(g_day.states - before <= 10u);
    run_until(DAY_MS, NO_LIMIT);
    report("a night without Wi-Fi");
    check_the_panel_was_spared();
    HAC_CHECK_EQ_INT(g_reporter.sessions, 2);
    HAC_CHECK_EQ_INT(g_day.by_reason[UPDATE_REASON_STATUS], usual_status + 2u);
    HAC_CHECK(g_day.fulls + g_day.partials <= usual_redraws + 2u);
    HAC_CHECK(g_day.states < usual_states - usual_states / 4u);
    end();
}

int main(void)
{
    HAC_RUN(a_quiet_day);
    HAC_RUN(stepping_early_changes_nothing);
    HAC_RUN(an_afternoon_of_meetings);
    HAC_RUN(a_sensor_that_keeps_failing);
    HAC_RUN(a_night_without_wifi);
    return hac_test_summary();
}
