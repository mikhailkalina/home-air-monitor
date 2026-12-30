// SPDX-License-Identifier: Apache-2.0
//
// The network set up from a phone, from the first tap to the restart
// (docs/adr/0066-the-network-set-up-from-a-phone.md): the access point asked for under a name of
// the board's and a password drawn anew each time, how far it is for the screen, and, once what
// the phone gave is kept, the restart that puts it in force -- after some seconds, in which the
// phone gets its last page and the screen says what happens.
//
// The access point is adp_net's, the page setup_server.h's, what may be typed on it
// setup_request.h's. This is the order they come in, on the event loop's task, but for
// setup_session_kept(). Nothing here waits.
//
// Without ESP-IDF, tested on the host: tests/unit/test_setup_session.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_SETUP_SESSION_H
#define HAC_APPS_FIRMWARE_ESP32_SETUP_SESSION_H

#include <stdbool.h>
#include <stdint.h>

#include "adp_net_pure.h"
#include "domain/network.h"
#include "hal_status.h"
#include "port_log.h"
#include "port_net.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: from what the phone gave being kept to the restart. The phone's last page takes well
// under a second, the screen's redraw two at the most, and whoever stands there reads a line.
#define SETUP_SESSION_LAST_WORDS_MS 5000u

#define SETUP_SESSION_NO_DEADLINE UINT64_MAX

// "HomeAir-5CF8", by the end of the board's own address.
#define SETUP_SESSION_NAME_PREFIX "HomeAir"
#define SETUP_SESSION_NAME_DIGITS 4u
#define SETUP_SESSION_NAME_MAX (sizeof(SETUP_SESSION_NAME_PREFIX) + SETUP_SESSION_NAME_DIGITS)

// CHOICE: eight digits, the fewest that WPA2 takes, for whoever has to type them off the glass.
#define SETUP_SESSION_PASSWORD_DIGITS 8u

// "255.255.255.255"
#define SETUP_SESSION_ADDRESS_MAX 15u

typedef struct {
    const port_log_t *log;
    const char *device_id;  // "hac-<MAC>"; "" if it is not known
    void *ctx;              // of the calls below, but random()

    // adp_net_point_open() and _close().
    hal_status_t (*open_point)(void *ctx, const char *name, const char *password);
    void (*close_point)(void *ctx);
    // How far it is, and its address once it is up.
    adp_net_point_t (*point)(void *ctx, uint8_t address[PORT_NET_IPV4_LEN]);
    uint32_t (*random)(void);
    void (*restart)(void *ctx);
} setup_session_deps_t;

typedef struct {
    setup_session_deps_t deps;
    bool open;
    bool refused;  // the access point could not even be asked for
    char name[SETUP_SESSION_NAME_MAX + 1u];
    char password[SETUP_SESSION_PASSWORD_DIGITS + 1u];
    char address[SETUP_SESSION_ADDRESS_MAX + 1u];
    volatile bool kept;  // a word, written by the web server's task
    uint64_t restart_ms;
} setup_session_t;

// `deps` is copied, what it points to borrowed.
void setup_session_init(setup_session_t *s, const setup_session_deps_t *deps);

// The device is to be a network of its own, or no longer. Once something is kept, neither: the
// restart ends it.
void setup_session_ask(setup_session_t *s, bool open);

// From any task: what the phone gave is kept.
void setup_session_kept(setup_session_t *s);

// What is due; when to come again, or SETUP_SESSION_NO_DEADLINE.
uint64_t setup_session_step(setup_session_t *s, uint64_t now_ms);

// For the screen; borrowed until the next call of anything here.
network_setup_t setup_session_facts(setup_session_t *s);

// Whether the board has to stay awake for it.
bool setup_session_busy(const setup_session_t *s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SETUP_SESSION_H
