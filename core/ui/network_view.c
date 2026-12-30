// SPDX-License-Identifier: Apache-2.0

#include "ui/network_view.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "text/text_append.h"

#define SEPARATOR " · "
#define SIGNAL_UNIT " dBm"

static word_t wifi_word(network_wifi_t wifi)
{
    switch (wifi) {
        case NETWORK_WIFI_OFF:
            return WORD_FOR_EACH_REPORT;
        case NETWORK_WIFI_CONNECTING:
            return WORD_CONNECTING;
        case NETWORK_WIFI_NOT_FOUND:
            return WORD_NETWORK_NOT_FOUND;
        case NETWORK_WIFI_REFUSED:
            return WORD_PASSWORD_REFUSED;
        case NETWORK_WIFI_CONNECTED:
            return WORD_CONNECTED;
        case NETWORK_WIFI_NOT_SET_UP:
            return WORD_NOT_SET_UP;
        case NETWORK_WIFI_FAILED:
        default:
            return WORD_NO_CONNECTION;
    }
}

// Between a battery's reports the link is how the last of them ended, and not how it is now.
static word_t broker_word(link_status_t link, bool between_reports)
{
    switch (link) {
        case LINK_ONLINE:
            return WORD_CONNECTED;
        case LINK_SENT:
            return WORD_REPORT_DELIVERED;
        case LINK_FAILED:
            return WORD_REPORT_NOT_DELIVERED;
        case LINK_NO_BROKER:
            return between_reports ? WORD_REPORT_NOT_DELIVERED : WORD_NO_CONNECTION;
        case LINK_NO_WIFI:
            return between_reports ? WORD_REPORT_NOT_DELIVERED : WORD_WAITING_FOR_WIFI;
        case LINK_UNKNOWN:
            return WORD_WAITING_FOR_WIFI;
        case LINK_OFF:
        default:
            return WORD_NO_CONNECTION;
    }
}

// False for one without a name, which is not set up.
static bool build_part(network_view_part_t *part, const char *name, word_t state,
                       const language_t *language)
{
    if (name == NULL || name[0] == '\0') {
        (void)text_append_str(part->name, sizeof(part->name), 0u, language->words[WORD_NOT_SET_UP]);
        return false;
    }
    (void)text_append_printable(part->name, sizeof(part->name), 0u, name);
    (void)text_append_str(part->state, sizeof(part->state), 0u, language->words[state]);
    return true;
}

void network_view_build(network_view_t *v, const network_facts_t *facts, link_status_t link,
                        const language_t *language)
{
    memset(v, 0, sizeof(*v));
    const word_t wifi = wifi_word(facts->wifi);
    const bool given = build_part(&v->wifi, facts->ssid, wifi, language);
    (void)build_part(&v->broker, facts->broker, broker_word(link, facts->wifi == NETWORK_WIFI_OFF),
                     language);

    size_t len = text_append_str(v->summary, sizeof(v->summary), 0u, v->wifi.name);
    if (given) {
        len = text_append_str(v->summary, sizeof(v->summary), len, SEPARATOR);
        (void)text_append_str(v->summary, sizeof(v->summary), len, language->words[wifi]);
    }
    if (given && facts->wifi == NETWORK_WIFI_CONNECTED && facts->rssi_dbm < 0) {
        char *state = v->wifi.state;
        len = text_append_str(state, sizeof(v->wifi.state), strlen(state), SEPARATOR);
        len = text_append_i64(state, sizeof(v->wifi.state), len, facts->rssi_dbm);
        (void)text_append_str(state, sizeof(v->wifi.state), len, SIGNAL_UNIT);
    }
}

void network_view_join_text(char *dst, size_t cap, const network_setup_t *setup)
{
    const char *const parts[] = {"WIFI:T:WPA;S:", setup->name, ";P:", setup->password, ";;"};
    size_t len = 0u;
    for (size_t i = 0u; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        len = text_append_str(dst, cap, len, parts[i]);
    }
}
