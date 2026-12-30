// SPDX-License-Identifier: Apache-2.0
//
// The network that the device is to join and the broker that it reports to, as whoever set them up
// knows them: what the screens say of them is decided from this (core/ui/network_view.h). And how
// far the device is with being set up from a phone, for which it is a network of its own
// (docs/adr/0066-the-network-set-up-from-a-phone.md).

#ifndef HAC_CORE_DOMAIN_NETWORK_H
#define HAC_CORE_DOMAIN_NETWORK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NETWORK_WIFI_NOT_SET_UP = 0,  // no network is kept
    NETWORK_WIFI_OFF,             // not sought now: between a battery's reports
    NETWORK_WIFI_CONNECTING,
    NETWORK_WIFI_NOT_FOUND,  // looked for and not there; it goes on being looked for
    NETWORK_WIFI_REFUSED,    // there, and it does not take the password; tried on all the same
    NETWORK_WIFI_CONNECTED,
    NETWORK_WIFI_FAILED,  // the device's own radio did not start
} network_wifi_t;

typedef enum {
    NETWORK_SETUP_CLOSED = 0,
    NETWORK_SETUP_OPENING,
    NETWORK_SETUP_OPEN,    // a phone can join the device
    NETWORK_SETUP_KEPT,    // what a phone gave is kept, and the device is about to restart
    NETWORK_SETUP_FAILED,  // its network did not come up
} network_setup_state_t;

// The device's own network; text alone, and NULL unless it is open.
typedef struct {
    network_setup_state_t state;
    const char *name;
    const char *password;
    const char *address;  // where its page is, for whoever types it
} network_setup_t;

typedef struct {
    const char *ssid;  // as it was given: any octets; NULL for none
    network_wifi_t wifi;
    int8_t rssi_dbm;     // while connected
    const char *broker;  // "192.168.1.10", or with ":<port>"; NULL for none
    network_setup_t setup;
} network_facts_t;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_DOMAIN_NETWORK_H
