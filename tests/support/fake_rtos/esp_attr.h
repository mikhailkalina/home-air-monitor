// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's esp_attr.h, as far as hang_watch.c, card_writer.c and adp_storage.c use it: on a PC
// nothing restarts, so RTC memory is any memory. What a deep sleep leaves in it and a loss of power
// does not is in a section of its own, for fake_rtos_lose_power().

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ATTR_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ATTR_H

#define RTC_NOINIT_ATTR
#define RTC_DATA_ATTR __attribute__((section("fake_rtc_data")))

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ATTR_H
