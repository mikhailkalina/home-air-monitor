// SPDX-License-Identifier: Apache-2.0
//
// What a phone sends back from the page that sets the network up (core/ui/setup_form.h,
// docs/adr/0066-the-network-set-up-from-a-phone.md), read, and made into the settings that are to
// be kept (net_settings.h). What cannot be used is told by its field, and the page then shows again
// what was typed, but for the passwords.
//
// **An empty password beside the same network, or the same user at the broker, is the one that is
// kept**: the page never shows it. Beside another it is none. No broker's address is no broker.
//
// A phone's keyboard likes to end a word with a space: at either end of a network's name, of an
// address and of a user's name they are left out. A network whose name does end with one is the
// console's to give, and stays as it was given if the page is sent back with it.
//
// Pure, and tested on the host: tests/unit/test_setup_request.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_SETUP_REQUEST_H
#define HAC_APPS_FIRMWARE_ESP32_SETUP_REQUEST_H

#include <stddef.h>

#include "net_settings.h"
#include "ui/setup_form.h"

#ifdef __cplusplus
extern "C" {
#endif

// The longest body that the page can send: five fields of SETUP_REQUEST_TEXT_MAX octets, three
// characters each at the worst, and their names.
#define SETUP_REQUEST_BODY_MAX (5u * 3u * SETUP_REQUEST_TEXT_MAX + 64u)

// The most of a field that is read, longer than any that can be used: 64 characters of four
// octets, or 259 of an address with a scheme before it.
#define SETUP_REQUEST_TEXT_MAX 268u

typedef struct {
    char ssid[SETUP_REQUEST_TEXT_MAX + 1u];
    char password[SETUP_REQUEST_TEXT_MAX + 1u];
    char broker[SETUP_REQUEST_TEXT_MAX + 1u];
    char user[SETUP_REQUEST_TEXT_MAX + 1u];
    char broker_password[SETUP_REQUEST_TEXT_MAX + 1u];
} setup_typed_t;

// All "" where there is none.
typedef struct {
    net_settings_wifi_t wifi;
    net_settings_mqtt_t mqtt;
} setup_settings_t;

// application/x-www-form-urlencoded, `len` octets of `body`, by the names of setup_form.h. A field
// that is not there is "", as is what no field of the page is called.
void setup_request_read(setup_typed_t *typed, const char *body, size_t len);

// What the page shows before anything is typed: `kept`, without the passwords.
void setup_request_show(setup_typed_t *typed, const setup_settings_t *kept);

// The settings to keep, from `typed` over what is `kept`; or what is wrong with it, and `out` is
// then not to be used.
setup_fault_t setup_request_settle(setup_settings_t *out, const setup_typed_t *typed,
                                   const setup_settings_t *kept);

// The page for them. It borrows `device` and `typed`.
setup_form_t setup_request_form(const char *device, const setup_typed_t *typed,
                                const setup_settings_t *kept, setup_fault_t fault);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SETUP_REQUEST_H
