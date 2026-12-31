// SPDX-License-Identifier: Apache-2.0
//
// core/reporting/reporter.h on a fake clock, against the loopback broker
// model and the simulated network: the first connection, a network outage and
// the reconnection, a session dropped with the network up, soon and late, two
// clients with one id, Home Assistant restarting, a refused publish, refused
// and unanswered attempts, the heartbeat, a day's count of state messages, a
// session per report on a battery (docs/adr/0052-the-battery-policy.md), and what is
// heard and said of a newer firmware in either (docs/adr/0067-firmware-over-the-network.md).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adp_net_sim.h"
#include "adp_telemetry_loopback.h"
#include "fake_clock.h"
#include "hac_test.h"
#include "reporting/report_limits.h"
#include "reporting/reporter.h"

#define TS 1000u
#define CYCLE_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS
#define LOG_MAX 512u
#define SCD4X_CAPS (SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY)
#define BME68X_CAPS \
    (SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY | SENS_CAP_PRESSURE | SENS_CAP_GAS_RES)

// What the broker saw, in order (the first LOG_MAX events), and counts.
typedef struct {
    loopback_event_t event;
    char client[PORT_TELEMETRY_CLIENT_ID_MAX + 1u];
    char topic[PORT_TELEMETRY_TOPIC_MAX];
    char payload[MQTT_PAYLOAD_STATE_MAX];  // a config is cut here: only its length matters
    size_t len;
    bool retain;
    uint64_t at_ms;
} seen_t;

typedef struct {
    port_log_t port;
    unsigned warns;
    unsigned births;
} cap_log_t;

static struct {
    fake_clock_t clock;
    loopback_broker_t broker;
    adp_telemetry_loopback_t device;
    adp_telemetry_loopback_t ha;  // Home Assistant, another client of the broker
    adp_net_sim_t net;
    mqtt_topics_t topics;
    reporter_t rep;
    cap_log_t log;
    seen_t seen[LOG_MAX];
    size_t n_seen;
    unsigned states;
    unsigned configs;
    unsigned statuses;
    char last_state[MQTT_PAYLOAD_STATE_MAX];
    measurement_f32_t battery_percent;  // the supply, none unless a test has one
    measurement_f32_t battery_mv;
    power_source_t power_source;
    bool woken;
    unsigned subscriptions;  // counted_subscribe()'s
} g;

static bool ends_with(const char *s, const char *tail)
{
    const size_t n = strlen(s);
    const size_t t = strlen(tail);
    return n >= t && strcmp(s + n - t, tail) == 0;
}

static void tap(void *ctx, loopback_event_t event, const char *client, const loopback_message_t *m,
                uint64_t at_ms)
{
    (void)ctx;
    if (event == LOOPBACK_EVENT_MESSAGE && strcmp(client, "test-device") == 0) {
        if (strcmp(m->topic, g.topics.state) == 0) {
            g.states++;
            const size_t n = (m->len < sizeof(g.last_state)) ? m->len : sizeof(g.last_state) - 1u;
            memcpy(g.last_state, m->payload, n);
            g.last_state[n] = '\0';
        } else if (ends_with(m->topic, "/config")) {
            g.configs++;
        } else if (ends_with(m->topic, "/status")) {
            g.statuses++;
        }
    }
    if (g.n_seen >= LOG_MAX) {
        return;
    }
    seen_t *s = &g.seen[g.n_seen++];
    memset(s, 0, sizeof(*s));
    s->event = event;
    snprintf(s->client, sizeof(s->client), "%s", client);
    s->at_ms = at_ms;
    if (m != NULL) {
        snprintf(s->topic, sizeof(s->topic), "%s", m->topic);
        const size_t n = (m->len < sizeof(s->payload)) ? m->len : sizeof(s->payload) - 1u;
        memcpy(s->payload, m->payload, n);
        s->len = m->len;
        s->retain = m->retain;
    }
}

static void cap_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                      const log_field_t *fields, size_t n)
{
    (void)tag;
    (void)fields;
    (void)n;
    cap_log_t *l = (cap_log_t *)self->impl;
    if (level == LOG_LEVEL_WARN && msg != NULL && strstr(msg, "no session") != NULL) {
        l->warns++;
    }
    if (msg != NULL && strstr(msg, "home assistant started") != NULL) {
        l->births++;
    }
}

static void waker(void *ctx)
{
    (void)ctx;
    g.woken = true;
}

static air_sample_t reading(float co2)
{
    air_sample_t r;
    memset(&r, 0, sizeof(r));
    r.temperature_c = measurement_ok(22.0f, TS, 2u);
    r.humidity_rh = measurement_ok(45.0f, TS, 2u);
    r.pressure_hpa = measurement_ok(1006.0f, TS, 2u);
    r.co2_ppm = measurement_ok(co2, TS, 1u);
    r.gas_resistance_ohm = measurement_ok(150000.0f, TS, 2u);
    return r;
}

static reporter_deps_t deps_for(bool with_net)
{
    reporter_deps_t d;
    memset(&d, 0, sizeof(d));
    d.telemetry = adp_telemetry_loopback_port(&g.device);
    d.net = with_net ? adp_net_sim_port(&g.net) : NULL;
    d.log = &g.log.port;
    d.topics = &g.topics;
    d.discovery.device.name = "Test Monitor";
    d.discovery.caps = (sensor_caps_t)(SCD4X_CAPS | BME68X_CAPS);
    d.discovery.has_rssi = with_net;
    d.discovery.has_battery = true;
    d.discovery.has_power_source = true;
    return d;
}

static void rig_up(bool with_net)
{
    memset(&g, 0, sizeof(g));
    fake_clock_init(&g.clock);
    const port_clock_t *clock = fake_clock_port(&g.clock);
    loopback_broker_init(&g.broker, clock);
    loopback_broker_set_tap(&g.broker, tap, NULL);
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g.device, &g.broker), HAL_OK);
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g.ha, &g.broker), HAL_OK);
    adp_telemetry_loopback_set_waker(&g.device, waker, NULL);
    adp_net_sim_init(&g.net, clock);
    adp_net_sim_set_listener(&g.net, adp_telemetry_loopback_net_listener, &g.device);
    g.log.port.write = cap_write;
    g.log.port.impl = &g.log;
    HAC_CHECK_EQ_INT(mqtt_topics_init(&g.topics, "homeair", "test-device", "homeassistant"),
                     HAL_OK);
    const reporter_deps_t deps = deps_for(with_net);
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g.rep, &deps, &cfg), HAL_OK);
}

static uint64_t now(void)
{
    return g.clock.now_ms;
}

// `r` with the rig's supply, to any reporter.
static uint64_t step_one(reporter_t *rep, const air_sample_t *r, reporter_note_t *note)
{
    air_reading_t all;
    air_reading_init(&all);
    all.air = *r;
    all.battery_percent = g.battery_percent;
    all.battery_mv = g.battery_mv;
    all.power_source = g.power_source;
    return reporter_step(rep, &all, now(), note);
}

static uint64_t step(const air_sample_t *r, reporter_note_t *note)
{
    return step_one(&g.rep, r, note);
}

static uint64_t min_u64(uint64_t a, uint64_t b)
{
    return (a < b) ? a : b;
}

// A loop's life until `end_ms`: a step at every sensor cycle and at every
// deadline the reporter, the network or the broker names, the reading from
// `at` (NULL: the same one throughout).
static void drive(uint64_t end_ms, air_sample_t (*at)(uint64_t t_ms), const air_sample_t *fixed)
{
    for (;;) {
        const air_sample_t r = (at != NULL) ? at(now()) : *fixed;
        const uint64_t due = step(&r, NULL);
        const uint64_t cycle = (now() / CYCLE_MS + 1u) * CYCLE_MS;
        uint64_t next = min_u64(min_u64(due, cycle), adp_net_sim_next_ms(&g.net));
        next = min_u64(next, loopback_broker_next_ms(&g.broker));
        if (next <= now()) {
            next = now() + 1u;
        }
        if (next > end_ms) {
            fake_clock_advance(&g.clock, end_ms - now());
            return;
        }
        fake_clock_advance(&g.clock, next - now());
    }
}

// Brings the network up and steps until the session is there.
static void connect_now(const air_sample_t *r)
{
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    drive(now() + ADP_NET_SIM_CONNECT_MS, NULL, r);
    (void)step(r, NULL);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
}

static long co2_of(const char *state)
{
    const char *p = strstr(state, "\"co2\":");
    return (p != NULL) ? strtol(p + 6, NULL, 10) : -1;
}

// --- the first connection ---------------------------------------------------------------

static void the_first_session_sends_online_every_config_and_the_state(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    reporter_note_t note;

    // No network: nothing tried, nothing to wake for.
    HAC_CHECK_EQ_U64(step(&r, &note), REPORTER_NO_DEADLINE);
    HAC_CHECK(!note.attempted);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    HAC_CHECK_EQ_U64(step(&r, &note), REPORTER_NO_DEADLINE);  // associating
    HAC_CHECK_EQ_INT((int)g.n_seen, 0);

    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);
    const uint64_t due = step(&r, &note);
    HAC_CHECK(note.attempted && note.session_started && note.online_published);
    HAC_CHECK_EQ_INT((int)note.session, 1);
    HAC_CHECK_EQ_INT((int)note.discovery_published, HA_ENTITY_COUNT);
    HAC_CHECK(note.state_published);
    HAC_CHECK_EQ_INT(note.reason, PUBLISH_REASON_SESSION);
    HAC_CHECK_EQ_U64(due, ADP_NET_SIM_CONNECT_MS + REPORT_HEARTBEAT_MS);

    // On the wire: connected, online, the configs in order, the state.
    HAC_CHECK_EQ_INT((int)g.n_seen, 2 + HA_ENTITY_COUNT + 1);
    HAC_CHECK_EQ_INT(g.seen[0].event, LOOPBACK_EVENT_CONNECTED);
    HAC_CHECK(strcmp(g.seen[1].topic, "homeair/test-device/status") == 0 &&
              strcmp(g.seen[1].payload, "online") == 0 && g.seen[1].retain);
    for (unsigned e = 0u; e < (unsigned)HA_ENTITY_COUNT; ++e) {
        char topic[MQTT_TOPIC_MAX];
        snprintf(topic, sizeof(topic), "homeassistant/%s/test-device/%s/config",
                 (e == HA_ENTITY_FIRMWARE) ? "update" : "sensor",
                 ha_entity_object_id((ha_entity_t)e));
        const seen_t *s = &g.seen[2u + e];
        hac_test_check(strcmp(s->topic, topic) == 0 && s->retain, topic, __FILE__, __LINE__);
        // No BSEC in this build: IAQ and its accuracy get the empty config
        // that removes them. Nor does this device take firmware.
        const bool empty =
            (e == HA_ENTITY_IAQ || e == HA_ENTITY_IAQ_ACCURACY || e == HA_ENTITY_FIRMWARE);
        hac_test_check(empty == (s->len == 0u), topic, __FILE__, __LINE__);
    }
    const seen_t *state = &g.seen[2u + HA_ENTITY_COUNT];
    HAC_CHECK(strcmp(state->topic, "homeair/test-device/state") == 0 && state->retain);
    HAC_CHECK(strstr(state->payload, "\"co2\":800,") != NULL);
    HAC_CHECK(strstr(state->payload, "\"rssi\":-61,") != NULL);

    // The broker keeps the status, the state and every config but the empty ones.
    const loopback_message_t *status =
        loopback_broker_retained(&g.broker, "homeair/test-device/status");
    HAC_CHECK(status != NULL && status->len == 6u && memcmp(status->payload, "online", 6u) == 0);
    HAC_CHECK_EQ_INT((int)g.broker.retained_count, 2 + HA_ENTITY_COUNT - 3);
    // The session's last will is "offline" on the status topic, retained.
    HAC_CHECK(g.device.has_will && strcmp(g.device.will.topic, "homeair/test-device/status") == 0 &&
              g.device.will.len == 7u && g.device.will.retain);
}

