// SPDX-License-Identifier: Apache-2.0

#include "sim_telemetry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal_status.h"
#include "reporting/ha_discovery.h"
#include "reporting/mqtt_payload.h"
#include "reporting/publish_policy.h"
#include "sim_power.h"

// The MQTT topics' prefix: requirements 10.1's example.
#define SIM_MQTT_PREFIX "homeair"

// Room for what --net-script can say is wrong.
#define SIM_NET_SCRIPT_ERROR_MAX 160u

// A kept payload the summary prints as text, when it is no longer than this.
#define SIM_BROKER_SHOWN_MAX 32u

static void count_topic(sim_telemetry_t *t, const char *topic)
{
    for (size_t i = 0u; i < t->topics_counted; ++i) {
        if (strcmp(t->counts[i].topic, topic) == 0) {
            t->counts[i].messages++;
            return;
        }
    }
    if (t->topics_counted >= SIM_BROKER_TOPICS) {
        t->uncounted++;
        return;
    }
    sim_topic_count_t *c = &t->counts[t->topics_counted++];
    snprintf(c->topic, sizeof(c->topic), "%s", topic);
    c->messages = 1u;
}

static void print_payload(const loopback_message_t *m)
{
    if (m->len == 0u) {
        printf("(empty)");
    } else {
        printf("%.*s", (int)m->len, (const char *)m->payload);
    }
}

// What the broker does, as it does it.
static void broker_tap(void *ctx, loopback_event_t event, const char *client,
                       const loopback_message_t *m, uint64_t at_ms)
{
    sim_telemetry_t *t = (sim_telemetry_t *)ctx;
    const unsigned long long at = (unsigned long long)at_ms;
    switch (event) {
        case LOOPBACK_EVENT_MESSAGE:
            count_topic(t, m->topic);
            if (t->mode == SIM_TELEMETRY_STDOUT) {
                printf("[broker] %s %s qos=%u retain=%d ", client, m->topic, m->qos,
                       m->retain ? 1 : 0);
                print_payload(m);
                printf("\n");
            }
            return;
        case LOOPBACK_EVENT_WILL:
            printf("[broker] last will of %s: %s ", client, m->topic);
            print_payload(m);
            printf(" now_ms=%llu\n", at);
            return;
        case LOOPBACK_EVENT_CONNECTED:
            printf("[broker] %s connected now_ms=%llu\n", client, at);
            return;
        case LOOPBACK_EVENT_DISCONNECTED:
            printf("[broker] %s disconnected now_ms=%llu\n", client, at);
            return;
        case LOOPBACK_EVENT_DROPPED:
            printf("[broker] %s dropped: its network went now_ms=%llu\n", client, at);
            return;
        case LOOPBACK_EVENT_TAKEN_OVER:
            printf("[broker] %s taken over by a new connection now_ms=%llu\n", client, at);
            return;
        case LOOPBACK_EVENT_REFUSED:
            printf("[broker] %s refused now_ms=%llu\n", client, at);
            return;
    }
}

static void telemetry_woken(void *ctx)
{
    atomic_store(&((sim_telemetry_t *)ctx)->woken, true);
}

// The board's names, the simulator's model.
static ha_discovery_t sim_discovery(sensor_caps_t caps, bool has_power, const char *running)
{
    ha_discovery_t d;
    memset(&d, 0, sizeof(d));
    d.device.name = "Home Air Monitor (simulator)";
    d.device.manufacturer = "home-air-monitor";
    d.device.model = "simulator";
    d.device.sw_version = running;
    d.origin.name = "home-air-monitor";
    d.origin.support_url = "https://github.com/mikhailkalina/home-air-monitor";
    d.caps = caps;
    d.has_rssi = true;
    d.has_battery = has_power;
    d.has_power_source = has_power;
    d.takes_firmware = true;
    return d;
}

