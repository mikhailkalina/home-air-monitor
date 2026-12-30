// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/secret_line.c: a password typed at the console, as terminals send
// it.

#include "secret_line.h"

#include <stddef.h>
#include <string.h>

#include "hac_test.h"

#define CAP 9u  // eight characters and the terminator

static char g_text[CAP];
static secret_line_t g_line;

// Every character of `typed` until one ends the line; how many were left over is in `*left`.
static secret_line_result_t type(const char *typed, size_t *left)
{
    memset(g_text, 'x', sizeof(g_text));
    secret_line_begin(&g_line, g_text, sizeof(g_text));
    const size_t n = strlen(typed);
    for (size_t i = 0u; i < n; ++i) {
        const secret_line_result_t result = secret_line_take(&g_line, typed[i]);
        if (result != SECRET_LINE_MORE) {
            *left = n - i - 1u;
            return result;
        }
    }
    *left = 0u;
    return SECRET_LINE_MORE;
}

static bool gives(const char *typed, const char *text)
{
    size_t left = 0u;
    return type(typed, &left) == SECRET_LINE_DONE && left == 0u && strcmp(g_text, text) == 0;
}

// ... and leaves nothing of itself in the buffer or for the console.
static bool ends_as(const char *typed, secret_line_result_t want)
{
    size_t left = 0u;
    const secret_line_result_t result = type(typed, &left);
    size_t held = 0u;
    for (size_t i = 0u; i < sizeof(g_text); ++i) {
        held += (g_text[i] != '\0') ? 1u : 0u;
    }
    return result == want && left == 0u && held == 0u;
}

static void a_line_ends_with_enter(void)
{
    HAC_CHECK(gives("secret\r", "secret"));
    HAC_CHECK(gives("secret\n", "secret"));
    HAC_CHECK(gives(" a \"b\\\r", " a \"b\\"));
    HAC_CHECK(gives("12345678\r", "12345678"));  // as long as there is room for
    size_t left = 0u;
    HAC_CHECK_EQ_INT(type("secret", &left), SECRET_LINE_MORE);
}

// A terminal that sends CR and LF has the LF of the command left.
static void the_line_before_is_not_an_answer(void)
{
    HAC_CHECK(gives("\nsecret\r", "secret"));
}

static void nothing_typed_gives_up(void)
{
    HAC_CHECK(ends_as("\r", SECRET_LINE_GIVEN_UP));
    HAC_CHECK(ends_as("\n\r", SECRET_LINE_GIVEN_UP));
    HAC_CHECK(ends_as("a\b\r", SECRET_LINE_GIVEN_UP));
    HAC_CHECK(ends_as("sec\x03", SECRET_LINE_GIVEN_UP));
}

static void backspace_takes_a_character_back(void)
{
    HAC_CHECK(gives("sex\bcret\r", "secret"));
    HAC_CHECK(gives("sex\x7F"
                    "cret\r",
                    "secret"));
    HAC_CHECK(gives("\b\bab\r", "ab"));
    HAC_CHECK(gives("a\xC5\xA1\b"
                    "b\r",
                    "ab"));  // an "š" is two bytes
    HAC_CHECK(gives("a\xE2\x82\xAC\b"
                    "b\r",
                    "ab"));
}

// To its end: the rest would be a command, and echoed.
static void what_cannot_be_used_is_read_to_its_end(void)
{
    HAC_CHECK(ends_as("123456789\r", SECRET_LINE_TOO_LONG));
    HAC_CHECK(ends_as("123456789abcdefgh\r", SECRET_LINE_TOO_LONG));
    HAC_CHECK(ends_as("ab\tcd\r", SECRET_LINE_NOT_TEXT));
    HAC_CHECK(ends_as("\x1B[A\r", SECRET_LINE_NOT_TEXT));
    HAC_CHECK(ends_as("\t\n", SECRET_LINE_NOT_TEXT));
}

int main(void)
{
    HAC_RUN(a_line_ends_with_enter);
    HAC_RUN(the_line_before_is_not_an_answer);
    HAC_RUN(nothing_typed_gives_up);
    HAC_RUN(backspace_takes_a_character_back);
    HAC_RUN(what_cannot_be_used_is_read_to_its_end);
    return hac_test_summary();
}
