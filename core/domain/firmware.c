// SPDX-License-Identifier: Apache-2.0

#include "domain/firmware.h"

#include <stddef.h>

#define VERSION_NUMBERS 3u

typedef struct {
    uint16_t numbers[VERSION_NUMBERS];
} release_t;

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

// The number at `*text`, which moves past it. False for none, for one with a zero before it and
// for one that is too large.
static bool take_number(const char **text, uint16_t *out)
{
    const char *p = *text;
    if (!is_digit(p[0]) || (p[0] == '0' && is_digit(p[1]))) {
        return false;
    }
    uint32_t n = 0u;
    for (; is_digit(*p); ++p) {
        n = n * 10u + (uint32_t)(*p - '0');
        if (n > UINT16_MAX) {
            return false;
        }
    }
    *out = (uint16_t)n;
    *text = p;
    return true;
}

// The release that `text` begins with, and what follows it; NULL if it begins with none.
static const char *take_release(const char *text, release_t *out)
{
    if (text == NULL || *text != 'v') {
        return NULL;
    }
    ++text;
    for (size_t i = 0u; i < VERSION_NUMBERS; ++i) {
        if (i > 0u && *text++ != '.') {
            return NULL;
        }
        if (!take_number(&text, &out->numbers[i])) {
            return NULL;
        }
    }
    return text;
}

bool firmware_version_is_release(const char *text)
{
    release_t r;
    const char *rest = take_release(text, &r);
    return rest != NULL && *rest == '\0';
}

bool firmware_version_is_newer(const char *offered, const char *running)
{
    release_t new_one;
    const char *rest = take_release(offered, &new_one);
    if (rest == NULL || *rest != '\0') {
        return false;
    }
    release_t base;
    rest = take_release(running, &base);
    if (rest == NULL || (*rest != '\0' && *rest != '-')) {
        return true;
    }
    for (size_t i = 0u; i < VERSION_NUMBERS; ++i) {
        if (new_one.numbers[i] != base.numbers[i]) {
            return new_one.numbers[i] > base.numbers[i];
        }
    }
    return false;
}
