// SPDX-License-Identifier: Apache-2.0

#include "port_flash_contract.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// As much as the history writes at once, and more than its longest read.
#define RECORD_BYTES 16u
#define CHUNK_BYTES 512u

// Static: more than a small stack holds.
static uint8_t s_in[CHUNK_BYTES];
static uint8_t s_out[CHUNK_BYTES];

typedef struct {
    port_flash_t *f;
    contract_report_fn report;
    void *report_ctx;
    unsigned failures;
} run_t;

static void check(run_t *r, const char *name, bool ok)
{
    r->report(r->report_ctx, name, ok);
    if (!ok) {
        r->failures++;
    }
}

static void fill(uint8_t seed)
{
    for (size_t i = 0u; i < sizeof(s_in); ++i) {
        s_in[i] = (uint8_t)(seed + i * 7u);
    }
}

static hal_status_t write(run_t *r, uint32_t offset, uint8_t seed, size_t size)
{
    fill(seed);
    return r->f->write(r->f, offset, s_in, size);
}

// Whether what write() with `seed` and `size` gave is there.
static bool holds(run_t *r, uint32_t offset, uint8_t seed, size_t size)
{
    fill(seed);
    memset(s_out, 0, sizeof(s_out));
    return r->f->read(r->f, offset, s_out, size) == HAL_OK && memcmp(s_in, s_out, size) == 0;
}

// Whether every byte from `offset` to `end` is erased.
static bool erased(run_t *r, uint32_t offset, uint32_t end)
{
    while (offset < end) {
        const size_t n = (end - offset < CHUNK_BYTES) ? end - offset : CHUNK_BYTES;
        memset(s_out, 0, sizeof(s_out));
        if (r->f->read(r->f, offset, s_out, n) != HAL_OK) {
            return false;
        }
        for (size_t i = 0u; i < n; ++i) {
            if (s_out[i] != PORT_FLASH_ERASED) {
                return false;
            }
        }
        offset += (uint32_t)n;
    }
    return true;
}

static void erasures(run_t *r, uint32_t sector, uint32_t last)
{
    const bool erase = r->f->erase(r->f, 0u) == HAL_OK && r->f->erase(r->f, 1u) == HAL_OK &&
                       r->f->erase(r->f, last) == HAL_OK;
    check(r, "erase() leaves every byte of its sector PORT_FLASH_ERASED",
          erase && erased(r, 0u, 2u * sector) && erased(r, last * sector, (last + 1u) * sector));
}

static void writes(run_t *r, uint32_t sector, uint32_t last)
{
    bool each = true;
    for (uint32_t i = 0u; i < 4u; ++i) {
        each = each && write(r, i * RECORD_BYTES, (uint8_t)(i + 1u), RECORD_BYTES) == HAL_OK;
    }
    for (uint32_t i = 0u; i < 4u; ++i) {
        each = each && holds(r, i * RECORD_BYTES, (uint8_t)(i + 1u), RECORD_BYTES);
    }
    check(r, "read() gives what write() wrote, each write beside the others", each);

    check(r, "what was not written stays erased", erased(r, 4u * RECORD_BYTES, sector));

    const uint32_t odd = sector + 33u;
    check(r, "a write may be of one byte, and begin anywhere",
          write(r, odd, 5u, 1u) == HAL_OK && write(r, odd + 1u, 6u, 3u) == HAL_OK &&
              holds(r, odd, 5u, 1u) && holds(r, odd + 1u, 6u, 3u));

    const uint32_t across = sector - CHUNK_BYTES / 4u;
    check(r, "a write and a read may go across the end of a sector",
          r->f->erase(r->f, 1u) == HAL_OK && write(r, across, 7u, CHUNK_BYTES) == HAL_OK &&
              holds(r, across, 7u, CHUNK_BYTES));

    const uint32_t end = (last + 1u) * sector;
    check(r, "the area's last byte is one of it",
          write(r, end - RECORD_BYTES, 8u, RECORD_BYTES) == HAL_OK &&
              holds(r, end - RECORD_BYTES, 8u, RECORD_BYTES));

    check(r, "a sector's erasure leaves the others alone",
          r->f->erase(r->f, 1u) == HAL_OK && erased(r, sector, 2u * sector) &&
              holds(r, 0u, 1u, RECORD_BYTES) && holds(r, across, 7u, CHUNK_BYTES / 4u) &&
              holds(r, end - RECORD_BYTES, 8u, RECORD_BYTES));
}

static void refusals(run_t *r, uint32_t sector, uint32_t last)
{
    port_flash_t *f = r->f;
    const uint32_t end = (last + 1u) * sector;
    fill(9u);
    check(r, "a read or a write of nothing, past the end or without a buffer is refused",
          f->read(f, 0u, s_out, 0u) == HAL_ERR_INVALID_ARG &&
              f->write(f, 0u, s_in, 0u) == HAL_ERR_INVALID_ARG &&
              f->read(f, end, s_out, 1u) == HAL_ERR_INVALID_ARG &&
              f->write(f, end, s_in, 1u) == HAL_ERR_INVALID_ARG &&
              f->read(f, end - 1u, s_out, 2u) == HAL_ERR_INVALID_ARG &&
              f->write(f, end - 1u, s_in, 2u) == HAL_ERR_INVALID_ARG &&
              f->read(f, 0u, NULL, 1u) == HAL_ERR_INVALID_ARG &&
              f->write(f, 0u, NULL, 1u) == HAL_ERR_INVALID_ARG);
    check(r, "erase() refuses a sector that there is not",
          f->erase(f, last + 1u) == HAL_ERR_INVALID_ARG);
}

unsigned port_flash_contract_run(port_flash_t *f, contract_report_fn report, void *report_ctx)
{
    run_t r = {.f = f, .report = report, .report_ctx = report_ctx, .failures = 0u};
    const bool room = f->sector_count >= 3u && f->sector_bytes >= 2u * CHUNK_BYTES;
    check(&r, "the area says how large it is, three sectors or more", room);
    if (!room) {
        return r.failures;
    }
    const uint32_t last = f->sector_count - 1u;
    erasures(&r, f->sector_bytes, last);
    writes(&r, f->sector_bytes, last);
    refusals(&r, f->sector_bytes, last);
    return r.failures;
}
