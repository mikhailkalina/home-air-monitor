// SPDX-License-Identifier: Apache-2.0
//
// core/app/persisted_state.c: a block is believed as it was sealed, and in no other
// form (docs/adr/0051-what-survives-a-deep-sleep.md).

#include "app/persisted_state.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hac_test.h"

#define SAVED_MS 86400000u

static persisted_state_t g_state;

static void fill(void)
{
    memset(&g_state, 0, sizeof(g_state));
    g_state.sleeps = 7u;
    g_state.sensors.count = 2u;
    g_state.policy.partials_since_full = 4u;
    g_state.rendered_ms = SAVED_MS - 1000u;
    persisted_state_seal(&g_state, SAVED_MS);
}

static void a_sealed_block_is_valid_from_then_on(void)
{
    fill();
    HAC_CHECK_EQ_U64(g_state.saved_ms, SAVED_MS);
    HAC_CHECK(persisted_state_valid(&g_state, SAVED_MS));
    HAC_CHECK(persisted_state_valid(&g_state, SAVED_MS + 300000u));
    HAC_CHECK_EQ_INT(g_state.sleeps, 7);  // sealing changes nothing it was given
}

// Every byte up to the padding at its end: the memory it lies in is not checked by
// anything else.
static void one_bit_changed_anywhere_is_seen(void)
{
    fill();
    uint8_t *bytes = (uint8_t *)&g_state;
    const size_t end = offsetof(persisted_state_t, crc32) + sizeof(g_state.crc32);
    size_t missed = 0u;
    for (size_t i = 0u; i < end; ++i) {
        const uint8_t bit = (uint8_t)(1u << (i % 8u));
        bytes[i] ^= bit;
        missed += persisted_state_valid(&g_state, UINT64_MAX) ? 1u : 0u;
        bytes[i] ^= bit;
    }
    HAC_CHECK_EQ_U64(missed, 0u);
    HAC_CHECK(persisted_state_valid(&g_state, SAVED_MS));
    printf("  the block is %zu bytes of the %u there is room for\n", sizeof(g_state),
           PORT_STORAGE_RETAINED_MAX_BYTES);
}

// A clock that has started again from 0 did not live through what the block is of.
static void a_block_from_the_clocks_future_is_refused(void)
{
    fill();
    HAC_CHECK(!persisted_state_valid(&g_state, SAVED_MS - 1u));
    HAC_CHECK(!persisted_state_valid(&g_state, 0u));
}

static void memory_that_holds_no_block_is_refused(void)
{
    memset(&g_state, 0, sizeof(g_state));
    HAC_CHECK(!persisted_state_valid(&g_state, SAVED_MS));
    memset(&g_state, 0xFF, sizeof(g_state));
    HAC_CHECK(!persisted_state_valid(&g_state, SAVED_MS));
}

static uint32_t zlib_crc32(const void *data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < size; ++i) {
        crc ^= ((const uint8_t *)data)[i];
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

// The checksum is over the envelope too, so a block of another version, or of
// something else altogether, is made here as its own firmware would seal it.
static void a_whole_block_of_something_else_is_refused(void)
{
    HAC_CHECK_EQ_U64(zlib_crc32("123456789", 9u), 0xCBF43926u);  // its known value
    fill();
    const size_t covered = offsetof(persisted_state_t, crc32);
    HAC_CHECK_EQ_U64(g_state.crc32, zlib_crc32(&g_state, covered));

    g_state.version++;
    g_state.crc32 = zlib_crc32(&g_state, covered);
    HAC_CHECK(!persisted_state_valid(&g_state, SAVED_MS));

    g_state.version--;
    g_state.magic++;
    g_state.crc32 = zlib_crc32(&g_state, covered);
    HAC_CHECK(!persisted_state_valid(&g_state, SAVED_MS));
}

int main(void)
{
    HAC_RUN(a_sealed_block_is_valid_from_then_on);
    HAC_RUN(one_bit_changed_anywhere_is_seen);
    HAC_RUN(a_block_from_the_clocks_future_is_refused);
    HAC_RUN(memory_that_holds_no_block_is_refused);
    HAC_RUN(a_whole_block_of_something_else_is_refused);
    return hac_test_summary();
}
