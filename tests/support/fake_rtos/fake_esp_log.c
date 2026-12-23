// SPDX-License-Identifier: Apache-2.0

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "hac_test.h"

#define TEXT_MAX 1024u
#define KEPT_MAX 4096u
#define US_PER_MS 1000

// As ESP-IDF 5.5 starts (components/log/src/os/log_write.c), at the level
// sdkconfig.defaults leaves alone.
static vprintf_like_t s_vprintf = vprintf;
static esp_log_level_t s_level = ESP_LOG_INFO;
static const char *s_line_at_install;
static char s_kept[KEPT_MAX];

vprintf_like_t esp_log_set_vprintf(vprintf_like_t func)
{
    const vprintf_like_t old = s_vprintf;
    s_vprintf = func;
    if (s_line_at_install != NULL) {
        const char *text = s_line_at_install;
        s_line_at_install = NULL;
        ESP_LOGI("other_task", "%s", text);
    }
    return old;
}

void esp_log_level_set(const char *tag, esp_log_level_t level)
{
    if (strcmp(tag, "*") == 0) {
        s_level = level;
    }
}

esp_log_level_t esp_log_get_default_level(void)
{
    return s_level;
}

void fake_esp_log_line_at_install(const char *text)
{
    s_line_at_install = text;
}

// The format in the hook's hands is ESP-IDF's own, the level's letter in it.
static void print(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    (void)s_vprintf(fmt, args);
    va_end(args);
}

void fake_esp_log(esp_log_level_t level, const char *tag, const char *fmt, ...)
{
    if (level > s_level) {
        return;
    }
    char text[TEXT_MAX];
    va_list args;
    va_start(args, fmt);
    (void)vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);

    static const char *const FORMATS[] = {
        [ESP_LOG_NONE] = "%lld %s: %s\n",      [ESP_LOG_ERROR] = "E (%lld) %s: %s\n",
        [ESP_LOG_WARN] = "W (%lld) %s: %s\n",  [ESP_LOG_INFO] = "I (%lld) %s: %s\n",
        [ESP_LOG_DEBUG] = "D (%lld) %s: %s\n", [ESP_LOG_VERBOSE] = "V (%lld) %s: %s\n",
    };
    print(FORMATS[level], (long long)(esp_timer_get_time() / US_PER_MS), tag, text);
}

static int keep_vprintf(const char *fmt, va_list args)
{
    char line[TEXT_MAX];
    const int n = vsnprintf(line, sizeof(line), fmt, args);
    const char *after_time = strstr(line, ") ");
    const size_t used = strlen(s_kept);
    (void)snprintf(s_kept + used, sizeof(s_kept) - used, "%c %s", line[0],
                   (after_time != NULL) ? after_time + 2 : line);
    return n;
}

void fake_esp_log_keep(void)
{
    s_vprintf = keep_vprintf;
    s_kept[0] = '\0';
}

void fake_esp_log_expect(const char *lines)
{
    if (strcmp(s_kept, lines) != 0) {
        printf("  expected:\n%s  logged:\n%s", lines, s_kept);
    }
    HAC_CHECK(strcmp(s_kept, lines) == 0);
    s_kept[0] = '\0';
}
