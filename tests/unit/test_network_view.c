// SPDX-License-Identifier: Apache-2.0
//
// What the network's page and its line in the menu say (core/ui/network_view.h): for each state
// of the network and of the broker, on USB and between a battery's reports, for names of any
// octets and any length; and the text of the code that a phone joins the device by.

#include "ui/network_view.h"

#include <stddef.h>
#include <string.h>

#include "hac_test.h"
#include "ui/language.h"
#include "ui/qr_code.h"

static const language_t *english(void)
{
    const look_t look = look_default();
    return language_of(&look);
}

static network_facts_t joined(void)
{
    return (network_facts_t){
        .ssid = "Home", .wifi = NETWORK_WIFI_CONNECTED, .rssi_dbm = -70, .broker = "192.168.1.10"};
}

static network_view_t view(const network_facts_t *facts, link_status_t link)
{
    network_view_t v;
    network_view_build(&v, facts, link, english());
    return v;
}

static void check_text(const char *is, const char *should_be)
{
    hac_test_check(strcmp(is, should_be) == 0, should_be, is, __LINE__);
}

static void what_is_joined_says_so_with_its_signal(void)
{
    const network_facts_t f = joined();
    const network_view_t v = view(&f, LINK_ONLINE);
    check_text(v.wifi.name, "Home");
    check_text(v.wifi.state, "Connected \u00b7 -70 dBm");
    check_text(v.broker.name, "192.168.1.10");
    check_text(v.broker.state, "Connected");
    check_text(v.in_short, "Home");
}

// The station has not measured it yet.
static void a_signal_that_is_not_known_is_not_said(void)
{
    network_facts_t f = joined();
    f.rssi_dbm = 0;
    check_text(view(&f, LINK_ONLINE).wifi.state, "Connected");
}

static void what_is_not_set_up_says_only_that(void)
{
    const network_facts_t none = {.wifi = NETWORK_WIFI_NOT_SET_UP};
    network_view_t v = view(&none, LINK_OFF);
    check_text(v.wifi.name, "Not set up");
    check_text(v.wifi.state, "");
    check_text(v.broker.name, "Not set up");
    check_text(v.broker.state, "");
    check_text(v.in_short, "Not set up");

    network_facts_t f = joined();
    f.broker = "";
    v = view(&f, LINK_OFF);
    check_text(v.wifi.state, "Connected \u00b7 -70 dBm");
    check_text(v.broker.name, "Not set up");
    check_text(v.broker.state, "");
}

static void a_network_that_is_not_joined_says_why(void)
{
    static const struct {
        network_wifi_t wifi;
        word_t word;
    } k_states[] = {
        {NETWORK_WIFI_OFF, WORD_FOR_EACH_REPORT},
        {NETWORK_WIFI_CONNECTING, WORD_CONNECTING},
        {NETWORK_WIFI_NOT_FOUND, WORD_NETWORK_NOT_FOUND},
        {NETWORK_WIFI_REFUSED, WORD_PASSWORD_REFUSED},
        {NETWORK_WIFI_FAILED, WORD_NO_CONNECTION},
    };
    for (size_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        network_facts_t f = joined();
        f.wifi = k_states[i].wifi;  // and the signal of when it was up the last time
        const network_view_t v = view(&f, LINK_NO_WIFI);
        const char *word = english()->words[k_states[i].word];
        check_text(v.wifi.name, "Home");
        check_text(v.wifi.state, word);
        // The menu's: what is wrong, and the name where nothing is.
        check_text(v.in_short, (k_states[i].wifi == NETWORK_WIFI_OFF) ? "Home" : word);
    }
}

// Between a battery's reports the link is how the last one ended: "waiting for Wi-Fi" would be
// said of a radio that is off on purpose.
static void a_broker_says_how_it_is_or_how_the_last_report_went(void)
{
    static const struct {
        link_status_t link;
        word_t on_usb;
        word_t between_reports;
    } k_links[] = {
        {LINK_ONLINE, WORD_CONNECTED, WORD_CONNECTED},
        {LINK_NO_BROKER, WORD_NO_CONNECTION, WORD_REPORT_NOT_DELIVERED},
        {LINK_NO_WIFI, WORD_WAITING_FOR_WIFI, WORD_REPORT_NOT_DELIVERED},
        {LINK_SENT, WORD_REPORT_DELIVERED, WORD_REPORT_DELIVERED},
        {LINK_FAILED, WORD_REPORT_NOT_DELIVERED, WORD_REPORT_NOT_DELIVERED},
        {LINK_UNKNOWN, WORD_WAITING_FOR_WIFI, WORD_WAITING_FOR_WIFI},
        {LINK_OFF, WORD_NO_CONNECTION, WORD_NO_CONNECTION},
    };
    for (size_t i = 0u; i < sizeof(k_links) / sizeof(k_links[0]); ++i) {
        network_facts_t f = joined();
        check_text(view(&f, k_links[i].link).broker.state, english()->words[k_links[i].on_usb]);
        f.wifi = NETWORK_WIFI_OFF;
        check_text(view(&f, k_links[i].link).broker.state,
                   english()->words[k_links[i].between_reports]);
    }
}

// Somebody else's names: any octets, and a host's as long as DNS lets one be.
static void a_name_may_be_anything(void)
{
    char host[260];
    memset(host, 'h', sizeof(host));
    host[sizeof(host) - 1u] = '\0';
    const network_facts_t f = {
        .ssid = "Caf\u00e9\n", .wifi = NETWORK_WIFI_CONNECTED, .rssi_dbm = -128, .broker = host};
    const network_view_t v = view(&f, LINK_ONLINE);
    check_text(v.wifi.name, "Caf???");
    HAC_CHECK_EQ_U64(strlen(v.broker.name), sizeof(v.broker.name) - 1u);
    HAC_CHECK(strncmp(v.broker.name, host, sizeof(v.broker.name) - 1u) == 0);
}

static void the_code_joins_the_devices_own_network(void)
{
    const network_setup_t setup = {
        .state = NETWORK_SETUP_OPEN, .name = "HomeAir-5CF8", .password = "48271935"};
    char text[QR_CODE_TEXT_MAX + 1u];
    network_view_join_text(text, sizeof(text), &setup);
    check_text(text, "WIFI:T:WPA;S:HomeAir-5CF8;P:48271935;;");
}

int main(void)
{
    HAC_RUN(what_is_joined_says_so_with_its_signal);
    HAC_RUN(a_signal_that_is_not_known_is_not_said);
    HAC_RUN(what_is_not_set_up_says_only_that);
    HAC_RUN(a_network_that_is_not_joined_says_why);
    HAC_RUN(a_broker_says_how_it_is_or_how_the_last_report_went);
    HAC_RUN(a_name_may_be_anything);
    HAC_RUN(the_code_joins_the_devices_own_network);
    return hac_test_summary();
}
