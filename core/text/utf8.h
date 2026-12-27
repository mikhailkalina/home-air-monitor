// SPDX-License-Identifier: Apache-2.0
//
// UTF-8 read a character at a time. Texts are written in it: a unit is "°C", and most
// languages need more than ASCII.

#ifndef HAC_CORE_TEXT_UTF8_H
#define HAC_CORE_TEXT_UTF8_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// What stands for bytes that are no UTF-8.
#define UTF8_REPLACEMENT 0xFFFDu

// The codepoint at `*text`, which moves past it; 0 at the end, where it stays. Bytes that
// are no UTF-8 -- a stray continuation, a sequence cut short, an overlong one, a surrogate
// -- are UTF8_REPLACEMENT, one for each byte that begins nothing. Never reads past the end.
uint32_t utf8_next(const char **text);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_TEXT_UTF8_H
