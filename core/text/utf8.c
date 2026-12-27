// SPDX-License-Identifier: Apache-2.0

#include "text/utf8.h"

#include <stdbool.h>
#include <stddef.h>

// How a sequence begins: its length, the bits of the codepoint in its first byte, and the
// least codepoint that needs so many.
typedef struct {
    uint8_t mask;
    uint8_t lead;
    uint8_t length;
    uint32_t least;
} sequence_t;

static const sequence_t k_sequences[] = {
    {0x80u, 0x00u, 1u, 0x0u},
    {0xE0u, 0xC0u, 2u, 0x80u},
    {0xF0u, 0xE0u, 3u, 0x800u},
    {0xF8u, 0xF0u, 4u, 0x10000u},
};

static bool is_continuation(unsigned char c)
{
    return (c & 0xC0u) == 0x80u;
}

static bool is_character(uint32_t codepoint)
{
    const bool surrogate = codepoint >= 0xD800u && codepoint <= 0xDFFFu;
    return !surrogate && codepoint <= 0x10FFFFu;
}

// The sequence that `s` begins, or UTF8_REPLACEMENT with `*length` 1.
static uint32_t decode(const unsigned char *s, uint8_t *length)
{
    *length = 1u;
    for (size_t i = 0u; i < sizeof(k_sequences) / sizeof(k_sequences[0]); ++i) {
        const sequence_t *q = &k_sequences[i];
        if ((s[0] & q->mask) != q->lead) {
            continue;
        }
        uint32_t codepoint = s[0] & (unsigned char)~q->mask;
        for (uint8_t n = 1u; n < q->length; ++n) {
            if (!is_continuation(s[n])) {  // the terminator is none
                return UTF8_REPLACEMENT;
            }
            codepoint = (codepoint << 6) | (s[n] & 0x3Fu);
        }
        if (codepoint < q->least || !is_character(codepoint)) {
            return UTF8_REPLACEMENT;
        }
        *length = q->length;
        return codepoint;
    }
    return UTF8_REPLACEMENT;
}

uint32_t utf8_next(const char **text)
{
    const unsigned char *s = (const unsigned char *)*text;
    if (*s == 0u) {
        return 0u;
    }
    uint8_t length = 1u;
    const uint32_t codepoint = decode(s, &length);
    *text += length;
    return codepoint;
}