static void the_heartbeat_sends_the_state_every_minute(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    const uint64_t start = now();
    const unsigned before = g.states;
    drive(start + 10u * REPORT_HEARTBEAT_MS, NULL, &r);
    (void)step(&r, NULL);
    HAC_CHECK_EQ_INT((int)(g.states - before), 10);
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[PUBLISH_REASON_HEARTBEAT], 10);
    // Each with the uptime of its own moment.
    char uptime[32];
    snprintf(uptime, sizeof(uptime), "\"uptime\":%llu}", (unsigned long long)(now() / 1000u));
    HAC_CHECK(strstr(g.last_state, uptime) != NULL);
}

// --- losing it ------------------------------------------------------------------------------

static air_sample_t rising(uint64_t t_ms)
{
    return reading(600.0f + (float)(t_ms / CYCLE_MS) * 10.0f);
}

static void an_outage_publishes_nothing_and_the_next_session_everything(void)
{
    rig_up(true);
    char err[96];
    HAC_CHECK_EQ_INT(adp_net_sim_add_script(&g.net, "100:down;700:up", err, sizeof(err)), HAL_OK);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    drive(1000000u, rising, NULL);

    HAC_CHECK_EQ_INT((int)g.rep.sessions, 2);
    HAC_CHECK_EQ_INT((int)g.rep.sessions_lost, 1);
    size_t dropped = LOG_MAX;
    size_t will = LOG_MAX;
    size_t second = LOG_MAX;
    uint64_t heard_ms = 0u;  // the last packet the broker had from the device before the drop
    for (size_t i = 0u; i < g.n_seen; ++i) {
        const seen_t *s = &g.seen[i];
        if (dropped == LOG_MAX &&
            (s->event == LOOPBACK_EVENT_CONNECTED || s->event == LOOPBACK_EVENT_MESSAGE)) {
            heard_ms = s->at_ms;
        }
        if (s->event == LOOPBACK_EVENT_DROPPED && dropped == LOG_MAX) {
            dropped = i;
            HAC_CHECK_EQ_U64(s->at_ms, 100000u);
        } else if (s->event == LOOPBACK_EVENT_WILL) {
            will = i;
            // One and a half keepalives after the last packet the broker
            // heard -- a state message: the heartbeat sends one at least
            // every keepalive, so no ping came between -- not after the
            // network went: 30 to 90 s after it (ADR 0030's amendment).
            HAC_CHECK(100000u - heard_ms <= REPORT_KEEPALIVE_S * 1000u);
            HAC_CHECK_EQ_U64(s->at_ms, heard_ms + REPORT_KEEPALIVE_S * 1500u);
            HAC_CHECK(s->at_ms > 100000u + REPORT_KEEPALIVE_S * 500u &&
                      s->at_ms <= 100000u + REPORT_KEEPALIVE_S * 1500u);
            HAC_CHECK(strcmp(s->payload, "offline") == 0 && s->retain);
        } else if (s->event == LOOPBACK_EVENT_CONNECTED && i > 0u) {
            second = i;
            HAC_CHECK_EQ_U64(s->at_ms, 700000u + ADP_NET_SIM_CONNECT_MS);
        } else if (s->event == LOOPBACK_EVENT_MESSAGE && s->at_ms > 100000u && s->at_ms < 700000u) {
            hac_test_check(false, "nothing published during the outage", s->topic, __LINE__);
        }
    }
    HAC_CHECK(dropped < will && will < second && second < LOG_MAX);
    // The second session: online, every config, and the newest state --
    // never one held from the outage.
    HAC_CHECK(strcmp(g.seen[second + 1u].payload, "online") == 0);
    unsigned configs = 0u;
    for (size_t i = second + 2u; i < second + 2u + HA_ENTITY_COUNT; ++i) {
        configs += ends_with(g.seen[i].topic, "/config") ? 1u : 0u;
    }
    HAC_CHECK_EQ_INT((int)configs, HA_ENTITY_COUNT);
    const seen_t *state = &g.seen[second + 2u + HA_ENTITY_COUNT];
    HAC_CHECK(ends_with(state->topic, "/state"));
    HAC_CHECK_EQ_INT((int)co2_of(state->payload),
                     (int)rising(700000u + ADP_NET_SIM_CONNECT_MS).co2_ppm.value);
    const loopback_message_t *status =
        loopback_broker_retained(&g.broker, "homeair/test-device/status");
    HAC_CHECK(status != NULL && status->len == 6u);
}

// A TCP connection reset: the network never went down.
static void drop_the_session(void)
{
    adp_telemetry_loopback_set_link(&g.device, false, now());
    adp_telemetry_loopback_set_link(&g.device, true, now());
}

static void a_session_that_worked_comes_back_at_once_when_dropped(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    drive(now() + REPORT_SESSION_WORKED_MS, NULL, &r);
    const size_t mark = g.n_seen;

    g.woken = false;
    drop_the_session();
    HAC_CHECK(g.woken);
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.session_ended && !note.network_lost);
    HAC_CHECK(note.session_started && note.session == 2u);
    HAC_CHECK_EQ_INT((int)note.discovery_published, HA_ENTITY_COUNT);

    // The new connection took the id over: the old session's will went out
    // then, before the new "online".
    HAC_CHECK_EQ_INT(g.seen[mark].event, LOOPBACK_EVENT_DROPPED);
    HAC_CHECK_EQ_INT(g.seen[mark + 1u].event, LOOPBACK_EVENT_WILL);
    HAC_CHECK_EQ_INT(g.seen[mark + 2u].event, LOOPBACK_EVENT_CONNECTED);
    HAC_CHECK(strcmp(g.seen[mark + 3u].payload, "online") == 0);
    const loopback_message_t *status =
        loopback_broker_retained(&g.broker, "homeair/test-device/status");
    HAC_CHECK(status != NULL && memcmp(status->payload, "online", 6u) == 0);
}

// A broker that takes every session, "online" and all, and drops it a second
// later: tried less and less often, and said once.
static void sessions_that_drop_young_back_off(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    const uint32_t gaps_s[] = {5u, 10u, 20u, 40u, 80u, 120u, 120u};
    for (size_t i = 0u; i < sizeof(gaps_s) / sizeof(gaps_s[0]); ++i) {
        drive(now() + 1000u, NULL, &r);
        drop_the_session();
        reporter_note_t note;
        const uint64_t due = step(&r, &note);
        HAC_CHECK(note.session_ended && !note.network_lost && !note.attempted);
        HAC_CHECK_EQ_U64(due, now() + gaps_s[i] * 1000u);
        drive(due, NULL, &r);
        (void)step(&r, NULL);
        HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
    }
    HAC_CHECK_EQ_INT((int)g.log.warns, 1);

    // One that holds ends the episode: the next drop is made good at once,
    // and the one after waits the first step again.
    drive(now() + REPORT_SESSION_WORKED_MS, NULL, &r);
    drop_the_session();
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.session_started);
    drop_the_session();
    HAC_CHECK_EQ_U64(step(&r, &note), now() + REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_INT((int)g.log.warns, 2);
}

// The adapter often sees the session drop a moment before the link does. The
// backoff that begins then does not outlive the outage.
static void the_network_back_ends_the_backoff(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    port_net_t *net = adp_net_sim_port(&g.net);
    for (unsigned i = 0u; i < 6u; ++i) {
        drop_the_session();
        reporter_note_t note;
        (void)step(&r, &note);
        HAC_CHECK(note.session_ended && !note.network_lost);
        (void)net->down(net);
        HAC_CHECK_EQ_U64(step(&r, &note), REPORTER_NO_DEADLINE);
        connect_now(&r);
    }
}

// Two devices given one id, each taking the other's session over -- as two
// simulators did in front of a real broker, 24 times a second. It never ends,
// but it settles at two sessions every two minutes.
static void two_clients_with_one_id_do_not_storm(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    static adp_telemetry_loopback_t other;
    static reporter_t other_rep;
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&other, &g.broker), HAL_OK);
    reporter_deps_t deps = deps_for(true);
    deps.telemetry = adp_telemetry_loopback_port(&other);
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&other_rep, &deps, &cfg), HAL_OK);

    connect_now(&r);
    const uint64_t end = now() + 3600000u;
    while (now() < end) {
        const uint64_t due = min_u64(step(&r, NULL), step_one(&other_rep, &r, NULL));
        const uint64_t next = min_u64(due, now() + CYCLE_MS);
        fake_clock_advance(&g.clock, (next > now()) ? next - now() : 1u);
    }
    const uint32_t sessions = g.rep.sessions + other_rep.sessions;
    HAC_CHECK(sessions >= 20u && sessions <= 80u);
}

// --- Home Assistant -----------------------------------------------------------------------

static void ha_publishes(const char *topic, const char *payload, bool retain)
{
    port_telemetry_t *ha = adp_telemetry_loopback_port(&g.ha);
    if (!ha->is_connected(ha)) {
        const telemetry_session_t s = {.client_id = "home-assistant", .keepalive_s = 60u};
        HAC_CHECK_EQ_INT(ha->connect(ha, &s), HAL_OK);
    }
    HAC_CHECK_EQ_INT(ha->publish(ha, topic, (const uint8_t *)payload, strlen(payload), 1u, retain),
                     HAL_OK);
}

static void home_assistant_starting_brings_discovery_again(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    const unsigned configs = g.configs;
    const unsigned states = g.states;

    g.woken = false;
    ha_publishes("homeassistant/status", "online", false);
    HAC_CHECK(g.woken);  // the adapter wakes the loop
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.birth);
    HAC_CHECK_EQ_INT((int)note.discovery_published, HA_ENTITY_COUNT);
    HAC_CHECK_EQ_INT((int)(g.configs - configs), HA_ENTITY_COUNT);
    HAC_CHECK_EQ_INT((int)(g.states - states), 0);  // the state is kept: HA reads it
    HAC_CHECK_EQ_INT((int)g.log.births, 1);

    // Its will, and a word on another topic: nothing.
    ha_publishes("homeassistant/status", "offline", false);
    ha_publishes("homeassistant/other", "online", false);
    (void)step(&r, &note);
    HAC_CHECK(!note.birth && note.discovery_published == 0u);
}

