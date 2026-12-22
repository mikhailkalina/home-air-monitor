// SPDX-License-Identifier: Apache-2.0
//
// The numbers on a host program's command line, taken whole or refused.
// strtoul() and atof() take what they can and make 0 of the rest: a
// "--duration 6o0" ran for 6 s, and a "--duration abc", 0, never ended.

#ifndef HAC_PLATFORM_HOST_HOST_ARGS_H
#define HAC_PLATFORM_HOST_HOST_ARGS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Decimal digits and nothing else, UINT32_MAX at most. On false `out` is
// left as it was, here and below.
bool host_arg_u32(const char *text, uint32_t *out);

// A finite number greater than 0, in any form strtod() reads.
bool host_arg_positive(const char *text, double *out);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_HOST_ARGS_H
