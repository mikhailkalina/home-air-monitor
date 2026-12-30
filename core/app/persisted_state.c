// SPDX-License-Identifier: Apache-2.0

#include "app/persisted_state.h"

#include <stddef.h>
#include <stdint.h>

#include "domain/crc32.h"

// "HACs", as the bytes lie in memory.
#define MAGIC 0x73434148u

void persisted_state_seal(persisted_state_t *s, uint64_t now_ms)
{
    s->magic = MAGIC;
    s->version = PERSISTED_STATE_VERSION;
    s->saved_ms = now_ms;
    s->crc32 = crc32_of(s, offsetof(persisted_state_t, crc32));
}

bool persisted_state_valid(const persisted_state_t *s, uint64_t now_ms)
{
    return s->magic == MAGIC && s->version == PERSISTED_STATE_VERSION && s->saved_ms <= now_ms &&
           s->crc32 == crc32_of(s, offsetof(persisted_state_t, crc32));
}