static void a_kept_birth_is_not_a_restart(void)
{
    rig_up(true);
    ha_publishes("homeassistant/status", "online", true);  // HA's birth, retained
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    reporter_note_t note;
    fake_clock_advance(&g.clock, 1000u);
    (void)step(&r, &note);
    // The subscription brought it marked retained: the session's own
    // discovery covers it.
    HAC_CHECK(!note.birth);
    HAC_CHECK_EQ_INT((int)g.configs, HA_ENTITY_COUNT);
    HAC_CHECK_EQ_INT((int)g.rep.births, 0);
}

// --- refusals ---------------------------------------------------------------------------------

static void a_refused_publish_is_tried_again_with_the_newest_reading(void)
{
    rig_up(true);
    air_sample_t r = reading(800.0f);
    connect_now(&r);
    loopback_broker_stall(&g.broker, true);

    // A CO2 past its delta every cycle: the queue takes 16, then says no.
    reporter_note_t note;
    bool refused = false;
    float co2 = 800.0f;
    for (unsigned i = 0u; i < 20u && !refused; ++i) {
        fake_clock_advance(&g.clock, CYCLE_MS);
        co2 += 100.0f;
        r = reading(co2);
        const uint64_t due = step(&r, &note);
        if (note.refused == HAL_ERR_NO_MEM) {
            refused = true;
            HAC_CHECK_EQ_U64(due, now() + REPORT_RETRY_MS);
        }
    }
    HAC_CHECK(refused);
    HAC_CHECK_EQ_INT((int)g.device.out_count, ADP_TELEMETRY_LOOPBACK_OUTBOX);

    // Still refused at the retry; the reading moves on meanwhile.
    fake_clock_advance(&g.clock, REPORT_RETRY_MS);
    r = reading(co2 + 1000.0f);
    (void)step(&r, &note);
    HAC_CHECK_EQ_INT(note.refused, HAL_ERR_NO_MEM);

    loopback_broker_stall(&g.broker, false);
    fake_clock_advance(&g.clock, REPORT_RETRY_MS);
    r = reading(co2 + 2000.0f);
    (void)step(&r, &note);
    HAC_CHECK(note.state_published && note.refused == HAL_OK);
    // What the queue had took its turn first; the last word is the newest.
    HAC_CHECK_EQ_INT((int)co2_of(g.last_state), (int)(co2 + 2000.0f));
    const loopback_message_t *kept =
        loopback_broker_retained(&g.broker, "homeair/test-device/state");
    HAC_CHECK(kept != NULL);
    HAC_CHECK(g.rep.refusals >= 2u);
}

static void refused_attempts_back_off_and_are_logged_once(void)
{
    rig_up(true);
    loopback_broker_refuse(&g.broker, LOOPBACK_REFUSE, 3u);
    const air_sample_t r = reading(800.0f);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);

    uint64_t attempts_at[4];
    unsigned n = 0u;
    while (n < 4u && now() < 600000u) {
        reporter_note_t note;
        const uint64_t due = step(&r, &note);
        if (note.attempted) {
            attempts_at[n++] = now();
        }
        if (due == REPORTER_NO_DEADLINE || due <= now()) {
            break;
        }
        fake_clock_advance(&g.clock, (due < now() + CYCLE_MS ? due : now() + CYCLE_MS) - now());
    }
    HAC_CHECK_EQ_INT((int)n, 4);
    const uint64_t t0 = ADP_NET_SIM_CONNECT_MS;
    HAC_CHECK_EQ_U64(attempts_at[0], t0);
    HAC_CHECK_EQ_U64(attempts_at[1], t0 + REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_U64(attempts_at[2], t0 + 3u * REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_U64(attempts_at[3], t0 + 7u * REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
    HAC_CHECK_EQ_INT((int)g.rep.attempts_failed, 3);
    HAC_CHECK_EQ_INT((int)g.log.warns, 1);
}

static void the_backoff_stops_at_its_ceiling(void)
{
    rig_up(true);
    loopback_broker_refuse(&g.broker, LOOPBACK_REFUSE, LOOPBACK_BROKER_REFUSE_ALWAYS);
    const air_sample_t r = reading(800.0f);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    drive(3600000u, NULL, &r);
    // 5, 10, 20, 40, 80, then 120 s each: 6 attempts in the first 155 s,
    // one every two minutes after.
    const uint64_t after_ramp = 3600000u - ADP_NET_SIM_CONNECT_MS - 155000u;
    HAC_CHECK_EQ_INT((int)g.rep.attempts, (int)(6u + after_ramp / REPORT_BACKOFF_MAX_MS));
    HAC_CHECK_EQ_INT((int)g.log.warns, 1);
}

// Sessions the adapter accepts and then refuses everything in: each counts as
// a failed attempt, and the backoff grows as for refused connections.
static port_telemetry_t g_inner;
static hal_status_t refusing_publish(port_telemetry_t *port, const char *topic,
                                     const uint8_t *payload, size_t len, uint8_t qos, bool retain)
{
    (void)port;
    (void)topic;
    (void)payload;
    (void)len;
    (void)qos;
    (void)retain;
    return HAL_ERR_NOT_READY;
}

static void sessions_that_take_nothing_back_off(void)
{
    rig_up(true);
    g_inner = *adp_telemetry_loopback_port(&g.device);
    g_inner.publish = refusing_publish;
    reporter_deps_t deps = deps_for(true);
    deps.telemetry = &g_inner;
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g.rep, &deps, &cfg), HAL_OK);

    const air_sample_t r = reading(800.0f);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);
    uint64_t sessions_at[4];
    unsigned n = 0u;
    while (n < 4u && now() < 600000u) {
        reporter_note_t note;
        const uint64_t due = step(&r, &note);
        if (note.session_started) {
            HAC_CHECK(note.session_ended);  // in the same step: "online" refused
            sessions_at[n++] = now();
        }
        fake_clock_advance(&g.clock, (due > now() ? due : now() + 1u) - now());
    }
    HAC_CHECK_EQ_INT((int)n, 4);
    const uint64_t t0 = ADP_NET_SIM_CONNECT_MS;
    HAC_CHECK_EQ_U64(sessions_at[0], t0);
    HAC_CHECK_EQ_U64(sessions_at[1], t0 + REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_U64(sessions_at[2], t0 + 3u * REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_U64(sessions_at[3], t0 + 7u * REPORT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_INT((int)g.log.warns, 1);
}

static void an_attempt_never_answered_is_given_up(void)
{
    rig_up(true);
    loopback_broker_refuse(&g.broker, LOOPBACK_SILENT, 1u);
    const air_sample_t r = reading(800.0f);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);
    reporter_note_t note;
    uint64_t due = step(&r, &note);
    HAC_CHECK(note.attempted && note.attempt_status == HAL_OK);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_CONNECTING);
    HAC_CHECK_EQ_U64(due, now() + REPORT_CONNECT_TIMEOUT_MS);

    fake_clock_advance(&g.clock, REPORT_CONNECT_TIMEOUT_MS);
    due = step(&r, &note);
    HAC_CHECK(note.attempt_given_up);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_OFFLINE);
    HAC_CHECK_EQ_U64(due, now() + REPORT_BACKOFF_FIRST_MS);

    fake_clock_advance(&g.clock, REPORT_BACKOFF_FIRST_MS);
    (void)step(&r, &note);
    HAC_CHECK(note.session_started);
}

// --- a day ------------------------------------------------------------------------------------

static air_sample_t quiet(uint64_t t_ms)
{
    (void)t_ms;
    return reading(800.0f);
}

// A day like normal_day.csv's -- a temperature swinging 3 C and CO2 200 ppm,
// slowly -- and a window opened at 08:00, CO2 down 400 ppm in five minutes.
// The slow swings never pass a delta between two heartbeats: each message
// moves the baseline. Only the airing does.
static air_sample_t ordinary(uint64_t t_ms)
{
    const float h = (float)t_ms / 3600000.0f;
    float co2 = 700.0f + 200.0f * (h < 12.0f ? h / 12.0f : (24.0f - h) / 12.0f);
    if (h >= 8.0f && h < 8.0f + 5.0f / 60.0f) {
        co2 -= 400.0f * (h - 8.0f) * 12.0f;
    } else if (h >= 8.0f + 5.0f / 60.0f && h < 9.0f) {
        co2 -= 400.0f;
    }
    air_sample_t r = reading(co2);
    r.temperature_c.value = 20.5f + 3.0f * (h < 14.0f ? h / 14.0f : (24.0f - h) / 10.0f);
    return r;
}

// Past a delta every cycle.
static air_sample_t restless(uint64_t t_ms)
{
    return reading(((t_ms / CYCLE_MS) % 2u == 0u) ? 600.0f : 900.0f);
}

static unsigned day_of(air_sample_t (*at)(uint64_t t_ms))
{
    rig_up(true);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    drive(86400000u, at, NULL);
    return g.states;
}

static void a_days_state_messages_stay_within_bounds(void)
{
    // The heartbeat's floor: the session's first, then one a minute.
    const unsigned floor_count = 1u + (86400000u - ADP_NET_SIM_CONNECT_MS) / REPORT_HEARTBEAT_MS;
    HAC_CHECK_EQ_INT((int)day_of(quiet), (int)floor_count);

    const unsigned ordinary_count = day_of(ordinary);
    printf("an ordinary day: %u state messages (%u temperature, %u co2)\n", ordinary_count,
           g.rep.state_by_reason[PUBLISH_REASON_TEMPERATURE],
           g.rep.state_by_reason[PUBLISH_REASON_CO2]);
    HAC_CHECK(g.rep.state_by_reason[PUBLISH_REASON_CO2] >= 4u);  // the airing, and its end
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[PUBLISH_REASON_TEMPERATURE], 0);
    HAC_CHECK(ordinary_count > floor_count);
    HAC_CHECK(ordinary_count <= floor_count + floor_count / 4u);

    // The ceiling: one a sensor cycle.
    const unsigned restless_count = day_of(restless);
    HAC_CHECK(restless_count <= 1u + 86400000u / CYCLE_MS);
    HAC_CHECK(restless_count >= 86400000u / CYCLE_MS - 1u);
}

// --- odds and ends ------------------------------------------------------------------------------

static void without_a_network_port_the_link_is_assumed_and_rssi_is_null(void)
{
    rig_up(false);
    const air_sample_t r = reading(800.0f);
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.session_started);
    HAC_CHECK(strstr(g.last_state, "\"rssi\":null,") != NULL);
}

