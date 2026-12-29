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

static diag_card_state_t card_state(adp_sd_state_t state)
{
    switch (state) {
        case ADP_SD_UNREADABLE:
            return DIAG_CARD_NO_FAT;
        case ADP_SD_EJECTED:
            return DIAG_CARD_EJECTED;
        case ADP_SD_LENT:
            return DIAG_CARD_LENT;
        case ADP_SD_NOT_TRIED:
        case ADP_SD_MOUNTED:
        case ADP_SD_NO_CARD:
        case ADP_SD_LOST:
            break;
    }
    return DIAG_CARD_AS_RECORDED;
}

diag_card_t screen_facts_card(const card_writer_card_t *c)
{
    if (c == NULL) {
        return (diag_card_t){.state = DIAG_CARD_AS_RECORDED};
    }
    return (diag_card_t){.state = card_state(c->state),
                         .type = c->type,
                         .capacity_mb = c->capacity_mb,
                         .free_known = c->free_known,
                         .free_mb = c->free_mb};
}

usb_link_t screen_facts_usb(bool disk, bool host)
{
    if (disk) {
        return USB_LINK_DISK;
    }
    return host ? USB_LINK_SERIAL : USB_LINK_NONE;
}
