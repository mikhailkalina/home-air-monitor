// SPDX-License-Identifier: Apache-2.0
//
// A script of what happens to a simulated thing, as the command line has it:
//
//   "<t_s>:<word>;<t_s>:<word>;..."
//
// at t_s seconds (a decimal) what the word says, in time order. The words are the caller's:
// adp_net_sim.h's "down" and "up", the simulator's --card-script.

#ifndef HAC_PLATFORM_HOST_HOST_SCRIPT_H
#define HAC_PLATFORM_HOST_HOST_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t at_ms;
    size_t word;  // which of the words
} host_script_event_t;

typedef struct {
    const char *const *words;
    size_t word_count;
} host_script_words_t;

// Parses `text` into the free tail of `events`, whose first `*count` of `room` are there already,
// and counts them in. HAL_ERR_INVALID_ARG, with a sentence in `err` saying what is wrong and
// nothing counted in, for a malformed item, a time out of order or earlier than the last there is,
// more than fit, or none.
hal_status_t host_script_parse(const char *text, const host_script_words_t *words,
                               host_script_event_t *events, size_t room, size_t *count, char *err,
                               size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_HOST_SCRIPT_H