#ifdef HAC_SIM_MQTT
// --broker's client: the URL's broker, the user --mqtt-user names, the
// password from the environment.
static bool start_mqtt(sim_telemetry_t *t, const sim_args_t *args, const port_log_t *log)
{
    char err[SIM_MQTT_ERROR_MAX];
    const adp_telemetry_mqtt_url_t url = args->broker_url;
    const char *password = getenv(SIM_MQTT_PASSWORD_ENV);
    if (password != NULL && args->mqtt_user == NULL) {
        printf("[sim] %s is set, but --mqtt-user is not: no password is sent -- MQTT sends "
               "none without a user name\n",
               SIM_MQTT_PASSWORD_ENV);
        password = NULL;
    }
    const adp_telemetry_mqtt_config_t cfg = {
        .host = url.host,
        .port = url.port,
        .username = args->mqtt_user,
        .password = password,
        .log = log,
    };
    t->mqtt = adp_telemetry_mqtt_create(&cfg, err, sizeof(err));
    if (t->mqtt == NULL) {
        fprintf(stderr, "--broker: %s\n", err);
        return false;
    }
    adp_telemetry_mqtt_set_waker(t->mqtt, telemetry_woken, t);
    adp_net_sim_set_listener(&t->net, adp_telemetry_mqtt_net_listener, t->mqtt);
    printf("[sim] broker %s:%u over libmosquitto %s, %s%s%s\n", url.host, (unsigned)url.port,
           adp_telemetry_mqtt_library_version(), (args->mqtt_user != NULL) ? "user " : "no user",
           (args->mqtt_user != NULL) ? args->mqtt_user : "",
           (args->mqtt_user == NULL) ? ""
           : (password != NULL)      ? " (the password from " SIM_MQTT_PASSWORD_ENV ")"
                                     : " (no password: " SIM_MQTT_PASSWORD_ENV " is not set)");
    return true;
}
#endif

static void print_start(const sim_telemetry_t *t, const sim_args_t *args)
{
    if (t->mode == SIM_TELEMETRY_BROKER) {
        printf("[sim] telemetry: a real broker, device id %s, topics %s/..., in real time "
               "x%.4g: Home Assistant stamps each state with its arrival\n",
               t->topics.device_id, t->topics.base, args->time_scale);
    } else {
        printf("[sim] telemetry: %s, a broker model in memory, device id %s, topics %s/...\n",
               (t->mode == SIM_TELEMETRY_STDOUT) ? "stdout" : "loopback", t->topics.device_id,
               t->topics.base);
    }
}

static port_telemetry_t *client_port(sim_telemetry_t *t)
{
#ifdef HAC_SIM_MQTT
    if (t->mode == SIM_TELEMETRY_BROKER) {
        return adp_telemetry_mqtt_port(t->mqtt);
    }
#endif
    return adp_telemetry_loopback_port(&t->client);
}

static bool set_up_reporter(sim_telemetry_t *t, const port_log_t *log)
{
    const reporter_deps_t deps = {
        .telemetry = client_port(t),
        .net = adp_net_sim_port(&t->net),
        .log = log,
        .topics = &t->topics,
        .discovery = sim_discovery(t->caps, t->has_power, t->running),
    };
    const reporter_config_t cfg = reporter_config_default();
    return reporter_init(&t->reporter, &deps, &cfg) == HAL_OK;
}

static void show_network(sim_telemetry_t *t, uint64_t now_ms)
{
    const port_net_t *net = &t->net.port;
    const net_state_t s = net->state(net);
    if (s != t->net_shown) {
        printf("[net] %s now_ms=%llu\n", port_net_state_name(s), (unsigned long long)now_ms);
        t->net_shown = s;
    }
}

void sim_telemetry_switch_off(sim_telemetry_t *t, uint64_t now_ms)
{
    show_network(t, now_ms);
    memset(&t->reporter, SIM_LOST_MEMORY, sizeof(t->reporter));
}

void sim_telemetry_reboot(sim_telemetry_t *t, const port_log_t *log)
{
    (void)set_up_reporter(t, log);  // it was set up once with the same
}

bool sim_telemetry_start(sim_telemetry_t *t, const sim_args_t *args, sensor_caps_t caps,
                         const char *running, const port_clock_t *clock, const port_log_t *log)
{
    memset(t, 0, sizeof(*t));
    atomic_init(&t->woken, false);
    t->mode = args->telemetry;
    t->broker_host = args->broker_url.host;
    t->caps = caps;
    t->has_power = args->power != NULL;
    t->running = running;
    if (mqtt_topics_init(&t->topics, SIM_MQTT_PREFIX, args->device_id,
                         MQTT_DISCOVERY_PREFIX_DEFAULT) != HAL_OK) {
        fprintf(stderr, "--device-id: \"%s\" is not 1 to %u characters of [A-Za-z0-9_-]\n",
                args->device_id, (unsigned)MQTT_DEVICE_ID_MAX);
        return false;
    }
    adp_net_sim_init(&t->net, clock);
    if (t->mode == SIM_TELEMETRY_BROKER) {
#ifdef HAC_SIM_MQTT
        if (!start_mqtt(t, args, log)) {
            return false;
        }
#else
        return false;  // sim_args_parse() refused --broker already
#endif
    } else {
        loopback_broker_init(&t->broker, clock);
        loopback_broker_set_tap(&t->broker, broker_tap, t);
        (void)adp_telemetry_loopback_init(&t->client, &t->broker);
        adp_telemetry_loopback_set_waker(&t->client, telemetry_woken, t);
        adp_net_sim_set_listener(&t->net, adp_telemetry_loopback_net_listener, &t->client);
    }
    if (args->net_script != NULL) {
        char err[SIM_NET_SCRIPT_ERROR_MAX];
        if (adp_net_sim_add_script(&t->net, args->net_script, err, sizeof(err)) != HAL_OK) {
            fprintf(stderr, "--net-script: %s\n", err);
            return false;
        }
    }
    if (!set_up_reporter(t, log)) {
        fprintf(stderr, "cannot start the reporter\n");
        return false;
    }
    // The composition brings the network up, once; on a battery the reporter does, for
    // each report, from the first on.
    port_net_t *net = adp_net_sim_port(&t->net);
    (void)net->up(net);
    t->net_shown = NET_DOWN;
    print_start(t, args);
    return true;
}

