// SPDX-License-Identifier: Apache-2.0

#include "domain/crc32.h"

// 0x04C11DB7, reflected.
#define POLYNOMIAL 0xEDB88320u

uint32_t crc32_of(const void *data, size_t size)
{
    const uint8_t *bytes = data;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0u; i < size; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1) ^ (((crc & 1u) != 0u) ? POLYNOMIAL : 0u);
        }
    }
    return ~crc;
}
