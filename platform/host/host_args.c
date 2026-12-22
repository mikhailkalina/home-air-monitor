// SPDX-License-Identifier: Apache-2.0

#include "host_args.h"

#include <math.h>
#include <stdlib.h>

bool host_arg_u32(const char *text, uint32_t *out)
{
    if (*text == '\0') {
        return false;
    }
    uint64_t value = 0u;
    for (const char *p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        value = value * 10u + (uint64_t)(*p - '0');
        if (value > UINT32_MAX) {
            return false;
        }
    }
    *out = (uint32_t)value;
    return true;
}

bool host_arg_positive(const char *text, double *out)
{
    char *end = NULL;
    const double value = strtod(text, &end);
    if (end == text || *end != '\0' || !isfinite(value) || value <= 0.0) {
        return false;
    }
    *out = value;
    return true;
}
