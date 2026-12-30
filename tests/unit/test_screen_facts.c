// SPDX-License-Identifier: Apache-2.0
//
// The board's own devices in the core's words (apps/firmware_esp32/main/
// screen_facts.c, compiled from where the firmware compiles it), for its
// screens.

#include "screen_facts.h"

#include <stddef.h>
#include <string.h>

#include "hac_test.h"
#include "hal_status.h"

static void each_clock_source_has_its_word(void)
{
    HAC_CHECK(screen_facts_clock_word(WALL_CLOCK_SOURCE_NONE) == NULL);
    HAC_CHECK(strcmp(screen_facts_clock_word(WALL_CLOCK_SOURCE_RTC), "rtc") == 0);
    HAC_CHECK(strcmp(screen_facts_clock_word(WALL_CLOCK_SOURCE_CONSOLE), "console") == 0);
    HAC_CHECK(strcmp(screen_facts_clock_word(WALL_CLOCK_SOURCE_KEPT), "kept") == 0);
    HAC_CHECK(strcmp(screen_facts_clock_word(WALL_CLOCK_SOURCE_SNTP), "sntp") == 0);
}

static void check_touch(adp_input_health_t h, diag_device_state_t state, unsigned address)
{
    const diag_touch_t t = screen_facts_touch(&h);
    HAC_CHECK_EQ_INT(t.state, state);
    HAC_CHECK_EQ_INT(t.address, address);
    HAC_CHECK_EQ_INT(t.failures, h.read_errors);
}

static void the_touch_controller(void)
{
    adp_input_health_t h = {.address = 0x5Du, .read_errors = 3u};
    check_touch(h, DIAG_DEVICE_STARTING, 0u);
    h.init_done = true;
    check_touch(h, DIAG_DEVICE_MISSING, 0u);  // lost: no longer where it was
    h.ready = true;
    check_touch(h, DIAG_DEVICE_RUNNING, 0x5Du);
    h.asleep = true;
    check_touch(h, DIAG_DEVICE_ASLEEP, 0u);
}

static void check_rtc(const wall_clock_rtc_health_t *h, diag_device_state_t state,
                      unsigned failures)
{
    const diag_rtc_t r = screen_facts_rtc(h, NULL);
    HAC_CHECK_EQ_INT(r.state, state);
    HAC_CHECK_EQ_INT(r.failures, failures);
    HAC_CHECK(!r.drift_known);
}

static void the_rtc(void)
{
    wall_clock_rtc_health_t h = {0};
    check_rtc(&h, DIAG_DEVICE_STARTING, 0u);
    wall_clock_health_written(&h, HAL_ERR_NOT_FOUND);
    check_rtc(&h, DIAG_DEVICE_MISSING, 1u);
    wall_clock_health_written(&h, HAL_OK);
    check_rtc(&h, DIAG_DEVICE_RUNNING, 1u);
    wall_clock_health_stopped(&h, HAL_OK);
    check_rtc(&h, DIAG_DEVICE_NO_TIME, 1u);
}

static void its_drift_is_the_networks_to_know(void)
{
    const wall_clock_rtc_health_t h = {.condition = WALL_CLOCK_RTC_HOLDS_TIME};
    net_time_status_t net = {.started = true};
    HAC_CHECK(!screen_facts_rtc(&h, &net).drift_known);
    net.drift_known = true;
    net.drift_ppm = -20.8f;
    const diag_rtc_t r = screen_facts_rtc(&h, &net);
    HAC_CHECK(r.drift_known);
    HAC_CHECK_EQ_F32(r.drift_ppm, -20.8f, 0.001f);
}

static void check_wifi(net_state_t state, uint32_t failures, uint32_t refusals, uint16_t reason,
                       network_wifi_t expected)
{
    const adp_net_status_t net = {
        .init_status = HAL_OK,
        .state = state,
        .ssid = "Home",
        .stats = {.failures_in_a_row = failures,
                  .refusals_in_a_row = refusals,
                  .last_reason = reason},
    };
    HAC_CHECK_EQ_INT(screen_facts_wifi(&net), expected);
}

static void the_network(void)
{
    const adp_net_status_t none = {.init_status = HAL_OK, .state = NET_DOWN};
    HAC_CHECK_EQ_INT(screen_facts_wifi(&none), NETWORK_WIFI_NOT_SET_UP);
    const adp_net_status_t broken = {.init_status = HAL_ERR_NO_MEM, .ssid = "Home"};
    HAC_CHECK_EQ_INT(screen_facts_wifi(&broken), NETWORK_WIFI_FAILED);
    check_wifi(NET_FAILED, 0u, 0u, ADP_NET_REASON_NONE, NETWORK_WIFI_FAILED);
    check_wifi(NET_DOWN, 0u, 0u, ADP_NET_REASON_NONE, NETWORK_WIFI_OFF);
    check_wifi(NET_UP, 0u, 0u, ADP_NET_REASON_NONE, NETWORK_WIFI_CONNECTED);
    check_wifi(NET_CONNECTING, 0u, 0u, ADP_NET_REASON_NONE, NETWORK_WIFI_CONNECTING);
}

static void what_the_tries_before_came_to(void)
{
    static const struct {
        uint16_t reason;
        network_wifi_t wifi;
    } k_after_one[] = {
        {ADP_NET_REASON_NO_AP_FOUND, NETWORK_WIFI_NOT_FOUND},
        {ADP_NET_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD, NETWORK_WIFI_NOT_FOUND},
        {ADP_NET_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY, NETWORK_WIFI_REFUSED},
        {ADP_NET_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD, NETWORK_WIFI_REFUSED},
        {ADP_NET_REASON_ATTEMPT_TIMEOUT, NETWORK_WIFI_CONNECTING},
        {ADP_NET_REASON_AUTH_FAIL, NETWORK_WIFI_CONNECTING},  // once may be chance
    };
    for (size_t i = 0u; i < sizeof(k_after_one) / sizeof(k_after_one[0]); ++i) {
        const uint16_t reason = k_after_one[i].reason;
        const uint32_t refusals = adp_net_reason_is_refusal(reason) ? 1u : 0u;
        check_wifi(NET_CONNECTING, 1u, refusals, reason, k_after_one[i].wifi);
        // A link that was lost, or one asked for anew, has not failed yet.
        check_wifi(NET_CONNECTING, 0u, 0u, reason, NETWORK_WIFI_CONNECTING);
    }
    check_wifi(NET_CONNECTING, 2u, 2u, ADP_NET_REASON_AUTH_FAIL, NETWORK_WIFI_REFUSED);
    check_wifi(NET_CONNECTING, 3u, 2u, ADP_NET_REASON_ATTEMPT_TIMEOUT, NETWORK_WIFI_REFUSED);
}

static void the_other_end_of_the_usb_cable(void)
{
    HAC_CHECK_EQ_INT(screen_facts_usb(false, false), USB_LINK_NONE);
    HAC_CHECK_EQ_INT(screen_facts_usb(false, true), USB_LINK_SERIAL);
    HAC_CHECK_EQ_INT(screen_facts_usb(true, false), USB_LINK_DISK);
    HAC_CHECK_EQ_INT(screen_facts_usb(true, true), USB_LINK_DISK);
}

int main(void)
{
    HAC_RUN(each_clock_source_has_its_word);
    HAC_RUN(the_touch_controller);
    HAC_RUN(the_rtc);
    HAC_RUN(its_drift_is_the_networks_to_know);
    HAC_RUN(the_network);
    HAC_RUN(what_the_tries_before_came_to);
    HAC_RUN(the_other_end_of_the_usb_cable);
    return hac_test_summary();
}