// The link as it is now, for the screen's hold, and what the diagnostics
// screen shows of the reporter and its network
// (docs/adr/0031-the-network-on-the-screen.md).
static void the_link_and_the_status_follow_the_network_and_the_session(void)
{
    reporter_status_t st;
    reporter_status(NULL, &st);
    HAC_CHECK_EQ_INT(st.link, LINK_OFF);  // no telemetry
    HAC_CHECK_EQ_INT(reporter_link(NULL), LINK_OFF);

    rig_up(true);
    const air_sample_t r = reading(800.0f);
    reporter_status(&g.rep, &st);
    HAC_CHECK_EQ_INT(st.link, LINK_NO_WIFI);  // not asked up yet
    HAC_CHECK(st.has_net && st.net == NET_DOWN && st.rssi_dbm == PORT_NET_RSSI_NONE);
    HAC_CHECK_EQ_INT(st.last_rssi_dbm, PORT_NET_RSSI_NONE);
    HAC_CHECK(strcmp(st.net_info.ssid, ADP_NET_SIM_DEFAULT_SSID) == 0);
    HAC_CHECK(!port_net_ipv4_set(st.net_info.ipv4));
    HAC_CHECK(!st.published && st.state_messages == 0u);

    // Up, a refused attempt: the network is there, the broker is not.
    loopback_broker_refuse(&g.broker, LOOPBACK_REFUSE, 1u);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);
    (void)step(&r, NULL);
    reporter_status(&g.rep, &st);
    HAC_CHECK_EQ_INT(st.link, LINK_NO_BROKER);
    HAC_CHECK(st.net == NET_UP && st.rssi_dbm == ADP_NET_SIM_DEFAULT_RSSI_DBM);
    HAC_CHECK(port_net_ipv4_set(st.net_info.ipv4));
    HAC_CHECK_EQ_INT(st.state, REPORTER_OFFLINE);

    // The next attempt connects: online, and the state message counted with
    // its time.
    drive(now() + REPORT_BACKOFF_FIRST_MS, NULL, &r);
    (void)step(&r, NULL);
    reporter_status(&g.rep, &st);
    HAC_CHECK_EQ_INT(st.link, LINK_ONLINE);
    HAC_CHECK_EQ_INT(st.state, REPORTER_ONLINE);
    HAC_CHECK(st.published && st.state_messages == g.rep.state_messages && st.state_messages >= 1u);
    HAC_CHECK(st.last_published_ms <= now() && st.last_published_ms >= now() - CYCLE_MS);
    const uint64_t first_ms = st.last_published_ms;
    drive(now() + REPORT_HEARTBEAT_MS, NULL, &r);
    reporter_status(&g.rep, &st);
    HAC_CHECK(st.last_published_ms > first_ms);

    // The network gone: no Wi-Fi, whatever the session thought.
    adp_net_sim_set_link(&g.net, false);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_NO_WIFI);
    (void)step(&r, NULL);
    reporter_status(&g.rep, &st);
    HAC_CHECK_EQ_INT(st.link, LINK_NO_WIFI);
    HAC_CHECK(st.net == NET_CONNECTING && !port_net_ipv4_set(st.net_info.ipv4));
    HAC_CHECK(st.rssi_dbm == PORT_NET_RSSI_NONE);
    HAC_CHECK_EQ_INT(st.last_rssi_dbm, ADP_NET_SIM_DEFAULT_RSSI_DBM);  // when it was last up
    HAC_CHECK(st.published);  // the last message is still the last

    // Without a network port the link is taken as up.
    rig_up(false);
    (void)step(&r, NULL);
    reporter_status(&g.rep, &st);
    HAC_CHECK_EQ_INT(st.link, LINK_ONLINE);
    HAC_CHECK(!st.has_net);
}

// --- a session per report, on a battery (ADR 0052) ----------------------------------------

#define HOUR_MS 3600000u

static bool network_wanted(void)
{
    return g.net.wanted;
}

// Drives until the report under way is over, and returns how long it took.
static uint64_t finish_the_report(const air_sample_t *r)
{
    const uint64_t began_ms = now();
    HAC_CHECK(reporter_busy(&g.rep));
    while (reporter_busy(&g.rep) && now() < began_ms + 60000u) {
        drive(now() + 50u, NULL, r);
        (void)step(r, NULL);
    }
    HAC_CHECK(!reporter_busy(&g.rep));
    return now() - began_ms;
}

static void on_battery(bool with_net, reporter_pace_t pace)
{
    rig_up(with_net);
    reporter_set_pace(&g.rep, pace, now());
}

static hal_status_t counted_subscribe(port_telemetry_t *self, const char *filter, uint8_t qos)
{
    (void)self;
    (void)filter;
    (void)qos;
    g.subscriptions++;
    return HAL_OK;
}

static void a_report_has_a_session_and_a_network_of_its_own(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    HAC_CHECK(!reporter_busy(&g.rep));
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_UNKNOWN);
    g.device.port.subscribe = counted_subscribe;
    const air_sample_t r = reading(800.0f);
    reporter_note_t note;
    HAC_CHECK_EQ_U64(step(&r, &note), REPORT_BATTERY_TIMEOUT_MS);
    HAC_CHECK(note.report_began && !note.report_ended);
    HAC_CHECK(network_wanted());

    HAC_CHECK(finish_the_report(&r) < ADP_NET_SIM_CONNECT_MS + 500u);
    HAC_CHECK(!network_wanted());
    HAC_CHECK_EQ_INT((int)g.subscriptions, 0);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);

    // On the wire: connected, online, the configs, the state, and a goodbye that keeps
    // the will unpublished. Nobody is there to hear Home Assistant's birth.
    HAC_CHECK_EQ_INT((int)g.n_seen, 2 + HA_ENTITY_COUNT + 2);
    HAC_CHECK_EQ_INT(g.seen[0].event, LOOPBACK_EVENT_CONNECTED);
    HAC_CHECK(ends_with(g.seen[1].topic, "/status") && strcmp(g.seen[1].payload, "online") == 0);
    HAC_CHECK(ends_with(g.seen[g.n_seen - 2u].topic, "/state"));
    HAC_CHECK_EQ_INT(g.seen[g.n_seen - 1u].event, LOOPBACK_EVENT_DISCONNECTED);
    drive(now() + 10u * 60000u, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.n_seen, 2 + HA_ENTITY_COUNT + 2);
}

static void discovery_expects_the_slower_heartbeat(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    const loopback_message_t *co2 =
        loopback_broker_retained(&g.broker, "homeassistant/sensor/test-device/co2/config");
    HAC_CHECK(co2 != NULL);
    char config[HA_DISCOVERY_CONFIG_MAX + 1u];
    memcpy(config, co2->payload, co2->len);
    config[co2->len] = '\0';
    HAC_CHECK(strstr(config, "\"expire_after\":10800") != NULL);
}

static void the_next_report_is_for_a_change_or_near_the_hour(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t still = reading(800.0f);
    (void)step(&still, NULL);
    (void)finish_the_report(&still);
    const uint64_t sent_ms = g.rep.last_published_ms;
    reporter_note_t note;
    HAC_CHECK_EQ_U64(step(&still, &note), sent_ms + HOUR_MS - REPORT_BATTERY_EARLY_MS);

    // A change waits for the least between two reports, and discovery is not said again.
    const air_sample_t risen = reading(950.0f);
    HAC_CHECK_EQ_U64(step(&risen, &note), sent_ms + REPORT_BATTERY_MIN_INTERVAL_MS);
    HAC_CHECK(!note.report_began);
    const unsigned configs = g.configs;
    drive(sent_ms + REPORT_BATTERY_MIN_INTERVAL_MS - 1u, NULL, &risen);
    HAC_CHECK(!reporter_busy(&g.rep));
    fake_clock_advance(&g.clock, 1u);
    (void)step(&risen, &note);
    HAC_CHECK(note.report_began);
    (void)finish_the_report(&risen);
    HAC_CHECK_EQ_INT((int)g.states, 2);
    HAC_CHECK_EQ_INT((int)(g.configs - configs), 0);
    HAC_CHECK_EQ_INT((int)co2_of(g.last_state), 950);
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[PUBLISH_REASON_CO2], 1);

    drive(now() + HOUR_MS, NULL, &risen);
    HAC_CHECK_EQ_INT((int)g.states, 3);
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[PUBLISH_REASON_HEARTBEAT], 1);
}

// A measurement on its way holds a report up, but the first, and none that is under way.
static void a_report_waits_for_what_it_is_to_carry(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    reporter_note_t note;
    reporter_wait_until(&g.rep, HOUR_MS);
    (void)step(&r, &note);
    HAC_CHECK(note.report_began);
    (void)finish_the_report(&r);

    const air_sample_t risen = reading(950.0f);
    fake_clock_advance(&g.clock, 10u * 60000u);
    const uint64_t until_ms = now() + 60000u;
    reporter_wait_until(&g.rep, until_ms);
    HAC_CHECK_EQ_U64(step(&risen, &note), until_ms);
    HAC_CHECK(!note.report_began);
    reporter_wait_until(&g.rep, 0u);
    (void)step(&risen, &note);
    HAC_CHECK(note.report_began);
    reporter_wait_until(&g.rep, until_ms);
    (void)finish_the_report(&risen);
    HAC_CHECK_EQ_INT((int)g.states, 2);
    HAC_CHECK(now() < until_ms);

    // Nor is the next one after a failure sooner than either.
    adp_net_sim_set_link(&g.net, false);
    fake_clock_advance(&g.clock, 10u * 60000u);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    const uint64_t retry_ms = step(&r, NULL);
    reporter_wait_until(&g.rep, retry_ms - 1u);
    HAC_CHECK_EQ_U64(step(&r, NULL), retry_ms);
    reporter_wait_until(&g.rep, retry_ms + 1u);
    HAC_CHECK_EQ_U64(step(&r, NULL), retry_ms + 1u);
}

// Whether numbers drawn now are to reach the broker with the next message, and what the
// last one had: what the screen says of a report needs both.
static void it_says_what_a_report_will_carry_and_what_the_last_did(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    HAC_CHECK(!reporter_sends(&g.rep, &r, now()));  // a session that is kept
    HAC_CHECK(reporter_last_sent(&g.rep) == NULL);

    on_battery(true, REPORTER_ON_CHANGE);
    HAC_CHECK(reporter_last_sent(&g.rep) == NULL);
    HAC_CHECK(reporter_sends(&g.rep, &r, now()));  // due
    while (g.states == 0u) {
        (void)step(&r, NULL);
        HAC_CHECK(g.states != 0u || reporter_sends(&g.rep, &r, now()));  // on its way
        drive(now() + 50u, NULL, &r);
    }
    const air_sample_t risen = reading(950.0f);
    HAC_CHECK(reporter_busy(&g.rep) && !reporter_sends(&g.rep, &risen, now()));
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_F32(reporter_last_sent(&g.rep)->co2_ppm.value, 800.0f, 0.0f);

    HAC_CHECK(!reporter_sends(&g.rep, &risen, now()));  // too soon after it
    fake_clock_advance(&g.clock, REPORT_BATTERY_MIN_INTERVAL_MS);
    HAC_CHECK(!reporter_sends(&g.rep, &r, now()));
    HAC_CHECK(reporter_sends(&g.rep, &risen, now()));
    reporter_wait_until(&g.rep, now() + 1u);
    HAC_CHECK(!reporter_sends(&g.rep, &risen, now()));
    reporter_wait_until(&g.rep, 0u);

    adp_net_sim_set_link(&g.net, false);
    (void)step(&risen, NULL);
    (void)finish_the_report(&risen);
    HAC_CHECK(reporter_last_sent(&g.rep) == NULL);
}

static void what_a_report_began_for_goes_out_though_the_air_moved_back(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t still = reading(800.0f);
    (void)step(&still, NULL);
    (void)finish_the_report(&still);
    drive(now() + REPORT_BATTERY_MIN_INTERVAL_MS, NULL, &still);
    const air_sample_t risen = reading(950.0f);
    (void)step(&risen, NULL);
    (void)finish_the_report(&still);
    HAC_CHECK_EQ_INT((int)g.states, 2);
    HAC_CHECK_EQ_INT((int)co2_of(g.last_state), 800);
}

