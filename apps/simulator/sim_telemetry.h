// SPDX-License-Identifier: Apache-2.0
//
// The simulated device's MQTT side: the network, a client of a broker, the
// topics and the reporter (docs/adr/0030-telemetry-ports-and-the-reporter.md) --
// the network simulated (platform/host/adp_net_sim.h, cut and restored by
// --net-script), and the broker a model in memory
// (platform/host/adp_telemetry_loopback.h) or, with --broker, a real one over
// libmosquitto (platform/host/adp_telemetry_mqtt.h).
//
// A real broker's session ends without a DISCONNECT, however the run ends, so
// the broker publishes the last will: Home Assistant shows the device
// unavailable, as when the board loses its power.

#ifndef HAC_APPS_SIMULATOR_SIM_TELEMETRY_H
#define HAC_APPS_SIMULATOR_SIM_TELEMETRY_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adp_net_sim.h"
#include "adp_telemetry_loopback.h"
#include "port_clock.h"
#include "port_log.h"
#include "port_net.h"
#include "port_sensor.h"
#include "port_telemetry.h"
#include "reporting/reporter.h"
#include "reporting/topics.h"
#include "sim_args.h"

#ifdef __cplusplus
extern "C" {
#endif

// The distinct topics the loopback's summary counts.
#define SIM_BROKER_TOPICS 24u

typedef struct {
    char topic[PORT_TELEMETRY_TOPIC_MAX];
    unsigned messages;
} sim_topic_count_t;

typedef struct {
    sim_telemetry_mode_t mode;
    const char *broker_host;  // of a real one
    sensor_caps_t caps;       // what the sources can measure
    bool has_power;           // --power: there is a supply to tell of
    const char *running;      // the version of the firmware
    loopback_broker_t broker;
    adp_telemetry_loopback_t client;
#ifdef HAC_SIM_MQTT
    adp_telemetry_mqtt_t *mqtt;  // SIM_TELEMETRY_BROKER's client
#endif
    adp_net_sim_t net;
    mqtt_topics_t topics;
    reporter_t reporter;
    net_state_t net_shown;  // the state last printed
    uint64_t net_at;        // when the network and the broker next do something
    uint64_t broker_at;     // by themselves, as sim_telemetry_next_ms() found
    // The client has news: the loop steps now. Atomic: libmosquitto's client
    // sets it on its network thread.
    atomic_bool woken;
    sim_topic_count_t counts[SIM_BROKER_TOPICS];
    size_t topics_counted;
    unsigned uncounted;  // messages on topics past SIM_BROKER_TOPICS
} sim_telemetry_t;

// Brings the network up and sets up the reporter, for sources that can measure
// `caps` and a firmware that calls itself `running`, which is borrowed; false, having said why,
// when it cannot.
bool sim_telemetry_start(sim_telemetry_t *t, const sim_args_t *args, sensor_caps_t caps,
                         const char *running, const port_clock_t *clock, const port_log_t *log);

// The chip goes off at `now_ms`: what the reporter had in its RAM is lost. The client
// keeps nothing between two sessions. And it has just booted: the reporter set up again,
// which the core then takes up from where it was, and nothing asked of the network.
void sim_telemetry_switch_off(sim_telemetry_t *t, uint64_t now_ms);
void sim_telemetry_reboot(sim_telemetry_t *t, const port_log_t *log);

// When the network's script or the broker model next does something by itself;
// UINT64_MAX for never. On the board their adapters wake the loop.
uint64_t sim_telemetry_next_ms(sim_telemetry_t *t);

// At `now_ms`: lets the network and the broker model do what fell due, and says whether
// the reporter should step now -- the network changed, or the client has news. A
// will falling due is the broker's business alone.
bool sim_telemetry_wakes(sim_telemetry_t *t, uint64_t now_ms);

// Before each step of the reporter: a [net] line if the network changed.
void sim_telemetry_before_step(sim_telemetry_t *t, uint64_t now_ms);

// What the broker is called: a real one's host, or that it is the model.
const char *sim_telemetry_broker(const sim_telemetry_t *t);

// `slept`: the reporter's counts are its last boot's, and are left out.
void sim_telemetry_summary(const sim_telemetry_t *t, bool slept);
void sim_telemetry_end(sim_telemetry_t *t);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_TELEMETRY_H
