// SPDX-License-Identifier: Apache-2.0

#include "screen_facts.h"

#include <stddef.h>

const char *screen_facts_clock_word(wall_clock_source_t source)
{
    switch (source) {
        case WALL_CLOCK_SOURCE_RTC:
            return "rtc";
        case WALL_CLOCK_SOURCE_CONSOLE:
            return "console";
        case WALL_CLOCK_SOURCE_KEPT:
            return "kept";
        case WALL_CLOCK_SOURCE_SNTP:
            return "sntp";
        case WALL_CLOCK_SOURCE_NONE:
            break;
    }
    return NULL;
}

diag_touch_t screen_facts_touch(const adp_input_health_t *h)
{
    diag_touch_t t = {.state = DIAG_DEVICE_STARTING, .failures = h->read_errors, .address = 0u};
    if (!h->init_done) {
        return t;
    }
    if (h->asleep) {
        t.state = DIAG_DEVICE_ASLEEP;
    } else if (h->ready) {
        t.state = DIAG_DEVICE_RUNNING;
        t.address = h->address;
    } else {
        t.state = DIAG_DEVICE_MISSING;
    }
    return t;
}

static diag_device_state_t rtc_state(wall_clock_rtc_condition_t condition)
{
    switch (condition) {
        case WALL_CLOCK_RTC_HOLDS_TIME:
            return DIAG_DEVICE_RUNNING;
        case WALL_CLOCK_RTC_NO_TIME:
            return DIAG_DEVICE_NO_TIME;
        case WALL_CLOCK_RTC_NOT_ANSWERING:
            return DIAG_DEVICE_MISSING;
        case WALL_CLOCK_RTC_NOT_READ:
            break;
    }
    return DIAG_DEVICE_STARTING;
}

diag_rtc_t screen_facts_rtc(const wall_clock_rtc_health_t *h, const net_time_status_t *net_time)
{
    diag_rtc_t r = {.state = rtc_state(wall_clock_health_condition(h)), .failures = h->failures};
    if (net_time != NULL) {
        r.drift_known = net_time->drift_known;
        r.drift_ppm = net_time->drift_ppm;
    }
    return r;
}

static network_wifi_t while_connecting(const adp_net_machine_stats_t *stats)
{
    if (stats->failures_in_a_row == 0u) {
        return NETWORK_WIFI_CONNECTING;
    }
    if (adp_net_machine_refused(stats)) {
        return NETWORK_WIFI_REFUSED;
    }
    switch (stats->last_reason) {
        case ADP_NET_REASON_NO_AP_FOUND:
        case ADP_NET_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            return NETWORK_WIFI_NOT_FOUND;
        // It is there: protected, and there is no password, or older than WPA2.
        case ADP_NET_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case ADP_NET_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
            return NETWORK_WIFI_REFUSED;
        default:
            return NETWORK_WIFI_CONNECTING;
    }
}

network_wifi_t screen_facts_wifi(const adp_net_status_t *net)
{
    if (net->ssid[0] == '\0') {
        return NETWORK_WIFI_NOT_SET_UP;
    }
    if (net->init_status != HAL_OK) {
        return NETWORK_WIFI_FAILED;
    }
    switch (net->state) {
        case NET_UP:
            return NETWORK_WIFI_CONNECTED;
        case NET_CONNECTING:
            return while_connecting(&net->stats);
        case NET_FAILED:
            return NETWORK_WIFI_FAILED;
        case NET_DOWN:
        default:
            return NETWORK_WIFI_OFF;
    }
}

usb_link_t screen_facts_usb(bool disk, bool host)
{
    if (disk) {
        return USB_LINK_DISK;
    }
    return host ? USB_LINK_SERIAL : USB_LINK_NONE;
}
