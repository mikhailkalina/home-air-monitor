// SPDX-License-Identifier: Apache-2.0
//
// ESP-IDF's logging as the firmware's own code meets it: a line goes, with its
// level's letter in front, through the function esp_log_set_vprintf() last set.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_LOG_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_LOG_H

#include <stdarg.h>

typedef enum {
    ESP_LOG_NONE = 0,
    ESP_LOG_ERROR,
    ESP_LOG_WARN,
    ESP_LOG_INFO,
    ESP_LOG_DEBUG,
    ESP_LOG_VERBOSE,
} esp_log_level_t;

typedef int (*vprintf_like_t)(const char *fmt, va_list args);

vprintf_like_t esp_log_set_vprintf(vprintf_like_t func);
void esp_log_level_set(const char *tag, esp_log_level_t level);  // "*" alone
esp_log_level_t esp_log_get_default_level(void);

void fake_esp_log(esp_log_level_t level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#define ESP_LOGE(tag, ...) fake_esp_log(ESP_LOG_ERROR, tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) fake_esp_log(ESP_LOG_WARN, tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) fake_esp_log(ESP_LOG_INFO, tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) fake_esp_log(ESP_LOG_DEBUG, tag, __VA_ARGS__)

// What the test calls.

// The next esp_log_set_vprintf() finds another task logging `text` the instant
// the new function is in, before it returns.
void fake_esp_log_line_at_install(const char *text);

// From here on the lines are kept, none of them printed: "L tag: message" and
// a newline each, without the time that ESP-IDF puts between.
void fake_esp_log_keep(void);

// Checks that these lines, and no others, were logged since fake_esp_log_keep()
// or the last such check.
void fake_esp_log_expect(const char *lines);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_LOG_H