// On a battery each message is a session of its own, so CO2 and the index, which move the
// most, have to move further for one. On USB the smaller step still counts.
static void check_a_battery_waits_for_more(quantity_t q, publish_reason_t reason,
                                           float battery_delta, float usb_delta)
{
    on_battery(true, REPORTER_ON_CHANGE);
    air_sample_t air = reading(800.0f);
    air.iaq = measurement_ok(60.0f, TS, 2u);
    float *value = &air.by_quantity[q].value;
    (void)step(&air, NULL);
    (void)finish_the_report(&air);
    *value += battery_delta;
    drive(now() + HOUR_MS / 2u, NULL, &air);
    HAC_CHECK_EQ_INT((int)g.states, 1);
    *value += 1.0f;
    drive(now() + 60000u, NULL, &air);
    HAC_CHECK_EQ_INT((int)g.states, 2);
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[reason], 1);

    reporter_set_pace(&g.rep, REPORTER_CONTINUOUS, now());
    drive(now() + 2u * REPORT_CONNECT_TIMEOUT_MS, NULL, &air);
    const unsigned states = g.states;
    *value += usb_delta + 1.0f;
    drive(now() + REPORT_MIN_INTERVAL_MS, NULL, &air);
    HAC_CHECK_EQ_INT((int)(g.states - states), 1);
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[reason], 2);
}

static void co2_and_iaq_have_to_move_further_for_a_batterys_report(void)
{
    check_a_battery_waits_for_more(QUANTITY_CO2, PUBLISH_REASON_CO2, REPORT_BATTERY_CO2_DELTA_PPM,
                                   REPORT_CO2_DELTA_PPM);
    check_a_battery_waits_for_more(QUANTITY_IAQ, PUBLISH_REASON_IAQ, REPORT_BATTERY_IAQ_DELTA,
                                   REPORT_IAQ_DELTA);
}

static void a_low_battery_reports_statuses_and_the_hour_alone(void)
{
    on_battery(true, REPORTER_SELDOM);
    air_sample_t still = reading(800.0f);
    still.iaq = measurement_ok(60.0f, TS, 2u);
    (void)step(&still, NULL);
    (void)finish_the_report(&still);
    const uint64_t sent_ms = g.rep.last_published_ms;
    air_sample_t risen = reading(3000.0f);
    risen.temperature_c.value = 40.0f;
    risen.humidity_rh.value = 90.0f;
    risen.pressure_hpa.value = 900.0f;
    risen.iaq = measurement_ok(400.0f, TS, 2u);
    drive(sent_ms + HOUR_MS / 2u, NULL, &risen);
    HAC_CHECK_EQ_INT((int)g.states, 1);
    risen.co2_ppm = measurement_status(VAL_ERROR, TS, 1u);
    drive(now() + 60000u, NULL, &risen);
    HAC_CHECK_EQ_INT((int)g.states, 2);
    HAC_CHECK_EQ_INT((int)g.rep.state_by_reason[PUBLISH_REASON_STATUS], 1);
}

static void without_wifi_a_report_is_given_up_and_the_next_is_later_each_time(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    adp_net_sim_set_link(&g.net, false);
    const air_sample_t r = reading(800.0f);
    const uint32_t waits_min[] = {5u, 10u, 20u, 40u, 60u, 60u};
    for (size_t i = 0u; i < sizeof(waits_min) / sizeof(waits_min[0]); ++i) {
        reporter_note_t note;
        (void)step(&r, &note);
        HAC_CHECK(note.report_began);
        const uint64_t began_ms = now();
        fake_clock_advance(&g.clock, REPORT_BATTERY_TIMEOUT_MS - 1u);
        (void)step(&r, &note);
        HAC_CHECK(!note.report_ended && network_wanted());
        fake_clock_advance(&g.clock, 1u);
        const uint64_t next_ms = step(&r, &note);
        HAC_CHECK(note.report_ended && !network_wanted());
        HAC_CHECK_EQ_INT(note.outcome, LINK_NO_WIFI);
        HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_NO_WIFI);
        HAC_CHECK_EQ_U64(next_ms,
                         began_ms + REPORT_BATTERY_TIMEOUT_MS + (uint64_t)waits_min[i] * 60000u);
        fake_clock_advance(&g.clock, next_ms - now() - 1u);
        (void)step(&r, &note);
        HAC_CHECK(!note.report_began);
        fake_clock_advance(&g.clock, 1u);
    }
    // One that gets through starts the waits over, and says all that was owed.
    adp_net_sim_set_link(&g.net, true);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)g.states, 1);
    HAC_CHECK_EQ_INT((int)g.configs, HA_ENTITY_COUNT);
    HAC_CHECK_EQ_INT((int)g.rep.report_retry_ms, 0);
}

static const struct {
    loopback_refusal_t how;
    uint32_t unanswered_ms;  // until the reporter knows
} k_no_session[] = {{LOOPBACK_REFUSE, 0u}, {LOOPBACK_SILENT, REPORT_BATTERY_CONNECT_TIMEOUT_MS}};

#define NO_SESSION_KINDS (sizeof(k_no_session) / sizeof(k_no_session[0]))

// Over the same network: joining it is most of what a report costs.
static void a_broker_that_does_not_answer_is_asked_once_more(void)
{
    for (size_t i = 0u; i < NO_SESSION_KINDS; ++i) {
        on_battery(true, REPORTER_ON_CHANGE);
        loopback_broker_refuse(&g.broker, k_no_session[i].how, 1u);
        const air_sample_t r = reading(800.0f);
        (void)step(&r, NULL);
        const uint32_t before_ms = ADP_NET_SIM_CONNECT_MS + k_no_session[i].unanswered_ms +
                                   REPORT_BATTERY_RECONNECT_PAUSE_MS;
        drive(before_ms - 1u, NULL, &r);
        HAC_CHECK(reporter_busy(&g.rep) && network_wanted());
        HAC_CHECK_EQ_INT((int)g.rep.attempts, 1);
        HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_UNKNOWN);  // not told of the first
        HAC_CHECK(finish_the_report(&r) < 500u);
        HAC_CHECK_EQ_INT((int)g.rep.attempts, 2);
        HAC_CHECK_EQ_INT((int)g.rep.attempts_failed, 1);
        HAC_CHECK_EQ_INT((int)g.net.ups, 1);
        HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
        HAC_CHECK_EQ_INT((int)g.states, 1);
        HAC_CHECK_EQ_INT((int)g.rep.report_retry_ms, 0);
    }
}

static void a_broker_that_refuses_or_says_nothing_twice_fails_the_report(void)
{
    for (size_t i = 0u; i < NO_SESSION_KINDS; ++i) {
        on_battery(true, REPORTER_ON_CHANGE);
        loopback_broker_refuse(&g.broker, k_no_session[i].how, 2u);
        const air_sample_t r = reading(800.0f);
        (void)step(&r, NULL);
        const uint32_t all_ms = ADP_NET_SIM_CONNECT_MS + 2u * k_no_session[i].unanswered_ms +
                                REPORT_BATTERY_RECONNECT_PAUSE_MS;
        HAC_CHECK(finish_the_report(&r) <= all_ms + 50u);
        HAC_CHECK(now() >= all_ms);
        HAC_CHECK_EQ_INT((int)g.rep.attempts, 2);
        HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_NO_BROKER);
        HAC_CHECK(!network_wanted());
        HAC_CHECK_EQ_INT((int)g.states, 0);
        HAC_CHECK_EQ_INT((int)g.rep.report_retry_ms, REPORT_BATTERY_RETRY_FIRST_MS);

        drive(now() + REPORT_BATTERY_RETRY_FIRST_MS + 60000u, NULL, &r);
        HAC_CHECK_EQ_INT((int)g.rep.attempts, 3);  // the next report's has the first again
        HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
    }
}

// Between the two nothing polls: the step says when the second is due.
static void the_wait_before_the_second_attempt_is_a_deadline(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    loopback_broker_refuse(&g.broker, LOOPBACK_SILENT, 2u);
    const air_sample_t r = reading(800.0f);
    reporter_note_t note;
    (void)step(&r, NULL);
    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);
    const uint64_t given_up_ms = step(&r, &note);
    HAC_CHECK(note.attempted);
    HAC_CHECK_EQ_U64(given_up_ms, now() + REPORT_BATTERY_CONNECT_TIMEOUT_MS);
    fake_clock_advance(&g.clock, given_up_ms - now());
    const uint64_t again_ms = step(&r, &note);
    HAC_CHECK(note.attempt_given_up && !note.attempted && !note.report_ended);
    HAC_CHECK_EQ_U64(again_ms, now() + REPORT_BATTERY_RECONNECT_PAUSE_MS);
    HAC_CHECK_EQ_U64(step(&r, &note), again_ms);  // a step too early changes nothing
    HAC_CHECK(!note.attempted);
    fake_clock_advance(&g.clock, again_ms - now());
    HAC_CHECK_EQ_U64(step(&r, &note), now() + REPORT_BATTERY_CONNECT_TIMEOUT_MS);
    HAC_CHECK(note.attempted);
}

// The network gone between the two, and a report that its network left little time.
static void no_second_attempt_outlasts_its_report(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    loopback_broker_refuse(&g.broker, LOOPBACK_SILENT, 1u);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    drive(ADP_NET_SIM_CONNECT_MS + REPORT_BATTERY_CONNECT_TIMEOUT_MS + 500u, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.rep.attempts_failed, 1);
    adp_net_sim_set_link(&g.net, false);
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.report_ended);
    HAC_CHECK_EQ_INT(note.outcome, LINK_NO_WIFI);

    on_battery(true, REPORTER_ON_CHANGE);
    adp_net_sim_set_link(&g.net, false);
    loopback_broker_refuse(&g.broker, LOOPBACK_SILENT, 2u);
    (void)step(&r, NULL);
    // The network up in time for the first attempt, the pause and half of the second.
    drive(REPORT_BATTERY_TIMEOUT_MS - REPORT_BATTERY_CONNECT_TIMEOUT_MS * 3u / 2u -
              REPORT_BATTERY_RECONNECT_PAUSE_MS - ADP_NET_SIM_CONNECT_MS,
          NULL, &r);
    adp_net_sim_set_link(&g.net, true);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)g.rep.attempts, 2);
    HAC_CHECK(now() <= REPORT_BATTERY_TIMEOUT_MS + 50u);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_NO_BROKER);
}

// USB pulled out while the session that it keeps is being asked for: that attempt is the
// report's first, with a battery's time from here on.
static void unplugged_while_connecting_the_attempt_is_the_reports_first(void)
{
    rig_up(true);
    (void)g.net.port.up(&g.net.port);
    loopback_broker_refuse(&g.broker, LOOPBACK_SILENT, 1u);
    const air_sample_t r = reading(800.0f);
    drive(ADP_NET_SIM_CONNECT_MS + 500u, NULL, &r);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_CONNECTING);
    reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
    HAC_CHECK_EQ_U64(step(&r, NULL), now() + REPORT_BATTERY_CONNECT_TIMEOUT_MS);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)g.rep.attempts, 2);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
}