static bool has_loopback(const sim_telemetry_t *t)
{
    return t->mode != SIM_TELEMETRY_BROKER;
}

uint64_t sim_telemetry_next_ms(sim_telemetry_t *t)
{
    t->net_at = adp_net_sim_next_ms(&t->net);
    t->broker_at =
        has_loopback(t) ? loopback_broker_next_ms(&t->broker) : LOOPBACK_BROKER_NO_DEADLINE;
    return (t->net_at < t->broker_at) ? t->net_at : t->broker_at;
}

bool sim_telemetry_wakes(sim_telemetry_t *t, uint64_t now_ms)
{
    if (has_loopback(t) && now_ms >= t->broker_at) {
        loopback_broker_service(&t->broker);
    }
    if (now_ms < t->net_at) {
        return atomic_load(&t->woken);
    }
    (void)t->net.port.state(&t->net.port);  // it moves on when it is asked
    return true;
}

void sim_telemetry_before_step(sim_telemetry_t *t, uint64_t now_ms)
{
    show_network(t, now_ms);
    atomic_store(&t->woken, false);
}

const char *sim_telemetry_broker(const sim_telemetry_t *t)
{
    return has_loopback(t) ? "a model in memory" : t->broker_host;
}

static void print_reporter(const reporter_t *r)
{
    printf("[sim] telemetry: %u sessions, %u lost, %u attempts (%u failed); %u state messages "
           "(",
           r->sessions, r->sessions_lost, r->attempts, r->attempts_failed, r->state_messages);
    for (unsigned i = 1u; i < (unsigned)PUBLISH_REASON_COUNT; ++i) {
        printf("%s%s %u", (i > 1u) ? ", " : "", publish_policy_reason_name((publish_reason_t)i),
               r->state_by_reason[i]);
    }
    printf("), %u discovery configs, %u births, %u refused\n", r->discovery_messages, r->births,
           r->refusals);
}

void sim_telemetry_summary(const sim_telemetry_t *t, bool slept)
{
    if (!slept) {
        print_reporter(&t->reporter);
    }
#ifdef HAC_SIM_MQTT
    if (t->mqtt != NULL) {
        const adp_telemetry_mqtt_stats_t m = adp_telemetry_mqtt_stats(t->mqtt);
        printf("[mqtt] %u attempts: %u sessions, %u refused, %u without a connection; %u lost, "
               "%u silenced by the network; %u messages published, %u acknowledged; %u received, "
               "%u dropped\n",
               m.attempts, m.sessions, m.refused, m.no_connection, m.lost, m.severed, m.published,
               m.acknowledged, m.received, m.inbox_dropped);
        return;
    }
#endif
    for (size_t i = 0u; i < t->topics_counted; ++i) {
        const sim_topic_count_t *c = &t->counts[i];
        printf("[broker] %s: %u messages", c->topic, c->messages);
        const loopback_message_t *kept = loopback_broker_retained(&t->broker, c->topic);
        if (kept == NULL) {
            printf(", nothing kept\n");
        } else if (kept->len <= SIM_BROKER_SHOWN_MAX) {
            printf(", kept: %.*s\n", (int)kept->len, (const char *)kept->payload);
        } else {
            printf(", kept: %zu bytes\n", kept->len);
        }
    }
    printf("[broker] %u wills published, %u sessions, %u refused\n", t->broker.wills_published,
           t->broker.sessions, t->broker.refused);
}

void sim_telemetry_end(sim_telemetry_t *t)
{
#ifdef HAC_SIM_MQTT
    if (t->mqtt != NULL) {
        printf("[sim] the session ends without a DISCONNECT: the broker publishes the last will, "
               "\"%s\" on %s, as when the board loses its power\n",
               MQTT_STATUS_OFFLINE, t->topics.status);
        adp_telemetry_mqtt_destroy(t->mqtt);
        t->mqtt = NULL;
    }
#else
    (void)t;
#endif
}
