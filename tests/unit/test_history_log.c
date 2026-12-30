// SPDX-License-Identifier: Apache-2.0
//
// core/history/history_log.c: records come back in the order they were written in, through a
// restart, a deep sleep, a full ring and a loss of power at any byte
// (docs/adr/0062-the-history-of-the-readings.md).

#include "history/history_log.h"

#include <stdio.h>
#include <string.h>

#include "adp_flash_host.h"
#include "hac_test.h"

#define SECTORS 4u
#define PER_SECTOR (ADP_FLASH_HOST_SECTOR_BYTES / HISTORY_LOG_SLOT_BYTES - 1u)

static uint8_t g_bytes[SECTORS * ADP_FLASH_HOST_SECTOR_BYTES];
static uint8_t g_copy[sizeof(g_bytes)];
static adp_flash_host_t g_flash;
static history_log_t g_log;

// What a visit came by.
typedef struct {
    uint32_t count;
    uint32_t first_s;
    uint32_t last_s;
    bool in_order;
    bool whole;  // each as record() makes it
} seen_t;

static history_record_t record(uint32_t utc_s)
{
    history_record_t r = {.utc_s = utc_s};
    for (size_t i = 0u; i < HISTORY_LOG_VALUES; ++i) {
        r.values[i] = (int16_t)(utc_s * 3u + i);
    }
    return r;
}

static void see(void *ctx, const history_record_t *r)
{
    seen_t *seen = ctx;
    const history_record_t should = record(r->utc_s);
    if (seen->count == 0u) {
        seen->first_s = r->utc_s;
        seen->in_order = true;
        seen->whole = true;
    } else {
        seen->in_order = seen->in_order && r->utc_s == seen->last_s + 1u;
    }
    seen->whole = seen->whole && memcmp(should.values, r->values, sizeof(r->values)) == 0;
    seen->last_s = r->utc_s;
    seen->count++;
}

static seen_t visit(uint32_t newest)
{
    seen_t seen = {.count = 0u};
    HAC_CHECK_EQ_INT(history_log_visit(&g_log, newest, see, &seen), HAL_OK);
    return seen;
}

// A new chip, or whatever `byte` says is in it.
static void start_with(uint8_t byte)
{
    memset(g_bytes, byte, sizeof(g_bytes));
    adp_flash_host_init(&g_flash, g_bytes, SECTORS);
    history_log_init(&g_log, adp_flash_host_port(&g_flash));
}

static void restart(void)
{
    history_log_init(&g_log, adp_flash_host_port(&g_flash));
}

// Records of the seconds from `from` on.
static void append(uint32_t from, uint32_t count)
{
    uint32_t failed = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        const history_record_t r = record(from + i);
        failed += (history_log_append(&g_log, &r) == HAL_OK) ? 0u : 1u;
    }
    HAC_CHECK_EQ_U64(failed, 0u);
}

static void an_empty_flash_has_no_records(void)
{
    start_with(PORT_FLASH_ERASED);
    HAC_CHECK_EQ_INT(history_log_open(&g_log), HAL_OK);
    HAC_CHECK_EQ_U64(visit(1000u).count, 0u);
    HAC_CHECK_EQ_U64(g_flash.erasures, 0u);  // to look changes nothing
}