// What the adapter took is not what the broker has: the report counts only once the
// broker has answered for it.
static void a_report_the_broker_never_took_is_said_again_whole(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    drive(ADP_NET_SIM_CONNECT_MS - 1u, NULL, &r);
    loopback_broker_stall(&g.broker, true);
    HAC_CHECK(finish_the_report(&r) >= REPORT_BATTERY_TIMEOUT_MS - ADP_NET_SIM_CONNECT_MS);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_FAILED);
    HAC_CHECK_EQ_INT((int)g.rep.attempts, 1);        // there was a session
    HAC_CHECK_EQ_INT((int)g.rep.state_messages, 1);  // once, however long it waits
    loopback_broker_stall(&g.broker, false);
    const unsigned configs = g.configs;
    const unsigned states = g.states;
    drive(now() + REPORT_BATTERY_RETRY_FIRST_MS + 60000u, NULL, &r);
    HAC_CHECK_EQ_INT((int)(g.configs - configs), HA_ENTITY_COUNT);
    HAC_CHECK_EQ_INT((int)(g.states - states), 1);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
}

static void the_network_lost_in_a_report_ends_it(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    drive(ADP_NET_SIM_CONNECT_MS - 1u, NULL, &r);
    loopback_broker_stall(&g.broker, true);
    drive(now() + 500u, NULL, &r);
    HAC_CHECK(reporter_busy(&g.rep));
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
    adp_net_sim_set_link(&g.net, false);
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.report_ended);
    HAC_CHECK_EQ_INT(note.outcome, LINK_NO_WIFI);
}

static net_state_t failed_state(const port_net_t *self)
{
    (void)self;
    return NET_FAILED;
}

static hal_status_t session_gone(port_telemetry_t *self, const char *topic, const uint8_t *payload,
                                 size_t len, uint8_t qos, bool retain)
{
    (void)self;
    (void)topic;
    (void)payload;
    (void)len;
    (void)qos;
    (void)retain;
    return HAL_ERR_NOT_READY;
}

// The network's own word that it cannot come up, and the adapter's that the session is
// gone, are not waited out: the radio costs all that time.
static void what_cannot_get_through_ends_at_once(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    g.net.port.state = failed_state;
    const air_sample_t r = reading(800.0f);
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.report_began && note.report_ended);
    HAC_CHECK_EQ_INT(note.outcome, LINK_NO_WIFI);

    on_battery(true, REPORTER_ON_CHANGE);
    g.device.port.publish = session_gone;
    (void)step(&r, NULL);
    HAC_CHECK(finish_the_report(&r) < ADP_NET_SIM_CONNECT_MS + 500u);
    HAC_CHECK_EQ_INT((int)g.rep.attempts, 1);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_FAILED);
    HAC_CHECK(!network_wanted());
}

static bool never_connected(const port_telemetry_t *self)
{
    (void)self;
    return false;
}

static bool settled_in_a_session_alone(const port_telemetry_t *self)
{
    return self->is_connected(self);
}

// The broker has everything: a goodbye that never gets through is no failure, and is
// not waited for.
static void a_goodbye_that_hangs_is_cut_short(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    g.device.port.settled = settled_in_a_session_alone;
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    const uint64_t took_ms = finish_the_report(&r);
    HAC_CHECK(took_ms >= ADP_NET_SIM_CONNECT_MS + REPORT_GOODBYE_MS);
    HAC_CHECK(took_ms < ADP_NET_SIM_CONNECT_MS + REPORT_GOODBYE_MS + 500u);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
    HAC_CHECK(!network_wanted());
}

// The network gone while the broker is still to answer, and a session gone with all of
// it said: neither is waited for to the end.
static void what_goes_on_the_way_ends_it_at_once(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    loopback_broker_refuse(&g.broker, LOOPBACK_SILENT, 1u);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    drive(ADP_NET_SIM_CONNECT_MS + 500u, NULL, &r);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_CONNECTING);
    adp_net_sim_set_link(&g.net, false);
    reporter_note_t note;
    (void)step(&r, &note);
    HAC_CHECK(note.report_ended);
    HAC_CHECK_EQ_INT(note.outcome, LINK_NO_WIFI);

    on_battery(true, REPORTER_ON_CHANGE);
    (void)step(&r, NULL);
    drive(ADP_NET_SIM_CONNECT_MS - 1u, NULL, &r);
    loopback_broker_stall(&g.broker, true);
    drive(now() + 500u, NULL, &r);
    HAC_CHECK(g.rep.state_sent && reporter_busy(&g.rep));
    g.device.port.is_connected = never_connected;
    (void)step(&r, &note);
    HAC_CHECK(note.report_ended);
    HAC_CHECK_EQ_INT(note.outcome, LINK_FAILED);
}

static void discovery_is_said_once_a_day(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    drive(23u * HOUR_MS, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.configs, HA_ENTITY_COUNT);
    drive(26u * HOUR_MS, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.configs, 2 * HA_ENTITY_COUNT);
}

static void unplugged_the_session_goes_on_into_the_first_report(void)
{
    rig_up(true);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    const unsigned configs = g.configs;
    reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 1);
    HAC_CHECK_EQ_INT((int)(g.configs - configs), HA_ENTITY_COUNT);  // expire_after is another
    HAC_CHECK_EQ_INT((int)g.states, 2);
    HAC_CHECK(!network_wanted());
}

static void plugged_in_the_session_is_kept_again(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    const unsigned configs = g.configs;
    reporter_set_pace(&g.rep, REPORTER_CONTINUOUS, now());
    HAC_CHECK(network_wanted());
    HAC_CHECK(!reporter_busy(&g.rep));
    drive(now() + ADP_NET_SIM_CONNECT_MS + 5u * REPORT_HEARTBEAT_MS + 100u, NULL, &r);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 2);
    HAC_CHECK_EQ_INT((int)(g.configs - configs), HA_ENTITY_COUNT);
    HAC_CHECK_EQ_INT((int)g.states, 1 + 1 + 5);

    // Unplugged again, its values keep for longer, and discovery says so.
    reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)(g.configs - configs), 2 * HA_ENTITY_COUNT);
}

static void plugged_in_during_a_report_its_session_is_the_one_kept(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    drive(ADP_NET_SIM_CONNECT_MS - 1u, NULL, &r);
    loopback_broker_stall(&g.broker, true);
    drive(now() + 500u, NULL, &r);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
    loopback_broker_stall(&g.broker, false);
    reporter_set_pace(&g.rep, REPORTER_CONTINUOUS, now());
    drive(now() + 5000u, NULL, &r);
    HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 1);
    HAC_CHECK(g.device.sub_count > 0u);  // Home Assistant's birth is listened for again
}

// The chip has slept: the reporter is set up again, and goes on with what it kept.
static void through_a_sleep(void)
{
    reporter_kept_t kept;
    reporter_keep(&g.rep, &kept);
    memset(&g.rep, 0xA5, sizeof(g.rep));
    const reporter_deps_t deps = deps_for(true);
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g.rep, &deps, &cfg), HAL_OK);
    reporter_resume(&g.rep, &kept);
}

static void a_reporter_set_up_again_goes_on_with_what_was_kept(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    const air_sample_t r = reading(800.0f);
    drive(30u * HOUR_MS, NULL, &r);  // past the second day's discovery
    const uint64_t next_ms = step(&r, NULL);
    const uint32_t sessions = g.rep.sessions;
    const uint32_t messages = g.rep.state_messages;
    through_a_sleep();

    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
    HAC_CHECK_EQ_U64(step(&r, NULL), next_ms);
    reporter_status_t st;
    reporter_status(&g.rep, &st);
    HAC_CHECK_EQ_INT((int)st.state_messages, (int)messages);
    HAC_CHECK(st.published);
    HAC_CHECK_EQ_INT(st.last_rssi_dbm, ADP_NET_SIM_DEFAULT_RSSI_DBM);
    // The next report is the next session, without discovery.
    const unsigned configs = g.configs;
    drive(next_ms + 60000u, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, (int)sessions + 1);
    HAC_CHECK_EQ_INT((int)g.configs, (int)configs);
}

// A night without Wi-Fi is no longer for the sleeps in it.
static void its_waits_go_on_growing_through_a_sleep(void)
{
    on_battery(true, REPORTER_ON_CHANGE);
    adp_net_sim_set_link(&g.net, false);
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    const uint64_t next_ms = step(&r, NULL);
    HAC_CHECK(next_ms > now() + REPORT_BATTERY_RETRY_FIRST_MS / 2u);
    through_a_sleep();
    HAC_CHECK_EQ_U64(step(&r, NULL), next_ms);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_NO_WIFI);
    fake_clock_advance(&g.clock, next_ms - now());
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)g.rep.report_retry_ms, 2 * REPORT_BATTERY_RETRY_FIRST_MS);
}

// --- a newer firmware (ADR 0067) ----------------------------------------------------------

#define OFFER_TOPIC "homeair/test-device/firmware/offer"
#define INSTALL_TOPIC "homeair/test-device/firmware/install"
#define FIRMWARE_TOPIC "homeair/test-device/firmware/state"
#define HEX64 "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define OFFER_OF(version) version " 1748336 " HEX64 " " HEX64 HEX64 " http://pi/" version ".bin"
#define SAID(installed, latest, installing)                                 \
    "{\"installed_version\":\"" installed "\",\"latest_version\":\"" latest \
    "\",\"in_progress\":" installing "}"

static void take_firmware(void)
{
    reporter_deps_t deps = deps_for(true);
    deps.discovery.takes_firmware = true;
    deps.discovery.device.sw_version = "v0.6.1";
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g.rep, &deps, &cfg), HAL_OK);
}

static void kept_by_the_broker(const char *topic, const char *payload)
{
    ha_publishes(topic, payload, true);
}

static bool broker_has(const char *topic, const char *payload)
{
    const loopback_message_t *m = loopback_broker_retained(&g.broker, topic);
    return (payload == NULL)
               ? m == NULL
               : m != NULL && m->len == strlen(payload) && memcmp(m->payload, payload, m->len) == 0;
}

// How often the device has published to `topic`, and where in what the broker saw it last did.
static unsigned times_said(const char *topic, size_t *last)
{
    unsigned n = 0u;
    for (size_t i = 0u; i < g.n_seen; ++i) {
        if (g.seen[i].event == LOOPBACK_EVENT_MESSAGE &&
            strcmp(g.seen[i].client, "test-device") == 0 && strcmp(g.seen[i].topic, topic) == 0) {
            ++n;
            *last = i;
        }
    }
    return n;
}

static unsigned firmware_said(void)
{
    size_t last = 0u;
    return times_said(FIRMWARE_TOPIC, &last);
}

// A step for whatever is owed; whether it brought a command.
static bool asked_to_install(const air_sample_t *r)
{
    reporter_note_t note;
    (void)step(r, &note);
    return note.install;
}

