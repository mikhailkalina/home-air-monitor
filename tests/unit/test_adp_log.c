// SPDX-License-Identifier: Apache-2.0
//
// The board's port_log, platform/esp32_t5s3/adp_log.c, under a stand-in for
// ESP-IDF's logging: the line a call becomes, and where one that does not fit
// ends. The port_log contract runs on the device.

#include "adp_log.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "hac_test.h"

// The longest line, without its terminator (ADP_LOG_LINE_MAX).
#define LINE_MAX_CHARS 255u

#define PREFIX "I (0) tag: "

static fake_clock_t g_clock;
static adp_log_t g_log;
static char g_line[1024];  // what the console was given, its newline included

static int console_vprintf(const char *fmt, va_list args)
{
    return vsnprintf(g_line, sizeof(g_line), fmt, args);
}

static void say(const char *msg, const log_field_t *fields, size_t count)
{
    port_log_write(adp_log_port(&g_log), LOG_LEVEL_INFO, "tag", msg, fields, count);
}

static void every_field_is_written_past_LOG_FIELDS_MAX(void)
{
    const log_field_t fields[] = {
        log_i64("a", -1),  log_u64("b", 2u),   log_f32("c", 0.5f), log_bool("d", true),
        log_str("e", "x"), log_str("f", NULL), log_u64(NULL, 7u),  log_u64("h", 8u),
    };
    say("msg", fields, sizeof(fields) / sizeof(fields[0]));
    HAC_CHECK(strcmp(g_line, PREFIX "msg a=-1 b=2 c=0.500 d=true e=x f=(null) ?=7 h=8\n") == 0);
    say(NULL, fields, 1u);
    HAC_CHECK(strcmp(g_line, PREFIX " a=-1\n") == 0);
}

// A message of `length` characters, all but a field's " k=v" of it from the
// message itself: what is left on the line, and what it ends in.
static void check_line(size_t length, bool with_field, bool cut)
{
    char msg[512];
    const size_t from_msg = with_field ? length - 4u : length;
    memset(msg, 'x', from_msg);
    msg[from_msg] = '\0';
    const log_field_t field = log_str("k", "v");
    say(msg, &field, with_field ? 1u : 0u);

    const char *line = g_line + strlen(PREFIX);
    const size_t len = strlen(line) - 1u;  // the newline
    HAC_CHECK_EQ_U64(len, (length < LINE_MAX_CHARS) ? length : LINE_MAX_CHARS);
    HAC_CHECK((strcmp(line + len - 3u, "...\n") == 0) == cut);
}

static void a_line_that_does_not_fit_says_so(void)
{
    for (int with_field = 0; with_field <= 1; ++with_field) {
        check_line(LINE_MAX_CHARS - 1u, with_field == 1, false);
        check_line(LINE_MAX_CHARS, with_field == 1, false);
        check_line(LINE_MAX_CHARS + 1u, with_field == 1, true);
        check_line(LINE_MAX_CHARS + 200u, with_field == 1, true);
    }
}

int main(void)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    (void)esp_log_set_vprintf(console_vprintf);
    adp_log_init(&g_log);
    HAC_RUN(every_field_is_written_past_LOG_FIELDS_MAX);
    HAC_RUN(a_line_that_does_not_fit_says_so);
    fake_rtos_stop();
    return hac_test_summary();
}
