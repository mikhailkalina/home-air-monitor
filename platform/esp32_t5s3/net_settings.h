// SPDX-License-Identifier: Apache-2.0
//
// The Wi-Fi network and the MQTT broker that this board is to use, kept on it
// (docs/adr/0065-the-networks-settings-on-the-device.md): through port_storage, so in the
// flash's NVS partition, where they outlive a loss of power and an update of the firmware.
// No image holds either.
//
// Each is one value under a key of its own, written whole: a name never stands beside
// another network's password. What each may be is the adapter's rule that will take it
// (adp_net_credentials_fault(), adp_mqtt_access_fault()), and the room below.
//
// **The passwords are in the flash as they are typed**, for whoever has the board and a USB
// cable to read, as they were in the image before. Nothing here logs one.
//
// Read before a network is set up, and what is kept later is for the next start. Tested on
// the host: tests/unit/test_net_settings.c.

#ifndef HAC_PLATFORM_ESP32_T5S3_NET_SETTINGS_H
#define HAC_PLATFORM_ESP32_T5S3_NET_SETTINGS_H

#include "adp_mqtt_limits.h"
#include "adp_net_pure.h"
#include "hal_status.h"
#include "port_net.h"
#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NET_SETTINGS_URI_SCHEME "mqtt://"

// The scheme, the longest host there may be, and ":65535".
#define NET_SETTINGS_URI_MAX (sizeof(NET_SETTINGS_URI_SCHEME) - 1u + ADP_MQTT_HOST_MAX + 6u)

// CHOICE: the longest name and password at the broker, as long as a Wi-Fi password may be.
#define NET_SETTINGS_BROKER_USER_MAX 64u
#define NET_SETTINGS_BROKER_PASSWORD_MAX 64u

// Both are what is stored, byte for byte, and text alone. One of another size is another
// firmware's, and taken for none: a field added here loses what is kept.
typedef struct {
    char ssid[PORT_NET_SSID_MAX + 1u];         // "": no network
    char password[ADP_NET_PASSWORD_MAX + 1u];  // "": an open one
} net_settings_wifi_t;

typedef struct {
    char uri[NET_SETTINGS_URI_MAX + 1u];               // "mqtt://<host>[:<port>]"; "": no broker
    char username[NET_SETTINGS_BROKER_USER_MAX + 1u];  // "": none
    char password[NET_SETTINGS_BROKER_PASSWORD_MAX + 1u];  // "": none
} net_settings_mqtt_t;

// Fill `out` from what somebody has typed, or say why that cannot be used, in a sentence
// that names no password; `out` is then all "". NULL is "it is filled".
const char *net_settings_make_wifi(net_settings_wifi_t *out, const char *ssid,
                                   const char *password);
const char *net_settings_make_mqtt(net_settings_mqtt_t *out, const char *uri, const char *username,
                                   const char *password);

// A broker's address as people write it, "<host>[:<port>]", within `mqtt`; "" for none.
const char *net_settings_broker_address(const net_settings_mqtt_t *mqtt);

// What is kept. `out` is all "" unless HAL_OK:
//   HAL_ERR_NOT_FOUND    none, or no network was kept on purpose
//   HAL_ERR_INVALID_ARG  one that this firmware cannot use
//   HAL_ERR_IO           the storage cannot be read
hal_status_t net_settings_load_wifi(port_storage_t *storage, net_settings_wifi_t *out);
hal_status_t net_settings_load_mqtt(port_storage_t *storage, net_settings_mqtt_t *out);

// Keep what net_settings_make_*() has filled, or, all "", none: the storage's answer, what was
// kept before staying if it is not HAL_OK. On the task that draws the screen (port_storage.h).
hal_status_t net_settings_keep_wifi(port_storage_t *storage, const net_settings_wifi_t *wifi);
hal_status_t net_settings_keep_mqtt(port_storage_t *storage, const net_settings_mqtt_t *mqtt);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_NET_SETTINGS_H