// Said once, when all that the broker had kept has been heard: an offer among it does not go and
// come again in Home Assistant at every session.
static void a_session_says_what_runs_and_what_is_offered(void)
{
    rig_up(true);
    take_firmware();
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_UNKNOWN);
    HAC_CHECK(reporter_offer(&g.rep) == NULL);
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    drive(now() + 1000u, NULL, &r);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_OFFER);
    HAC_CHECK(strcmp(reporter_offer(&g.rep)->version, "v0.6.2") == 0);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "false")));
    HAC_CHECK(loopback_broker_retained(&g.broker,
                                       "homeassistant/update/test-device/firmware/config") != NULL);
    HAC_CHECK_EQ_INT((int)g.states, 1);

    // The next session says it anew, and once again.
    drive(now() + REPORT_SESSION_WORKED_MS, NULL, &r);
    drop_the_session();
    drive(now() + 1000u, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 2);
    HAC_CHECK_EQ_INT((int)firmware_said(), 2);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "false")));
}

// The broker's answer comes in its own time: until then nothing is said, least of all that there
// is no offer, and the loop looks again by itself.
static void nothing_is_said_of_it_before_the_broker_has_been_heard_out(void)
{
    rig_up(true);
    take_firmware();
    const air_sample_t r = reading(800.0f);
    loopback_broker_stall(&g.broker, true);
    connect_now(&r);
    reporter_note_t note;
    for (unsigned i = 0u; i < 5u; ++i) {
        HAC_CHECK_EQ_U64(step(&r, &note), now() + REPORT_SETTLE_POLL_MS);
        fake_clock_advance(&g.clock, REPORT_SETTLE_POLL_MS);
    }
    HAC_CHECK_EQ_INT((int)firmware_said(), 0);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_UNKNOWN);
    loopback_broker_stall(&g.broker, false);
    HAC_CHECK(step(&r, &note) > now() + REPORT_SETTLE_POLL_MS);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_NONE);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.1", "false")));
}

static void an_offer_comes_changes_and_goes_within_a_session(void)
{
    rig_up(true);
    take_firmware();
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    (void)step(&r, NULL);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_NONE);

    static const struct {
        const char *offer;
        const char *said;
        firmware_news_t news;
    } CASES[] = {
        {OFFER_OF("v0.6.2"), SAID("v0.6.1", "v0.6.2", "false"), FIRMWARE_NEWS_OFFER},
        {OFFER_OF("v0.7.0"), SAID("v0.6.1", "v0.7.0", "false"), FIRMWARE_NEWS_OFFER},
        {OFFER_OF("v0.6.0"), SAID("v0.6.1", "v0.6.1", "false"), FIRMWARE_NEWS_NONE},
        {OFFER_OF("v0.6.3"), SAID("v0.6.1", "v0.6.3", "false"), FIRMWARE_NEWS_OFFER},
        {"", SAID("v0.6.1", "v0.6.1", "false"), FIRMWARE_NEWS_NONE},
        {OFFER_OF("v0.6.4"), SAID("v0.6.1", "v0.6.4", "false"), FIRMWARE_NEWS_OFFER},
        {"v0.6.5 is out", SAID("v0.6.1", "v0.6.1", "false"), FIRMWARE_NEWS_NONE},
    };
    for (size_t i = 0u; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
        kept_by_the_broker(OFFER_TOPIC, CASES[i].offer);
        (void)step(&r, NULL);
        hac_test_check(broker_has(FIRMWARE_TOPIC, CASES[i].said), CASES[i].said, __FILE__, (int)i);
        HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), CASES[i].news);
        HAC_CHECK((reporter_offer(&g.rep) != NULL) == (CASES[i].news == FIRMWARE_NEWS_OFFER));
    }
    const unsigned said = firmware_said();
    kept_by_the_broker(OFFER_TOPIC, "");
    (void)step(&r, NULL);
    HAC_CHECK_EQ_INT((int)firmware_said(), (int)said);
}

static void an_offer_taken_back_in_an_outage_is_gone_after_it(void)
{
    rig_up(true);
    take_firmware();
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    drive(now() + REPORT_SESSION_WORKED_MS, NULL, &r);
    adp_telemetry_loopback_set_link(&g.device, false, now());
    kept_by_the_broker(OFFER_TOPIC, "");
    (void)step(&r, NULL);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_OFFER);  // not known yet
    adp_telemetry_loopback_set_link(&g.device, true, now());
    drive(now() + 2u * REPORT_BACKOFF_MAX_MS, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 2);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_NONE);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.1", "false")));
}

// The command is off the broker before anybody acts on it, and is passed on once.
static void a_command_is_cleared_and_passed_on_once(void)
{
    rig_up(true);
    take_firmware();
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    (void)step(&r, NULL);
    kept_by_the_broker(INSTALL_TOPIC, "install");
    HAC_CHECK(asked_to_install(&r));
    HAC_CHECK(broker_has(INSTALL_TOPIC, NULL));
    for (unsigned i = 0u; i < 3u; ++i) {
        fake_clock_advance(&g.clock, 1000u);
        HAC_CHECK(!asked_to_install(&r));
    }
    size_t last = 0u;
    HAC_CHECK_EQ_INT((int)times_said(INSTALL_TOPIC, &last), 1);

    // It is being installed: Home Assistant shows so, and that it ended.
    reporter_set_installing(&g.rep, true);
    (void)step(&r, NULL);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "true")));
    const unsigned said = firmware_said();
    reporter_set_installing(&g.rep, true);
    (void)step(&r, NULL);
    HAC_CHECK_EQ_INT((int)firmware_said(), (int)said);
    reporter_set_installing(&g.rep, false);
    (void)step(&r, NULL);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "false")));
}

static void a_command_that_is_none_or_has_nothing_to_install_is_cleared_alone(void)
{
    rig_up(true);
    take_firmware();
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    (void)step(&r, NULL);
    kept_by_the_broker(INSTALL_TOPIC, "install");  // and nothing is offered
    HAC_CHECK(!asked_to_install(&r));
    HAC_CHECK(broker_has(INSTALL_TOPIC, NULL));
    // Nor is it kept for an offer that comes later.
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    HAC_CHECK(!asked_to_install(&r));

    kept_by_the_broker(INSTALL_TOPIC, "INSTALL");
    HAC_CHECK(!asked_to_install(&r));
    HAC_CHECK(broker_has(INSTALL_TOPIC, NULL));
}

// The broker sends what it kept in an order of its own: a command before the offer it is for is a
// command for it all the same.
static void a_command_kept_from_before_the_session_waits_for_the_offer(void)
{
    rig_up(true);
    take_firmware();
    kept_by_the_broker(INSTALL_TOPIC, "install");
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    const air_sample_t r = reading(800.0f);
    port_net_t *net = adp_net_sim_port(&g.net);
    (void)net->up(net);
    fake_clock_advance(&g.clock, ADP_NET_SIM_CONNECT_MS);
    HAC_CHECK(!asked_to_install(&r));  // what has been heard may not be all there is
    HAC_CHECK(asked_to_install(&r));
    HAC_CHECK(broker_has(INSTALL_TOPIC, NULL));
}

// ... in a session where the offer comes later than the first answer of the broker.
static void a_command_heard_before_the_broker_is_heard_out_waits(void)
{
    rig_up(true);
    take_firmware();
    kept_by_the_broker(INSTALL_TOPIC, "install");
    const air_sample_t r = reading(800.0f);
    loopback_broker_stall(&g.broker, true);
    connect_now(&r);
    HAC_CHECK(!asked_to_install(&r));
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    HAC_CHECK(!asked_to_install(&r));
    loopback_broker_stall(&g.broker, false);
    HAC_CHECK(asked_to_install(&r));
}

// The device's telemetry with one call of it replaced.
static void through_a_port_of_its_own(void)
{
    g_inner = *adp_telemetry_loopback_port(&g.device);
    reporter_deps_t deps = deps_for(true);
    deps.telemetry = &g_inner;
    deps.discovery.takes_firmware = true;
    deps.discovery.device.sw_version = "v0.6.1";
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g.rep, &deps, &cfg), HAL_OK);
}

static bool an_offer_comes_as_it_settles(const port_telemetry_t *self)
{
    const port_telemetry_t *device = adp_telemetry_loopback_port(&g.device);
    (void)self;
    if (loopback_broker_retained(&g.broker, OFFER_TOPIC) == NULL) {
        kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    }
    return device->settled(device);
}

// On the board another task takes what arrives: a message may be there with the answer that
// nothing is on its way, and after the step has looked.
static void what_arrives_with_the_last_answer_is_heard(void)
{
    rig_up(true);
    through_a_port_of_its_own();
    g_inner.settled = an_offer_comes_as_it_settles;
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "false")));
}

static hal_status_t no_room_for_the_clearing(port_telemetry_t *self, const char *topic,
                                             const uint8_t *payload, size_t len, uint8_t qos,
                                             bool retain)
{
    port_telemetry_t *device = adp_telemetry_loopback_port(&g.device);
    (void)self;
    return (strcmp(topic, INSTALL_TOPIC) == 0)
               ? HAL_ERR_NO_MEM
               : device->publish(device, topic, payload, len, qos, retain);
}

// Carried out while the broker still had it, it would be carried out again after the restart.
static void a_command_that_cannot_be_cleared_yet_waits(void)
{
    rig_up(true);
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    through_a_port_of_its_own();
    g_inner.publish = no_room_for_the_clearing;
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    (void)step(&r, NULL);
    kept_by_the_broker(INSTALL_TOPIC, "install");
    for (unsigned i = 0u; i < 3u; ++i) {
        HAC_CHECK(!asked_to_install(&r));
        fake_clock_advance(&g.clock, g.rep.cfg.retry_ms);
    }
    g_inner.publish = adp_telemetry_loopback_port(&g.device)->publish;
    HAC_CHECK(asked_to_install(&r));
    HAC_CHECK(broker_has(INSTALL_TOPIC, NULL));
}

static void a_command_taken_back_in_an_outage_is_none(void)
{
    rig_up(true);
    take_firmware();
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    kept_by_the_broker(INSTALL_TOPIC, "install");
    const air_sample_t r = reading(800.0f);
    loopback_broker_stall(&g.broker, true);
    connect_now(&r);
    HAC_CHECK(!asked_to_install(&r));  // heard, and the broker not heard out
    adp_telemetry_loopback_set_link(&g.device, false, now());
    loopback_broker_stall(&g.broker, false);
    kept_by_the_broker(INSTALL_TOPIC, "");
    adp_telemetry_loopback_set_link(&g.device, true, now());
    bool asked = false;
    for (unsigned i = 0u; i < 2u * REPORT_BACKOFF_MAX_MS / 1000u; ++i) {
        asked = asked_to_install(&r) || asked;
        fake_clock_advance(&g.clock, 1000u);
    }
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 2);
    HAC_CHECK(!asked);
}

// A battery's session, which ends when all is said, and listens first.
static void a_report_hears_what_the_broker_kept_before_its_goodbye(void)
{
    rig_up(true);
    take_firmware();
    reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_NONE);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);
    HAC_CHECK_EQ_INT(g.seen[g.n_seen - 1u].event, LOOPBACK_EVENT_DISCONNECTED);

    // Nothing new: nothing is said of it, nor is discovery.
    drive(now() + HOUR_MS, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 2);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);

    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    drive(now() + HOUR_MS, NULL, &r);
    HAC_CHECK_EQ_INT((int)g.rep.sessions, 3);
    HAC_CHECK_EQ_INT((int)firmware_said(), 2);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "false")));
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_OFFER);
    HAC_CHECK_EQ_INT((int)g.configs, HA_ENTITY_COUNT);  // discovery still once
}

