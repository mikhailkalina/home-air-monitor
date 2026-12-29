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

static void the_card(void)
{
    static const struct {
        adp_sd_state_t of_the_card;
        diag_card_state_t shown;
    } k_states[] = {
        {ADP_SD_NOT_TRIED, DIAG_CARD_AS_RECORDED},
        {ADP_SD_MOUNTED, DIAG_CARD_AS_RECORDED},
        {ADP_SD_NO_CARD, DIAG_CARD_AS_RECORDED},
        {ADP_SD_LOST, DIAG_CARD_AS_RECORDED},
        {ADP_SD_UNREADABLE, DIAG_CARD_NO_FAT},
        {ADP_SD_EJECTED, DIAG_CARD_EJECTED},
        {ADP_SD_LENT, DIAG_CARD_LENT},
    };
    for (size_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        const card_writer_card_t c = {.state = k_states[i].of_the_card};
        HAC_CHECK_EQ_INT(screen_facts_card(&c).state, k_states[i].shown);
    }
    const card_writer_card_t mounted = {.state = ADP_SD_MOUNTED,
                                        .type = "SDHC",
                                        .capacity_mb = 14772u,
                                        .free_known = true,
                                        .free_mb = 14543u};
    const diag_card_t c = screen_facts_card(&mounted);
    HAC_CHECK(strcmp(c.type, "SDHC") == 0 && c.free_known);
    HAC_CHECK_EQ_INT(c.capacity_mb, 14772);
    HAC_CHECK_EQ_INT(c.free_mb, 14543);
    HAC_CHECK(screen_facts_card(NULL).type == NULL);
    HAC_CHECK_EQ_INT(screen_facts_card(NULL).state, DIAG_CARD_AS_RECORDED);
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
    HAC_RUN(the_card);
    HAC_RUN(the_other_end_of_the_usb_cable);
    return hac_test_summary();
}
