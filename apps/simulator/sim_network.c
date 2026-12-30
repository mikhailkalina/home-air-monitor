// SPDX-License-Identifier: Apache-2.0

#include "sim_network.h"

#include <stddef.h>
#include <stdio.h>

#include "adp_net_sim.h"
#include "port_net.h"

// What the board has from its MAC and draws anew for each setup: here the same in every run.
#define SETUP_NAME "HomeAir-5CF8"
#define SETUP_PASSWORD "48271935"
#define SETUP_ADDRESS "192.168.4.1"
// ESTIMATE of the board's, from the tap on: its station stopped, its access point up.
#define OPENS_AFTER_MS 1000u

static void say(const char *what, uint64_t now_ms)
{
    printf("[setup] %s now_ms=%llu\n", what, (unsigned long long)now_ms);
}

void sim_network_set_up(sim_network_t *n, sim_telemetry_t *t, bool open, uint64_t now_ms)
{
    if (t != NULL) {
        adp_net_sim_set_own(&t->net, open);
    }
    n->setup = open ? NETWORK_SETUP_OPENING : NETWORK_SETUP_CLOSED;
    n->open_at_ms = now_ms + OPENS_AFTER_MS;
    say(open ? "opening" : "closed", now_ms);
}

void sim_network_at(sim_network_t *n, uint64_t now_ms)
{
    if (now_ms >= sim_network_next_ms(n)) {
        n->setup = NETWORK_SETUP_OPEN;
        say("open, name " SETUP_NAME, now_ms);
    }
}

uint64_t sim_network_next_ms(const sim_network_t *n)
{
    return (n->setup == NETWORK_SETUP_OPENING) ? n->open_at_ms : UINT64_MAX;
}

static network_wifi_t wifi_of(net_state_t state)
{
    switch (state) {
        case NET_UP:
            return NETWORK_WIFI_CONNECTED;
        case NET_CONNECTING:
            return NETWORK_WIFI_CONNECTING;
        case NET_FAILED:
            return NETWORK_WIFI_FAILED;
        case NET_DOWN:
        default:
            return NETWORK_WIFI_OFF;
    }
}

network_facts_t sim_network_facts(const sim_network_t *n, const sim_telemetry_t *t)
{
    network_facts_t f = {.setup = {.state = n->setup}};
    if (n->setup == NETWORK_SETUP_OPEN) {
        f.setup.name = SETUP_NAME;
        f.setup.password = SETUP_PASSWORD;
        f.setup.address = SETUP_ADDRESS;
    }
    if (t != NULL) {
        const port_net_t *net = &t->net.port;
        f.ssid = ADP_NET_SIM_DEFAULT_SSID;
        f.wifi = wifi_of(net->state(net));
        f.rssi_dbm = net->rssi_dbm(net);
        f.broker = sim_telemetry_broker(t);
    }
    return f;
}