static void what_another_firmware_left_is_no_record_and_gives_way(void)
{
    start_with(0x00u);
    HAC_CHECK_EQ_U64(visit(1000u).count, 0u);
    append(100u, 3u);
    const seen_t seen = visit(1000u);
    HAC_CHECK_EQ_U64(seen.count, 3u);
    HAC_CHECK(seen.whole && seen.in_order);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

static void records_come_back_in_order_through_a_restart(void)
{
    start_with(PORT_FLASH_ERASED);
    append(100u, 10u);
    restart();
    append(110u, 5u);
    restart();
    const seen_t seen = visit(1000u);
    HAC_CHECK_EQ_U64(seen.count, 15u);
    HAC_CHECK_EQ_U64(seen.first_s, 100u);
    HAC_CHECK_EQ_U64(seen.last_s, 114u);
    HAC_CHECK(seen.whole && seen.in_order);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

// Restarted after every record, at every place of a sector and across its end.
static void a_restart_at_any_place_finds_the_end(void)
{
    start_with(PORT_FLASH_ERASED);
    const uint32_t count = 2u * PER_SECTOR + 7u;
    for (uint32_t i = 0u; i < count; ++i) {
        append(100u + i, 1u);
        restart();
    }
    const seen_t seen = visit(count);
    HAC_CHECK_EQ_U64(seen.count, count);
    HAC_CHECK(seen.whole && seen.in_order);
    HAC_CHECK_EQ_U64(g_flash.erasures, 3u);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

// Round and round: the oldest sector gives way, and what is left is without a hole.
static void a_full_ring_loses_its_oldest_sector(void)
{
    start_with(PORT_FLASH_ERASED);
    const uint32_t written = 11u * PER_SECTOR + 20u;
    append(1000u, written);
    for (unsigned pass = 0u; pass < 2u; ++pass) {
        const seen_t seen = visit(100000u);
        HAC_CHECK_EQ_U64(seen.count, 3u * PER_SECTOR + 20u);
        HAC_CHECK_EQ_U64(seen.last_s, 1000u + written - 1u);
        HAC_CHECK(seen.whole && seen.in_order);
        restart();
    }
    HAC_CHECK_EQ_U64(g_flash.erasures, 12u);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

static uint32_t oldest(void)
{
    uint32_t utc_s = 77u;
    HAC_CHECK_EQ_INT(history_log_oldest(&g_log, &utc_s), HAL_OK);
    return utc_s;
}

// The first that is still there and whole, through a restart, round the ring and past damage.
static void the_oldest_record_is_found(void)
{
    start_with(0x00u);
    HAC_CHECK_EQ_U64(oldest(), 0u);
    append(1000u, 1u);
    HAC_CHECK_EQ_U64(oldest(), 1000u);
    append(1001u, 3u * PER_SECTOR);
    restart();
    HAC_CHECK_EQ_U64(oldest(), 1000u);
    g_bytes[HISTORY_LOG_SLOT_BYTES] ^= 1u;  // the first record
    HAC_CHECK_EQ_U64(oldest(), 1001u);
    memset(&g_bytes[HISTORY_LOG_SLOT_BYTES], 0, PER_SECTOR * HISTORY_LOG_SLOT_BYTES);
    HAC_CHECK_EQ_U64(oldest(), 1000u + PER_SECTOR);
    append(1001u + 3u * PER_SECTOR, PER_SECTOR);  // and the ring has come round
    HAC_CHECK_EQ_U64(oldest(), 1000u + PER_SECTOR);
}

// Only as much is read as may hold them: an hour's graph is not to read a month.
static void a_visit_reads_few_more_than_it_is_asked_for(void)
{
    start_with(PORT_FLASH_ERASED);
    append(1000u, 4u * PER_SECTOR);
    const seen_t few = visit(10u);
    HAC_CHECK_EQ_U64(few.count, 2u * PER_SECTOR);
    HAC_CHECK_EQ_U64(few.last_s, 1000u + 4u * PER_SECTOR - 1u);
    append(5000u, 1u);
    const seen_t still = visit(PER_SECTOR);
    HAC_CHECK_EQ_U64(still.count, 2u * PER_SECTOR + 1u);
}

static void a_deep_sleep_goes_on_without_looking(void)
{
    start_with(PORT_FLASH_ERASED);
    append(100u, 10u);
    const history_log_kept_t kept = g_log.end;
    restart();
    history_log_resume(&g_log, &kept);
    append(110u, 3u);
    const seen_t seen = visit(1000u);
    HAC_CHECK_EQ_U64(seen.count, 13u);
    HAC_CHECK(seen.whole && seen.in_order);

    // An end kept before anything was opened is not one: nothing is lost by it.
    restart();
    const history_log_kept_t unknown = g_log.end;
    history_log_resume(&g_log, &unknown);
    append(113u, 1u);
    HAC_CHECK_EQ_U64(visit(1000u).count, 14u);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

// The flash is ahead of what was kept: nothing is written over what is there.
static void an_end_older_than_the_flash_is_found_again(void)
{
    start_with(PORT_FLASH_ERASED);
    append(100u, 10u);
    const history_log_kept_t old = g_log.end;
    append(110u, PER_SECTOR);
    restart();
    history_log_resume(&g_log, &old);
    append(110u + PER_SECTOR, 1u);
    const seen_t seen = visit(1000u);
    HAC_CHECK_EQ_U64(seen.count, 11u + PER_SECTOR);
    HAC_CHECK(seen.whole && seen.in_order);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

// --- a loss of power --------------------------------------------------------------------

// The flash under the log, whose writes and erasures stop for good after so many bytes.
typedef struct {
    port_flash_t port;
    uint32_t bytes_left;
    bool fails;  // it says so; or the chip is gone with the call
} dying_flash_t;

static dying_flash_t g_dying;

static hal_status_t dying_read(port_flash_t *self, uint32_t offset, void *data, size_t size)
{
    (void)self;
    port_flash_t *inner = adp_flash_host_port(&g_flash);
    return inner->read(inner, offset, data, size);
}

static hal_status_t dying_write(port_flash_t *self, uint32_t offset, const void *data, size_t size)
{
    (void)self;
    port_flash_t *inner = adp_flash_host_port(&g_flash);
    const size_t n = (size < g_dying.bytes_left) ? size : g_dying.bytes_left;
    g_dying.bytes_left -= (uint32_t)n;
    if (n > 0u) {
        (void)inner->write(inner, offset, data, n);
    }
    return (n == size) ? HAL_OK : HAL_ERR_IO;
}

static hal_status_t dying_erase(port_flash_t *self, uint32_t sector)
{
    (void)self;
    port_flash_t *inner = adp_flash_host_port(&g_flash);
    if (g_dying.bytes_left == 0u) {
        return HAL_ERR_IO;
    }
    return inner->erase(inner, sector);
}

static void die_after(uint32_t bytes)
{
    g_dying = (dying_flash_t){.port = *adp_flash_host_port(&g_flash), .bytes_left = bytes};
    g_dying.port.read = dying_read;
    g_dying.port.write = dying_write;
    g_dying.port.erase = dying_erase;
}

// Cut at every byte of a record, and of the header and the record that begin a sector: what was
// there before is there after, and the log goes on.
static void a_loss_of_power_costs_the_record_it_met(void)
{
    static const uint32_t k_before[] = {5u, PER_SECTOR, 4u * PER_SECTOR};
    unsigned lost_more = 0u;
    for (size_t c = 0u; c < sizeof(k_before) / sizeof(k_before[0]); ++c) {
        start_with(PORT_FLASH_ERASED);
        append(1000u, k_before[c]);
        const uint32_t kept = visit(100000u).count;
        memcpy(g_copy, g_bytes, sizeof(g_bytes));
        const uint32_t whole =
            (k_before[c] % PER_SECTOR == 0u) ? 2u * HISTORY_LOG_SLOT_BYTES : HISTORY_LOG_SLOT_BYTES;
        for (uint32_t bytes = 0u; bytes < whole; ++bytes) {
            memcpy(g_bytes, g_copy, sizeof(g_bytes));
            die_after(bytes);
            history_log_init(&g_log, &g_dying.port);
            const history_record_t met = record(500u);
            HAC_CHECK(history_log_append(&g_log, &met) != HAL_OK);
            restart();
            append(1000u + k_before[c], 2u);
            const seen_t seen = visit(100000u);
            // A ring that was full has lost its oldest sector to the new one.
            const uint32_t left = (kept == 4u * PER_SECTOR) ? 3u * PER_SECTOR : kept;
            lost_more += (seen.count == left + 2u && seen.whole && seen.in_order) ? 0u : 1u;
        }
    }
    HAC_CHECK_EQ_U64(lost_more, 0u);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

// The device lives on, and its flash fails for a while.
static void a_flash_that_fails_says_so_and_the_log_goes_on(void)
{
    start_with(PORT_FLASH_ERASED);
    append(100u, 5u);
    die_after(7u);
    g_log.flash = &g_dying.port;
    const history_record_t met = record(500u);
    HAC_CHECK_EQ_INT(history_log_append(&g_log, &met), HAL_ERR_IO);
    HAC_CHECK_EQ_INT(history_log_append(&g_log, &met), HAL_ERR_IO);
    g_dying.bytes_left = UINT32_MAX;
    append(105u, 5u);
    const seen_t seen = visit(1000u);
    HAC_CHECK_EQ_U64(seen.count, 10u);
    HAC_CHECK(seen.whole && seen.in_order);
    HAC_CHECK_EQ_U64(g_flash.overwrites, 0u);
}

static void no_area_is_not_found(void)
{
    adp_flash_host_init(&g_flash, g_bytes, 0u);
    restart();
    const history_record_t r = record(1u);
    seen_t seen = {.count = 0u};
    HAC_CHECK_EQ_INT(history_log_open(&g_log), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(history_log_append(&g_log, &r), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(history_log_visit(&g_log, 1u, see, &seen), HAL_ERR_NOT_FOUND);
}

int main(void)
{
    HAC_RUN(an_empty_flash_has_no_records);
    HAC_RUN(what_another_firmware_left_is_no_record_and_gives_way);
    HAC_RUN(records_come_back_in_order_through_a_restart);
    HAC_RUN(a_restart_at_any_place_finds_the_end);
    HAC_RUN(a_full_ring_loses_its_oldest_sector);
    HAC_RUN(the_oldest_record_is_found);
    HAC_RUN(a_visit_reads_few_more_than_it_is_asked_for);
    HAC_RUN(a_deep_sleep_goes_on_without_looking);
    HAC_RUN(an_end_older_than_the_flash_is_found_again);
    HAC_RUN(a_loss_of_power_costs_the_record_it_met);
    HAC_RUN(a_flash_that_fails_says_so_and_the_log_goes_on);
    HAC_RUN(no_area_is_not_found);
    return hac_test_summary();
}
