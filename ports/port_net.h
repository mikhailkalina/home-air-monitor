// SPDX-License-Identifier: Apache-2.0
//
// The network link: on the board Wi-Fi to an access point, in the simulator a
// link a script cuts and restores (platform/host/adp_net_sim.h)
// (docs/architecture.md 5.6, docs/adr/0030-telemetry-ports-and-the-reporter.md).
//
// up() asks for the link and keeps asking: the adapter connects, and after a
// loss connects again on its own, until down(). Neither call waits -- an
// association and an address take seconds -- and state() says where it got
// to:
//
//   NET_DOWN        not asked for: never up(), or down() since
//   NET_CONNECTING  asked for, not there yet -- or lost, and being sought again
//   NET_UP          there: an address, traffic can flow
//   NET_FAILED      asked for, and the adapter has given up: something no
//                   retry fixes by itself (credentials refused, nothing
//                   configured). up() again tries again.
//
// On USB the link is kept: the composition calls up() once, at start. On a
// battery it is there for each report alone, and the reporter calls up() and
// down() around it (docs/adr/0052-the-battery-policy.md). What uses the link
// -- the MQTT client behind port_telemetry -- notices a loss on its own; this
// port is how the core knows why, the signal strength the state message
// carries, and the network's name and the device's address the diagnostics
// screen shows (docs/adr/0031-the-network-on-the-screen.md).
//
// The adapter wakes the event loop when the state changes, as port_input's
// does when a touch arrives: through a waker the composition gives it, which
// is the adapter's own business, not a call here. All calls are non-blocking
// and may be made from the event loop.

#ifndef HAC_PORTS_PORT_NET_H
#define HAC_PORTS_PORT_NET_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_DOWN = 0,
    NET_CONNECTING,
    NET_UP,
    NET_FAILED,
} net_state_t;

// What rssi_dbm() says while the link is not up.
#define PORT_NET_RSSI_NONE 0

// An SSID is up to 32 octets (IEEE 802.11), and need not be text.
#define PORT_NET_SSID_MAX 32u

// The octets of an IPv4 address.
#define PORT_NET_IPV4_LEN 4u

// What info() says about the link.
typedef struct {
    // The network the adapter is asked to join, as configured -- also while
    // the link is not up, so that a wrong name can be seen. Up to
    // PORT_NET_SSID_MAX octets of any value, terminated; empty when nothing
    // is configured. (An SSID with a NUL octet in it ends there.)
    char ssid[PORT_NET_SSID_MAX + 1u];
    // This device's IPv4 address on the link, most significant octet first,
    // while state() is NET_UP; 0.0.0.0 otherwise.
    uint8_t ipv4[PORT_NET_IPV4_LEN];
} net_info_t;

typedef struct port_net_s port_net_t;

struct port_net_s {
    // Asks for the link, and for it to be kept: never waits. HAL_OK when the
    // request is taken -- also while already up or connecting, which changes
    // nothing. HAL_ERR_NOT_READY when the adapter cannot even begin (its
    // radio did not start); then the state is NET_FAILED.
    hal_status_t (*up)(port_net_t *self);

    // Takes the link down and stops seeking it: never waits; state() is
    // NET_DOWN once it returns. HAL_OK also when already down.
    hal_status_t (*down)(port_net_t *self);

    net_state_t (*state)(const port_net_t *self);

    // The link's signal strength in dBm, -127..-1, while state() is NET_UP;
    // PORT_NET_RSSI_NONE otherwise.
    int8_t (*rssi_dbm)(const port_net_t *self);

    // The network's name and this device's address (net_info_t), into
    // `out`, every field written: never waits.
    void (*info)(const port_net_t *self, net_info_t *out);

    void *impl;
};

// Whether `ip` is an address rather than 0.0.0.0.
static inline bool port_net_ipv4_set(const uint8_t ip[PORT_NET_IPV4_LEN])
{
    return (ip[0] | ip[1] | ip[2] | ip[3]) != 0u;
}

// "down", "connecting", "up", "failed"; never NULL.
static inline const char *port_net_state_name(net_state_t state)
{
    switch (state) {
        case NET_DOWN:
            return "down";
        case NET_CONNECTING:
            return "connecting";
        case NET_UP:
            return "up";
        case NET_FAILED:
            return "failed";
    }
    return "?";
}

#ifdef __cplusplus
}
#endif

#endif  // HAC_PORTS_PORT_NET_H
