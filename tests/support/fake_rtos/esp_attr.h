// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's esp_attr.h, as far as hang_watch.c, card_writer.c and adp_storage.c use it: on a PC
// nothing restarts, so RTC memory is any memory.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ATTR_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ATTR_H

#define RTC_NOINIT_ATTR
#define RTC_DATA_ATTR

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ATTR_H
