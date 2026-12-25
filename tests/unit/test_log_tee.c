// SPDX-License-Identifier: Apache-2.0
//
// The hook that copies the log into the card's ring,
// apps/firmware_esp32/main/log_tee.c, compiled from where the firmware
// compiles it, under a stand-in for ESP-IDF's logging
// (tests/support/fake_rtos/esp_log.h). The hook goes in once per process, as
// once per boot: the checks run in order over the one installation.

#include "log_tee.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "hac_test.h"

#define TAG "test"

// The clock went on through a sleep of an hour; the boot's own timer began at 0.
#define SLEPT_MS 3600000u

static fake_clock_t g_clock;

// What reached the console: its last line, and how many.
static struct {
    char line[512];
    unsigned lines;
} g_console;

static int console_vprintf(const char *fmt, va_list args)
{
    g_console.lines++;
    return vsnprintf(g_console.line, sizeof(g_console.line), fmt, args);
}

// The ring's next line, taken out of it; "" when there is none.
static const char *next_line(char *level, uint64_t *mono_ms)
{
    static char text[LOG_TEE_SLOT_BYTES];
    text[0] = '\0';
    log_ring_t *ring = log_tee_ring();
    const log_ring_slot_t *slot = log_ring_peek(ring, SLEPT_MS + g_clock.now_ms);
    if (slot == NULL) {
        return text;
    }
    (void)snprintf(text, sizeof(text), "%s", slot->text);
    if (level != NULL) {
        *level = slot->level;
    }
    if (mono_ms != NULL) {
        *mono_ms = slot->mono_ms;
    }
    log_ring_release(ring);
    return text;
}

static void without_memory_nothing_is_hooked(void)
{
    fake_rtos_set_memory(false);
    HAC_CHECK_EQ_INT(log_tee_start(ESP_LOG_DEBUG, SLEPT_MS), HAL_ERR_NO_MEM);
    fake_rtos_set_memory(true);
    HAC_CHECK(log_tee_ring() == NULL);
    ESP_LOGI(TAG, "to the console alone");
    HAC_CHECK_EQ_INT((int)g_console.lines, 1);
}

// Another task logs the instant the hook is in, before log_tee_start() has
// been told what it replaced.
static void a_line_of_another_task_as_the_hook_goes_in(void)
{
    fake_esp_log_line_at_install("in between");
    HAC_CHECK_EQ_INT(log_tee_start(ESP_LOG_DEBUG, SLEPT_MS), HAL_OK);
    HAC_CHECK(strcmp(next_line(NULL, NULL), "I (0) other_task: in between\n") == 0);
    HAC_CHECK_EQ_INT(log_tee_start(ESP_LOG_DEBUG, SLEPT_MS), HAL_OK);  // in already
}

static void a_line_goes_to_the_console_and_the_ring(void)
{
    fake_clock_advance(&g_clock, 1234u);
    ESP_LOGW(TAG, "answer=%d", 42);
    HAC_CHECK(strcmp(g_console.line, "W (1234) test: answer=42\n") == 0);
    char level = '?';
    uint64_t mono_ms = 0u;
    HAC_CHECK(strcmp(next_line(&level, &mono_ms), "W (1234) test: answer=42\n") == 0);
    HAC_CHECK(level == 'W');
    HAC_CHECK_EQ_U64(mono_ms, SLEPT_MS + 1234u);
}

// The file more verbose than the console, as it was started here.
static void a_line_below_the_consoles_level_reaches_the_file_alone(void)
{
    const unsigned before = g_console.lines;
    ESP_LOGD(TAG, "detail");
    HAC_CHECK_EQ_INT((int)g_console.lines, (int)before);
    HAC_CHECK(strcmp(next_line(NULL, NULL), "D (1234) test: detail\n") == 0);
}

static void a_line_in_another_format_goes_both_ways(void)
{
    const unsigned before = g_console.lines;
    fake_esp_log(ESP_LOG_NONE, TAG, "no letter");
    HAC_CHECK_EQ_INT((int)g_console.lines, (int)before + 1);
    char level = '?';
    HAC_CHECK(strcmp(next_line(&level, NULL), "1234 test: no letter\n") == 0);
    HAC_CHECK(level == '\0');
}

// While the panel's rail comes up (docs/adr/0024): nothing in the PSRAM.
static void held_lines_reach_the_console_and_are_counted(void)
{
    const unsigned before = g_console.lines;
    log_tee_hold(true);
    ESP_LOGI(TAG, "one");
    ESP_LOGI(TAG, "two");
    log_tee_hold(false);
    HAC_CHECK_EQ_INT((int)g_console.lines, (int)before + 2);
    HAC_CHECK_EQ_U64(log_ring_used(log_tee_ring()), 0u);
    HAC_CHECK_EQ_U64(log_tee_take_held(), 2u);
    HAC_CHECK_EQ_U64(log_tee_take_held(), 0u);
    ESP_LOGI(TAG, "three");
    HAC_CHECK(strcmp(next_line(NULL, NULL), "I (1234) test: three\n") == 0);
}

static void a_full_ring_drops_lines_from_the_file_alone(void)
{
    const unsigned before = g_console.lines;
    for (unsigned i = 0u; i < LOG_TEE_SLOTS + 3u; ++i) {
        ESP_LOGI(TAG, "%u", i);
    }
    HAC_CHECK_EQ_U64(g_console.lines - before, LOG_TEE_SLOTS + 3u);
    HAC_CHECK_EQ_U64(log_tee_take_dropped(), 3u);
    HAC_CHECK_EQ_U64(log_tee_take_dropped(), 0u);
    HAC_CHECK(strcmp(next_line(NULL, NULL), "I (1234) test: 0\n") == 0);  // the oldest kept
}

int main(void)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    (void)esp_log_set_vprintf(console_vprintf);

    HAC_RUN(without_memory_nothing_is_hooked);
    HAC_RUN(a_line_of_another_task_as_the_hook_goes_in);
    HAC_RUN(a_line_goes_to_the_console_and_the_ring);
    HAC_RUN(a_line_below_the_consoles_level_reaches_the_file_alone);
    HAC_RUN(a_line_in_another_format_goes_both_ways);
    HAC_RUN(held_lines_reach_the_console_and_are_counted);
    HAC_RUN(a_full_ring_drops_lines_from_the_file_alone);

    fake_rtos_stop();
    return hac_test_summary();
}
