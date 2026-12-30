// SPDX-License-Identifier: Apache-2.0
//
// The check that says whether what was kept is what was written: a block through a deep sleep
// (app/persisted_state.h), a record in the flash (history/history_log.h).

#ifndef HAC_CORE_DOMAIN_CRC32_H
#define HAC_CORE_DOMAIN_CRC32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// CRC-32 as in ISO 3309 and zlib. A bit at a time, without a table: some microseconds a dozen
// bytes, a few milliseconds the largest block there is.
uint32_t crc32_of(const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_DOMAIN_CRC32_H
