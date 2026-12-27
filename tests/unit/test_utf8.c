// SPDX-License-Identifier: Apache-2.0
//
// core/text/utf8.c: each character of a text once and in its order, and of bytes that are
// no UTF-8 one replacement each, without a step past the text's end.

#include "text/utf8.h"

#include <stddef.h>
#include <stdint.h>

#include "hac_test.h"

#define CODEPOINTS_MAX 8u

typedef struct {
    const char *text;
    uint32_t codepoints[CODEPOINTS_MAX];  // up to a 0
} sample_t;

static void check(const sample_t *s)
{
    const char *p = s->text;
    for (size_t i = 0u; i < CODEPOINTS_MAX; ++i) {
        const uint32_t c = utf8_next(&p);
        hac_test_check_u64(c, s->codepoints[i], "the codepoint", s->text, __LINE__);
        if (c == 0u || c != s->codepoints[i]) {
            break;
        }
    }
    HAC_CHECK_EQ_INT(*p, '\0');
    HAC_CHECK_EQ_U64(utf8_next(&p), 0u);  // and stays there
}

static void every_length_is_read(void)
{
    static const sample_t k_samples[] = {
        {"", {0u}},
        {"A~", {0x41u, 0x7Eu}},
        {"°C", {0xB0u, 0x43u}},
        {"CO₂", {0x43u, 0x4Fu, 0x2082u}},
        {"kΩ", {0x6Bu, 0x3A9u}},
        {"Ўė", {0x40Eu, 0x117u}},
        {"\xC2\x80\xDF\xBF", {0x80u, 0x7FFu}},                        // the ends of two bytes,
        {"\xE0\xA0\x80\xEF\xBF\xBF", {0x800u, 0xFFFFu}},              // ... of three,
        {"\xF0\x90\x80\x80\xF4\x8F\xBF\xBF", {0x10000u, 0x10FFFFu}},  // ... and of four
    };
    for (size_t i = 0u; i < sizeof(k_samples) / sizeof(k_samples[0]); ++i) {
        check(&k_samples[i]);
    }
}

#define BAD UTF8_REPLACEMENT

static void what_is_no_utf8_is_replaced(void)
{
    static const sample_t k_samples[] = {
        {"a\x80"
         "b",
         {0x61u, BAD, 0x62u}},     // a continuation of nothing
        {"\xFF", {BAD}},           // a byte that never is
        {"\xC3", {BAD}},           // cut short by the end
        {"\xE2\x82", {BAD, BAD}},  // ... after two of three
        {"\xC3"
         "a",
         {BAD, 0x61u}},                              // cut short by a letter
        {"\xC1\x81", {BAD, BAD}},                    // "A" in two bytes
        {"\xE0\x82\x80", {BAD, BAD, BAD}},           // overlong
        {"\xED\xA0\x80", {BAD, BAD, BAD}},           // a surrogate
        {"\xF4\x90\x80\x80", {BAD, BAD, BAD, BAD}},  // past the last codepoint
    };
    for (size_t i = 0u; i < sizeof(k_samples) / sizeof(k_samples[0]); ++i) {
        check(&k_samples[i]);
    }
}

int main(void)
{
    HAC_RUN(every_length_is_read);
    HAC_RUN(what_is_no_utf8_is_replaced);
    return hac_test_summary();
}
