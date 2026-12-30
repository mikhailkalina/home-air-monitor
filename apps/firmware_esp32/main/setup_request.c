// SPDX-License-Identifier: Apache-2.0

#include "setup_request.h"

#include <stdbool.h>
#include <string.h>

#include "text/text_append.h"

#define HEX_LETTERS_FROM 10

typedef struct {
    const char *name;
    size_t at;  // in setup_typed_t
} field_t;

static const field_t FIELDS[] = {
    {SETUP_FORM_SSID, offsetof(setup_typed_t, ssid)},
    {SETUP_FORM_PASSWORD, offsetof(setup_typed_t, password)},
    {SETUP_FORM_BROKER, offsetof(setup_typed_t, broker)},
    {SETUP_FORM_USER, offsetof(setup_typed_t, user)},
    {SETUP_FORM_BROKER_PASSWORD, offsetof(setup_typed_t, broker_password)},
};

// -1 for no hexadecimal digit.
static int hex(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    const char lower = (char)(c | 0x20);
    return (lower >= 'a' && lower <= 'f') ? lower - 'a' + HEX_LETTERS_FROM : -1;
}

// `len` octets of `src` as they were typed, cut at SETUP_REQUEST_TEXT_MAX. A '%' without its two
// digits stands for itself.
static void decode(char *dst, const char *src, size_t len)
{
    size_t n = 0u;
    for (size_t i = 0u; i < len && n < SETUP_REQUEST_TEXT_MAX; ++i) {
        char c = src[i];
        if (c == '+') {
            c = ' ';
        } else if (c == '%' && len - i > 2u && hex(src[i + 1u]) >= 0 && hex(src[i + 2u]) >= 0) {
            c = (char)(hex(src[i + 1u]) * 16 + hex(src[i + 2u]));
            i += 2u;
        }
        dst[n++] = c;
    }
    dst[n] = '\0';
}

// Where `c` is within `text`, or `len`.
static size_t find(const char *text, size_t len, char c)
{
    const char *at = memchr(text, c, len);
    return (at != NULL) ? (size_t)(at - text) : len;
}

static void read_pair(setup_typed_t *typed, const char *pair, size_t len)
{
    const size_t name_len = find(pair, len, '=');
    if (name_len == len) {
        return;
    }
    for (size_t i = 0u; i < sizeof(FIELDS) / sizeof(FIELDS[0]); ++i) {
        const char *name = FIELDS[i].name;
        if (strlen(name) == name_len && memcmp(name, pair, name_len) == 0) {
            decode((char *)typed + FIELDS[i].at, pair + name_len + 1u, len - name_len - 1u);
        }
    }
}

void setup_request_read(setup_typed_t *typed, const char *body, size_t len)
{
    memset(typed, 0, sizeof(*typed));
    while (len > 0u) {
        const size_t pair_len = find(body, len, '&');
        read_pair(typed, body, pair_len);
        const size_t step = (pair_len < len) ? pair_len + 1u : len;
        body += step;
        len -= step;
    }
}

void setup_request_show(setup_typed_t *typed, const setup_settings_t *kept)
{
    memset(typed, 0, sizeof(*typed));
    strcpy(typed->ssid, kept->wifi.ssid);
    strcpy(typed->broker, net_settings_broker_address(&kept->mqtt));
    strcpy(typed->user, kept->mqtt.username);
}

// `text` without the spaces at its ends; `dst` has room for a setup_typed_t's field.
static void trimmed(char *dst, const char *text)
{
    while (*text == ' ') {
        ++text;
    }
    size_t len = strlen(text);
    while (len > 0u && text[len - 1u] == ' ') {
        --len;
    }
    memcpy(dst, text, len);
    dst[len] = '\0';
}

// The password for `name`, where `kept_password` is `kept_name`'s.
static const char *password_for(const char *name, const char *typed, const char *kept_name,
                                const char *kept_password)
{
    const bool as_it_was = typed[0] == '\0' && strcmp(name, kept_name) == 0;
    return as_it_was ? kept_password : typed;
}

static setup_fault_t settle_wifi(net_settings_wifi_t *out, const setup_typed_t *typed,
                                 const net_settings_wifi_t *kept)
{
    char ssid[SETUP_REQUEST_TEXT_MAX + 1u];
    if (strcmp(typed->ssid, kept->ssid) == 0) {
        strcpy(ssid, typed->ssid);
    } else {
        trimmed(ssid, typed->ssid);
    }
    if (net_settings_make_wifi(out, ssid, "") != NULL) {
        return SETUP_FAULT_NETWORK;
    }
    const char *password = password_for(ssid, typed->password, kept->ssid, kept->password);
    return (net_settings_make_wifi(out, ssid, password) == NULL) ? SETUP_FAULT_NONE
                                                                 : SETUP_FAULT_PASSWORD;
}

static setup_fault_t settle_mqtt(net_settings_mqtt_t *out, const setup_typed_t *typed,
                                 const net_settings_mqtt_t *kept)
{
    static const char scheme[] = NET_SETTINGS_URI_SCHEME;
    char broker[SETUP_REQUEST_TEXT_MAX + 1u];
    char user[SETUP_REQUEST_TEXT_MAX + 1u];
    char uri[sizeof(scheme) + SETUP_REQUEST_TEXT_MAX];
    trimmed(broker, typed->broker);
    trimmed(user, typed->user);
    memset(out, 0, sizeof(*out));
    if (broker[0] == '\0') {
        return SETUP_FAULT_NONE;  // none, whatever user there is
    }
    const bool whole = strncmp(broker, scheme, sizeof(scheme) - 1u) == 0;
    size_t len = text_append_str(uri, sizeof(uri), 0u, whole ? "" : scheme);
    len = text_append_str(uri, sizeof(uri), len, broker);
    if (text_overflowed(len, sizeof(uri)) || net_settings_make_mqtt(out, uri, "", "") != NULL) {
        return SETUP_FAULT_BROKER;
    }
    const char *password =
        password_for(user, typed->broker_password, kept->username, kept->password);
    return (net_settings_make_mqtt(out, uri, user, password) == NULL) ? SETUP_FAULT_NONE
                                                                      : SETUP_FAULT_USER;
}

setup_fault_t setup_request_settle(setup_settings_t *out, const setup_typed_t *typed,
                                   const setup_settings_t *kept)
{
    const setup_fault_t fault = settle_wifi(&out->wifi, typed, &kept->wifi);
    return (fault != SETUP_FAULT_NONE) ? fault : settle_mqtt(&out->mqtt, typed, &kept->mqtt);
}

setup_form_t setup_request_form(const char *device, const setup_typed_t *typed,
                                const setup_settings_t *kept, setup_fault_t fault)
{
    return (setup_form_t){
        .device = device,
        .ssid = typed->ssid,
        .broker = typed->broker,
        .user = typed->user,
        .password_kept = kept->wifi.password[0] != '\0',
        .broker_password_kept = kept->mqtt.password[0] != '\0',
        .fault = fault,
    };
}