// The next report hears nothing new, and Home Assistant has still to be told.
static void an_offer_heard_in_a_report_that_failed_is_said_in_the_next(void)
{
    rig_up(true);
    take_firmware();
    reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);

    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    loopback_broker_stall(&g.broker, true);
    drive(now() + HOUR_MS, NULL, &r);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_FAILED);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_OFFER);
    HAC_CHECK_EQ_INT((int)firmware_said(), 1);
    loopback_broker_stall(&g.broker, false);
    drive(now() + HOUR_MS, NULL, &r);
    HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
    HAC_CHECK_EQ_INT((int)firmware_said(), 2);
    HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "false")));
}

// The network is needed for what was asked: the session goes on into the pace of a device that is
// installing. One that does not install after all says goodbye.
static void a_report_with_a_command_in_it_does_not_end(void)
{
    for (unsigned installs = 0u; installs < 2u; ++installs) {
        rig_up(true);
        take_firmware();
        reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
        kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
        kept_by_the_broker(INSTALL_TOPIC, "install");
        const air_sample_t r = reading(800.0f);
        (void)step(&r, NULL);
        const uint64_t until_ms = now() + 10000u;
        bool asked = false;
        while (!asked && now() < until_ms) {
            fake_clock_advance(&g.clock, 50u);
            asked = asked_to_install(&r);
        }
        HAC_CHECK(asked && reporter_busy(&g.rep));
        HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
        if (installs == 0u) {
            (void)finish_the_report(&r);
            HAC_CHECK_EQ_INT(reporter_link(&g.rep), LINK_SENT);
            continue;
        }
        reporter_set_pace(&g.rep, REPORTER_CONTINUOUS, now());
        reporter_set_installing(&g.rep, true);
        drive(now() + 5000u, NULL, &r);
        HAC_CHECK(network_wanted());
        HAC_CHECK_EQ_INT((int)g.rep.sessions, 1);
        HAC_CHECK_EQ_INT(g.rep.state, REPORTER_ONLINE);
        HAC_CHECK(broker_has(FIRMWARE_TOPIC, SAID("v0.6.1", "v0.6.2", "true")));
        size_t last = 0u;
        HAC_CHECK_EQ_INT((int)times_said(INSTALL_TOPIC, &last), 1);
    }
}

static void an_offer_is_kept_through_a_sleep(void)
{
    rig_up(true);
    take_firmware();
    reporter_set_pace(&g.rep, REPORTER_ON_CHANGE, now());
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    const air_sample_t r = reading(800.0f);
    (void)step(&r, NULL);
    (void)finish_the_report(&r);
    reporter_kept_t kept;
    reporter_keep(&g.rep, &kept);
    memset(&g.rep, 0xA5, sizeof(g.rep));
    take_firmware();
    reporter_resume(&g.rep, &kept);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_OFFER);
    HAC_CHECK(strcmp(reporter_offer(&g.rep)->url, "http://pi/v0.6.2.bin") == 0);
}

static void a_device_that_takes_no_firmware_neither_asks_nor_says(void)
{
    rig_up(true);
    kept_by_the_broker(OFFER_TOPIC, OFFER_OF("v0.6.2"));
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    HAC_CHECK_EQ_INT((int)g.device.sub_count, 1);
    reporter_set_installing(&g.rep, true);
    drive(now() + 1000u, NULL, &r);
    HAC_CHECK_EQ_INT((int)firmware_said(), 0);
    HAC_CHECK_EQ_INT(reporter_firmware_news(&g.rep), FIRMWARE_NEWS_UNKNOWN);
    HAC_CHECK(reporter_offer(&g.rep) == NULL);
    HAC_CHECK_EQ_INT(reporter_firmware_news(NULL), FIRMWARE_NEWS_UNKNOWN);
    HAC_CHECK(reporter_offer(NULL) == NULL);
}

static void init_refuses_what_could_never_be_published(void)
{
    rig_up(true);
    reporter_t r;
    reporter_config_t cfg = reporter_config_default();
    reporter_deps_t deps = deps_for(true);

    cfg.policy.heartbeat_ms = 0u;
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);
    cfg.policy.heartbeat_ms = 1500u;  // discovery speaks whole seconds
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);
    cfg.policy.heartbeat_ms = (HA_DISCOVERY_HEARTBEAT_MAX_S + 1u) * 1000u;
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);

    cfg = reporter_config_default();
    deps.discovery.device.name = NULL;  // no config can be built
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);
    deps = deps_for(true);
    deps.topics = NULL;
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);
    deps = deps_for(true);
    deps.telemetry = NULL;
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);
    deps = deps_for(true);
    deps.discovery.takes_firmware = true;  // and no word of which one runs
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_ERR_INVALID_ARG);

    // A reporter that refused to start does nothing at all.
    const air_sample_t reading_ = reading(800.0f);
    HAC_CHECK_EQ_U64(step_one(&r, &reading_, NULL), REPORTER_NO_DEADLINE);

    // The heartbeat discovery announces is the policy's.
    cfg = reporter_config_default();
    deps = deps_for(true);
    HAC_CHECK_EQ_INT(reporter_init(&r, &deps, &cfg), HAL_OK);
    HAC_CHECK_EQ_U64(r.discovery.heartbeat_s, REPORT_HEARTBEAT_MS / 1000u);
}

// The supply goes with every state, and its level brings none about: a battery's percent
// is no news worth a session.
static void the_supply_rides_along(void)
{
    rig_up(true);
    g.power_source = POWER_SOURCE_BATTERY;
    g.battery_percent = measurement_ok(87.0f, TS, 3u);
    g.battery_mv = measurement_ok(3985.0f, TS, 3u);
    const air_sample_t r = reading(800.0f);
    connect_now(&r);
    HAC_CHECK(strstr(g.last_state, "\"battery\":87,\"battery_mv\":3985,"
                                   "\"power_source\":\"battery\",") != NULL);
    const uint32_t states = g.states;
    g.battery_percent = measurement_ok(12.0f, TS, 3u);
    (void)step(&r, NULL);
    HAC_CHECK_EQ_INT(g.states, states);
    drive(now() + REPORT_HEARTBEAT_MS + 1000u, NULL, &r);
    HAC_CHECK(g.states > states);
    HAC_CHECK(strstr(g.last_state, "\"battery\":12,") != NULL);
}

int main(void)
{
    HAC_RUN(the_first_session_sends_online_every_config_and_the_state);
    HAC_RUN(the_supply_rides_along);
    HAC_RUN(the_heartbeat_sends_the_state_every_minute);
    HAC_RUN(an_outage_publishes_nothing_and_the_next_session_everything);
    HAC_RUN(a_session_that_worked_comes_back_at_once_when_dropped);
    HAC_RUN(sessions_that_drop_young_back_off);
    HAC_RUN(the_network_back_ends_the_backoff);
    HAC_RUN(two_clients_with_one_id_do_not_storm);
    HAC_RUN(home_assistant_starting_brings_discovery_again);
    HAC_RUN(a_kept_birth_is_not_a_restart);
    HAC_RUN(a_refused_publish_is_tried_again_with_the_newest_reading);
    HAC_RUN(refused_attempts_back_off_and_are_logged_once);
    HAC_RUN(the_backoff_stops_at_its_ceiling);
    HAC_RUN(sessions_that_take_nothing_back_off);
    HAC_RUN(an_attempt_never_answered_is_given_up);
    HAC_RUN(a_days_state_messages_stay_within_bounds);
    HAC_RUN(without_a_network_port_the_link_is_assumed_and_rssi_is_null);
    HAC_RUN(the_link_and_the_status_follow_the_network_and_the_session);
    HAC_RUN(a_report_has_a_session_and_a_network_of_its_own);
    HAC_RUN(discovery_expects_the_slower_heartbeat);
    HAC_RUN(the_next_report_is_for_a_change_or_near_the_hour);
    HAC_RUN(a_report_waits_for_what_it_is_to_carry);
    HAC_RUN(it_says_what_a_report_will_carry_and_what_the_last_did);
    HAC_RUN(what_a_report_began_for_goes_out_though_the_air_moved_back);
    HAC_RUN(co2_and_iaq_have_to_move_further_for_a_batterys_report);
    HAC_RUN(a_low_battery_reports_statuses_and_the_hour_alone);
    HAC_RUN(without_wifi_a_report_is_given_up_and_the_next_is_later_each_time);
    HAC_RUN(a_broker_that_does_not_answer_is_asked_once_more);
    HAC_RUN(a_broker_that_refuses_or_says_nothing_twice_fails_the_report);
    HAC_RUN(the_wait_before_the_second_attempt_is_a_deadline);
    HAC_RUN(no_second_attempt_outlasts_its_report);
    HAC_RUN(unplugged_while_connecting_the_attempt_is_the_reports_first);
    HAC_RUN(a_report_the_broker_never_took_is_said_again_whole);
    HAC_RUN(the_network_lost_in_a_report_ends_it);
    HAC_RUN(what_cannot_get_through_ends_at_once);
    HAC_RUN(a_goodbye_that_hangs_is_cut_short);
    HAC_RUN(what_goes_on_the_way_ends_it_at_once);
    HAC_RUN(discovery_is_said_once_a_day);
    HAC_RUN(unplugged_the_session_goes_on_into_the_first_report);
    HAC_RUN(plugged_in_the_session_is_kept_again);
    HAC_RUN(plugged_in_during_a_report_its_session_is_the_one_kept);
    HAC_RUN(a_reporter_set_up_again_goes_on_with_what_was_kept);
    HAC_RUN(its_waits_go_on_growing_through_a_sleep);
    HAC_RUN(a_session_says_what_runs_and_what_is_offered);
    HAC_RUN(nothing_is_said_of_it_before_the_broker_has_been_heard_out);
    HAC_RUN(an_offer_comes_changes_and_goes_within_a_session);
    HAC_RUN(an_offer_taken_back_in_an_outage_is_gone_after_it);
    HAC_RUN(a_command_is_cleared_and_passed_on_once);
    HAC_RUN(a_command_that_is_none_or_has_nothing_to_install_is_cleared_alone);
    HAC_RUN(a_command_kept_from_before_the_session_waits_for_the_offer);
    HAC_RUN(a_command_heard_before_the_broker_is_heard_out_waits);
    HAC_RUN(what_arrives_with_the_last_answer_is_heard);
    HAC_RUN(a_command_that_cannot_be_cleared_yet_waits);
    HAC_RUN(a_command_taken_back_in_an_outage_is_none);
    HAC_RUN(a_report_hears_what_the_broker_kept_before_its_goodbye);
    HAC_RUN(an_offer_heard_in_a_report_that_failed_is_said_in_the_next);
    HAC_RUN(a_report_with_a_command_in_it_does_not_end);
    HAC_RUN(an_offer_is_kept_through_a_sleep);
    HAC_RUN(a_device_that_takes_no_firmware_neither_asks_nor_says);
    HAC_RUN(init_refuses_what_could_never_be_published);
    return hac_test_summary();
}
