// SPDX-License-Identifier: Apache-2.0

#include "net_settings.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "adp_mqtt_pure.h"

#define WIFI_KEY "net_wifi"
#define MQTT_KEY "net_mqtt"

_Static_assert(sizeof(net_settings_wifi_t) == 98u, "what boards in use have kept is this long");
_Static_assert(sizeof(net_settings_mqtt_t) == 208u, "what boards in use have kept is this long");

// False, and `dst` untouched, for more text than it has room for.
static bool copy_text(char *dst, size_t cap, const char *src)
{
    const size_t len = (src != NULL) ? strlen(src) : 0u;
    if (len >= cap) {
        return false;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    return true;
}

static bool ends(const char *text, size_t cap)
{
    return memchr(text, '\0', cap) != NULL;
}

const char *net_settings_make_wifi(net_settings_wifi_t *out, const char *ssid, const char *password)
{
    memset(out, 0, sizeof(*out));
    const char *why = adp_net_credentials_fault(ssid, password);
    if (why == NULL) {
        // Both fit: the rule's lengths are the fields'.
        (void)copy_text(out->ssid, sizeof(out->ssid), ssid);
        (void)copy_text(out->password, sizeof(out->password), password);
    }
    return why;
}

const char *net_settings_make_mqtt(net_settings_mqtt_t *out, const char *uri, const char *username,
                                   const char *password)
{
    memset(out, 0, sizeof(*out));
    adp_mqtt_broker_t broker;
    const char *why = adp_mqtt_access_fault(uri, username, password, &broker);
    if (why != NULL) {
        return why;
    }
    if (!copy_text(out->username, sizeof(out->username), username)) {
        why = "the user's name is longer than 64 characters";
    } else if (!copy_text(out->password, sizeof(out->password), password)) {
        why = "the password is longer than 64 characters";
    } else {
        // It fits: one that was understood has a host and a port of bounded lengths.
        (void)copy_text(out->uri, sizeof(out->uri), uri);
    }
    if (why != NULL) {
        memset(out, 0, sizeof(*out));
    }
    return why;
}

const char *net_settings_broker_address(const net_settings_mqtt_t *mqtt)
{
    // One that net_settings_make_mqtt() has filled begins with it.
    return (mqtt->uri[0] == '\0') ? "" : mqtt->uri + sizeof(NET_SETTINGS_URI_SCHEME) - 1u;
}

hal_status_t net_settings_load_wifi(port_storage_t *storage, net_settings_wifi_t *out)
{
    net_settings_wifi_t kept;
    memset(out, 0, sizeof(*out));
    const hal_status_t status = storage->kv_get(storage, WIFI_KEY, &kept, sizeof(kept));
    if (status != HAL_OK) {
        return status;
    }
    if (!ends(kept.ssid, sizeof(kept.ssid)) || !ends(kept.password, sizeof(kept.password))) {
        return HAL_ERR_INVALID_ARG;
    }
    if (kept.ssid[0] == '\0') {
        return HAL_ERR_NOT_FOUND;
    }
    return (net_settings_make_wifi(out, kept.ssid, kept.password) == NULL) ? HAL_OK
                                                                           : HAL_ERR_INVALID_ARG;
}

hal_status_t net_settings_load_mqtt(port_storage_t *storage, net_settings_mqtt_t *out)
{
    net_settings_mqtt_t kept;
    memset(out, 0, sizeof(*out));
    const hal_status_t status = storage->kv_get(storage, MQTT_KEY, &kept, sizeof(kept));
    if (status != HAL_OK) {
        return status;
    }
    if (!ends(kept.uri, sizeof(kept.uri)) || !ends(kept.username, sizeof(kept.username)) ||
        !ends(kept.password, sizeof(kept.password))) {
        return HAL_ERR_INVALID_ARG;
    }
    if (kept.uri[0] == '\0') {
        return HAL_ERR_NOT_FOUND;
    }
    return (net_settings_make_mqtt(out, kept.uri, kept.username, kept.password) == NULL)
               ? HAL_OK
               : HAL_ERR_INVALID_ARG;
}

hal_status_t net_settings_keep_wifi(port_storage_t *storage, const net_settings_wifi_t *wifi)
{
    return storage->kv_set(storage, WIFI_KEY, wifi, sizeof(*wifi));
}

hal_status_t net_settings_keep_mqtt(port_storage_t *storage, const net_settings_mqtt_t *mqtt)
{
    return storage->kv_set(storage, MQTT_KEY, mqtt, sizeof(*mqtt));
}
