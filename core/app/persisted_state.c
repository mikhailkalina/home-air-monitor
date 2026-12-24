// SPDX-License-Identifier: Apache-2.0

#include "app/persisted_state.h"

#include <stddef.h>
#include <stdint.h>

// "HACs", as the bytes lie in memory.
#define MAGIC 0x73434148u

// CRC-32 as in ISO 3309 and zlib: reflected, over a polynomial of 0x04C11DB7. A bit
// at a time, without a table: a few milliseconds for the whole block, once a sleep.
#define CRC32_POLYNOMIAL_REFLECTED 0xEDB88320u

static uint32_t crc32_of(const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0u; i < size; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1) ^ (((crc & 1u) != 0u) ? CRC32_POLYNOMIAL_REFLECTED : 0u);
        }
    }
    return ~crc;
}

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
