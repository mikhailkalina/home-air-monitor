// SPDX-License-Identifier: Apache-2.0

#include "secret_line.h"

#include <string.h>

#define CTRL_C 0x03
#define BACKSPACE 0x08
#define DEL 0x7F

// The bytes of a UTF-8 character after its first: 10xxxxxx.
#define UTF8_MASK 0xC0u
#define UTF8_CONTINUES 0x80u

void secret_line_begin(secret_line_t *line, char *text, size_t cap)
{
    *line = (secret_line_t){.text = text, .cap = cap};
    memset(text, 0, cap);
}

static bool continues(char c)
{
    return ((unsigned char)c & UTF8_MASK) == UTF8_CONTINUES;
}

static void take_back(secret_line_t *line)
{
    while (line->len > 0u) {
        const char last = line->text[--line->len];
        line->text[line->len] = '\0';
        if (!continues(last)) {
            return;
        }
    }
}

static secret_line_result_t end(secret_line_t *line)
{
    const secret_line_result_t result = line->not_text     ? SECRET_LINE_NOT_TEXT
                                        : line->too_long   ? SECRET_LINE_TOO_LONG
                                        : (line->len > 0u) ? SECRET_LINE_DONE
                                                           : SECRET_LINE_GIVEN_UP;
    if (result != SECRET_LINE_DONE) {
        memset(line->text, 0, line->cap);
    }
    return result;
}

static void add(secret_line_t *line, char c)
{
    if (line->len + 1u >= line->cap) {
        line->too_long = true;
        return;
    }
    line->text[line->len++] = c;
}

secret_line_result_t secret_line_take(secret_line_t *line, char c)
{
    const bool nothing_yet = line->len == 0u && !line->too_long && !line->not_text;
    if (c == '\n' && nothing_yet) {
        return SECRET_LINE_MORE;
    }
    if (c == '\r' || c == '\n') {
        return end(line);
    }
    if (c == CTRL_C) {
        memset(line->text, 0, line->cap);
        return SECRET_LINE_GIVEN_UP;
    }
    if (c == BACKSPACE || c == DEL) {
        take_back(line);
    } else if ((unsigned char)c < ' ') {
        line->not_text = true;
    } else {
        add(line, c);
    }
    return SECRET_LINE_MORE;
}
