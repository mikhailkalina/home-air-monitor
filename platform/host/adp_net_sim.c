// SPDX-License-Identifier: Apache-2.0

#include "adp_net_sim.h"

#include <stdio.h>
#include <string.h>

// What a script may say of the access point.
enum { SCRIPT_DOWN = 0, SCRIPT_UP };
static const char *const k_words[] = {[SCRIPT_DOWN] = "down", [SCRIPT_UP] = "up"};

static void start_association(adp_net_sim_t *n, uint64_t at_ms)
{
    n->associating = true;
    n->associated_at_ms = at_ms + n->connect_ms;
}

// The access point or the radio has changed.
static void apply_link(adp_net_sim_t *n, uint64_t at_ms)
{
    const bool present = n->there && !n->own;
    if (present == n->link) {
        return;
    }
    n->link = present;
    if (!present) {
        n->links_lost++;
        n->associating = false;
    } else if (n->wanted) {
        start_association(n, at_ms);  // the manager finds it again by itself
    }
    if (n->listener != NULL) {
        n->listener(n->listener_ctx, present, at_ms);
    }
}

// Everything the script says has happened by `now`, in order, each at its own
// time; then an association that has had its time is done.
static void catch_up(adp_net_sim_t *n)
{
    const uint64_t now = n->clock->now_ms(n->clock);
    while (n->next < n->count && n->events[n->next].at_ms <= now) {
        const host_script_event_t *ev = &n->events[n->next++];
        n->there = ev->word == SCRIPT_UP;
        apply_link(n, ev->at_ms);
    }
    if (n->associating && now >= n->associated_at_ms) {
        n->associating = false;
    }
}

static net_state_t sim_state(const port_net_t *port)
{
    adp_net_sim_t *n = (adp_net_sim_t *)port->impl;
    catch_up(n);
    if (!n->wanted) {
        return NET_DOWN;
    }
    if (!n->link || n->associating) {
        return NET_CONNECTING;
    }
    return NET_UP;
}

static int8_t sim_rssi(const port_net_t *port)
{
    const adp_net_sim_t *n = (const adp_net_sim_t *)port->impl;
    return (sim_state(port) == NET_UP) ? n->rssi_dbm : (int8_t)PORT_NET_RSSI_NONE;
}

static void sim_info(const port_net_t *port, net_info_t *out)
{
    memset(out, 0, sizeof(*out));
    (void)snprintf(out->ssid, sizeof(out->ssid), "%s", ADP_NET_SIM_DEFAULT_SSID);
    if (sim_state(port) == NET_UP) {
        out->ipv4[0] = (uint8_t)ADP_NET_SIM_ADDRESS_0;
        out->ipv4[1] = (uint8_t)ADP_NET_SIM_ADDRESS_1;
        out->ipv4[2] = (uint8_t)ADP_NET_SIM_ADDRESS_2;
        out->ipv4[3] = (uint8_t)ADP_NET_SIM_ADDRESS_3;
    }
}

static hal_status_t sim_up(port_net_t *port)
{
    adp_net_sim_t *n = (adp_net_sim_t *)port->impl;
    catch_up(n);
    if (n->wanted) {
        return HAL_OK;
    }
    n->wanted = true;
    n->ups++;
    if (n->link) {
        start_association(n, n->clock->now_ms(n->clock));
    }
    return HAL_OK;
}

static hal_status_t sim_down(port_net_t *port)
{
    adp_net_sim_t *n = (adp_net_sim_t *)port->impl;
    catch_up(n);
    if (n->wanted) {
        n->downs++;
    }
    n->wanted = false;
    n->associating = false;
    return HAL_OK;
}

void adp_net_sim_init(adp_net_sim_t *n, const port_clock_t *clock)
{
    memset(n, 0, sizeof(*n));
    n->clock = clock;
    n->rssi_dbm = (int8_t)ADP_NET_SIM_DEFAULT_RSSI_DBM;
    n->connect_ms = ADP_NET_SIM_CONNECT_MS;
    n->there = true;
    n->link = true;
    n->port.up = sim_up;
    n->port.down = sim_down;
    n->port.state = sim_state;
    n->port.rssi_dbm = sim_rssi;
    n->port.info = sim_info;
    n->port.impl = n;
}

port_net_t *adp_net_sim_port(adp_net_sim_t *n)
{
    return &n->port;
}

void adp_net_sim_set_listener(adp_net_sim_t *n, adp_net_sim_listener_fn fn, void *ctx)
{
    n->listener = fn;
    n->listener_ctx = ctx;
}

void adp_net_sim_set_link(adp_net_sim_t *n, bool present)
{
    catch_up(n);
    n->there = present;
    apply_link(n, n->clock->now_ms(n->clock));
}

void adp_net_sim_set_own(adp_net_sim_t *n, bool own)
{
    catch_up(n);
    n->own = own;
    apply_link(n, n->clock->now_ms(n->clock));
}

uint64_t adp_net_sim_next_ms(const adp_net_sim_t *n)
{
    uint64_t next = (n->next < n->count) ? n->events[n->next].at_ms : ADP_NET_SIM_NO_EVENT;
    if (n->associating && n->associated_at_ms < next) {
        next = n->associated_at_ms;
    }
    return next;
}

hal_status_t adp_net_sim_add_script(adp_net_sim_t *n, const char *text, char *err, size_t err_cap)
{
    const host_script_words_t words = {k_words, sizeof(k_words) / sizeof(k_words[0])};
    return host_script_parse(text, &words, n->events, ADP_NET_SIM_MAX_EVENTS, &n->count, err,
                             err_cap);
}
