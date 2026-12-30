// SPDX-License-Identifier: Apache-2.0
//
// A line that somebody types and that is shown nowhere: a password at the console, a
// character at a time (docs/adr/0065-the-networks-settings-on-the-device.md). The console's
// own line editor echoes each one and keeps the line for its history.
//
// A line with something in it that cannot be used is read to its end all the same: what is
// left of it would be a command to the console, and echoed.

#ifndef HAC_APPS_FIRMWARE_ESP32_SECRET_LINE_H
#define HAC_APPS_FIRMWARE_ESP32_SECRET_LINE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SECRET_LINE_MORE = 0,  // it has not ended yet
    SECRET_LINE_DONE,      // it is in the buffer, with at least one character
    SECRET_LINE_GIVEN_UP,  // Enter alone, or Ctrl-C
    SECRET_LINE_TOO_LONG,  // more than the buffer holds
    SECRET_LINE_NOT_TEXT,  // a key among it that types no character
} secret_line_result_t;

typedef struct {
    char *text;
    size_t cap;
    size_t len;
    bool too_long;
    bool not_text;
} secret_line_t;

// `text` has room for `cap` bytes, the terminator among them.
void secret_line_begin(secret_line_t *line, char *text, size_t cap);

// The next character. CR or LF ends the line, but for a LF before anything else, which is what
// a terminal that sends both has left of the line before. Backspace and DEL take back one
// character, in UTF-8. The text is "" after every end but SECRET_LINE_DONE.
secret_line_result_t secret_line_take(secret_line_t *line, char c);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SECRET_LINE_H
