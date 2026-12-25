// SPDX-License-Identifier: Apache-2.0

#include "measuring_since.h"

#include <stdbool.h>
#include <stdint.h>

#include "esp_attr.h"

#define RECORD_MAGIC 0x53434434u  // "SCD4"

// Kept through every reset, anything at all after a power-on.
static RTC_NOINIT_ATTR uint32_t s_magic;
static RTC_NOINIT_ATTR uint64_t s_began_ms;

void measuring_since_note(uint64_t powered_ms)
{
    s_began_ms = powered_ms;
    s_magic = RECORD_MAGIC;
}

uint64_t measuring_since_ms(uint64_t powered_ms)
{
    // From a later moment than now: the power went, the timer began again, and the memory
    // outlived a short cut.
    const bool known = s_magic == RECORD_MAGIC && s_began_ms <= powered_ms;
    if (!known) {
        measuring_since_note(powered_ms);
    }
    return powered_ms - s_began_ms;
}
