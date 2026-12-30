// SPDX-License-Identifier: Apache-2.0
//
// Host runner for port_flash_contract.c, the shared body, against adp_flash_host, then against
// deliberately broken wrappers over it, each of which the suite must catch. And what the adapter
// alone promises: a write over bytes that are not erased is counted, and an area of no sectors
// answers nothing.

#include "port_flash_contract.h"

#include <stdio.h>
#include <string.h>

#include "adp_flash_host.h"
#include "contract_print.h"
#include "hac_test.h"

#define SECTORS 4u

static uint8_t g_bytes[SECTORS * ADP_FLASH_HOST_SECTOR_BYTES];
static adp_flash_host_t g_flash;

// As the suite finds an area: what somebody else left in it.
static port_flash_t *used_flash(void)
{
    memset(g_bytes, 0x5A, sizeof(g_bytes));
    adp_flash_host_init(&g_flash, g_bytes, SECTORS);
    return adp_flash_host_port(&g_flash);
}

static void report_to_hac_test(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
    hac_test_check(ok, check, __FILE__, __LINE__);
}

static void the_hosts_flash_satisfies_the_contract(void)
{
    contract_print_ctx_t ctx = {.port = "port_flash", .implementation = "adp_flash_host"};
    HAC_CHECK_EQ_INT((int)port_flash_contract_run(used_flash(), report_to_hac_test, &ctx), 0);
    HAC_CHECK_EQ_INT((int)g_flash.overwrites, 0);  // nor does the suite ask for what no flash does
}

// --- broken wrappers ------------------------------------------------------------------

typedef enum {
    MUTANT_ERASE_DOES_NOTHING,
    MUTANT_ERASE_TAKES_ALL,
    MUTANT_WRITES_WHOLE_WORDS,
    MUTANT_WRITE_IS_LOST,
    MUTANT_WRITE_ENDS_AT_THE_SECTOR,
    MUTANT_LAST_BYTE_MISSING,
    MUTANT_PAST_THE_END_TAKEN,
    MUTANT_ANY_SECTOR_TAKEN,
    MUTANT_NO_SIZE,
} mutant_kind_t;

typedef struct {
    port_flash_t port;
    port_flash_t *inner;
    mutant_kind_t kind;
    unsigned writes;
} mutant_t;

static hal_status_t mutant_read(port_flash_t *self, uint32_t offset, void *data, size_t size)
{
    mutant_t *m = self->impl;
    const hal_status_t st = m->inner->read(m->inner, offset, data, size);
    return (m->kind == MUTANT_PAST_THE_END_TAKEN && st == HAL_ERR_INVALID_ARG) ? HAL_OK : st;
}

static hal_status_t mutant_write(port_flash_t *self, uint32_t offset, const void *data, size_t size)
{
    mutant_t *m = self->impl;
    const uint32_t sector = m->inner->sector_bytes;
    m->writes++;
    switch (m->kind) {
        case MUTANT_WRITES_WHOLE_WORDS:
            offset &= ~3u;
            break;
        case MUTANT_WRITE_IS_LOST:
            if (m->writes == 2u) {
                return HAL_OK;
            }
            break;
        case MUTANT_WRITE_ENDS_AT_THE_SECTOR:
            if (offset < sector && offset + size > sector) {
                size = sector - offset;
            }
            break;
        case MUTANT_LAST_BYTE_MISSING:
            if (offset + size == sector * m->inner->sector_count) {
                return HAL_ERR_INVALID_ARG;
            }
            break;
        default:
            break;
    }
    return m->inner->write(m->inner, offset, data, size);
}

static hal_status_t mutant_erase(port_flash_t *self, uint32_t sector)
{
    mutant_t *m = self->impl;
    switch (m->kind) {
        case MUTANT_ERASE_DOES_NOTHING:
            return HAL_OK;
        case MUTANT_ERASE_TAKES_ALL:
            adp_flash_host_erase_all(&g_flash);
            break;
        case MUTANT_ANY_SECTOR_TAKEN:
            if (sector >= m->inner->sector_count) {
                return HAL_OK;
            }
            break;
        default:
            break;
    }
    return m->inner->erase(m->inner, sector);
}

typedef struct {
    const char *must_fail;
    bool failed;
} mutant_watch_t;

static void watch_report(void *ctx, const char *check, bool ok)
{
    mutant_watch_t *w = ctx;
    if (!ok && strcmp(check, w->must_fail) == 0) {
        w->failed = true;
    }
}

static void the_suite_catches_each_broken_wrapper(void)
{
    static const struct {
        mutant_kind_t kind;
        const char *name;
        const char *must_fail;
    } cases[] = {
        {MUTANT_ERASE_DOES_NOTHING, "erase_does_nothing",
         "erase() leaves every byte of its sector PORT_FLASH_ERASED"},
        {MUTANT_ERASE_TAKES_ALL, "erase_takes_all", "a sector's erasure leaves the others alone"},
        {MUTANT_WRITES_WHOLE_WORDS, "writes_whole_words",
         "a write may be of one byte, and begin anywhere"},
        {MUTANT_WRITE_IS_LOST, "write_is_lost",
         "read() gives what write() wrote, each write beside the others"},
        {MUTANT_WRITE_ENDS_AT_THE_SECTOR, "write_ends_at_the_sector",
         "a write and a read may go across the end of a sector"},
        {MUTANT_LAST_BYTE_MISSING, "last_byte_missing", "the area's last byte is one of it"},
        {MUTANT_PAST_THE_END_TAKEN, "past_the_end_taken",
         "a read or a write of nothing, past the end or without a buffer is refused"},
        {MUTANT_ANY_SECTOR_TAKEN, "any_sector_taken", "erase() refuses a sector that there is not"},
        {MUTANT_NO_SIZE, "no_size", "the area says how large it is, three sectors or more"},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        mutant_t m = {.inner = used_flash(), .kind = cases[i].kind};
        m.port = *m.inner;
        m.port.sector_count = (m.kind == MUTANT_NO_SIZE) ? 0u : m.inner->sector_count;
        m.port.read = mutant_read;
        m.port.write = mutant_write;
        m.port.erase = mutant_erase;
        m.port.impl = &m;
        mutant_watch_t w = {.must_fail = cases[i].must_fail, .failed = false};
        const unsigned failures = port_flash_contract_run(&m.port, watch_report, &w);
        printf("contract port_flash mutant %s: %u checks failed, \"%s\" %s\n", cases[i].name,
               failures, cases[i].must_fail, w.failed ? "caught" : "NOT CAUGHT");
        hac_test_check(failures > 0u && w.failed, "the suite catches the mutant", cases[i].name,
                       __LINE__);
    }
}

// --- the adapter's own ------------------------------------------------------------------

static void a_write_over_another_keeps_the_bits_of_both_and_is_counted(void)
{
    port_flash_t *f = used_flash();
    const uint8_t first = 0xF0u;
    const uint8_t second = 0x3Cu;
    uint8_t back = 0u;
    adp_flash_host_erase_all(&g_flash);
    HAC_CHECK_EQ_INT(f->write(f, 7u, &first, 1u), HAL_OK);
    HAC_CHECK_EQ_INT((int)g_flash.overwrites, 0);
    HAC_CHECK_EQ_INT(f->write(f, 7u, &second, 1u), HAL_OK);
    HAC_CHECK_EQ_INT((int)g_flash.overwrites, 1);
    HAC_CHECK_EQ_INT(f->read(f, 7u, &back, 1u), HAL_OK);
    HAC_CHECK_EQ_INT(back, 0x30);
}

static void an_area_of_no_sectors_answers_nothing(void)
{
    adp_flash_host_init(&g_flash, g_bytes, 0u);
    port_flash_t *f = adp_flash_host_port(&g_flash);
    uint8_t byte = 0u;
    HAC_CHECK_EQ_INT(f->read(f, 0u, &byte, 1u), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(f->write(f, 0u, &byte, 1u), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(f->erase(f, 0u), HAL_ERR_NOT_FOUND);
}

int main(void)
{
    HAC_RUN(the_hosts_flash_satisfies_the_contract);
    HAC_RUN(the_suite_catches_each_broken_wrapper);
    HAC_RUN(a_write_over_another_keeps_the_bits_of_both_and_is_counted);
    HAC_RUN(an_area_of_no_sectors_answers_nothing);
    return hac_test_summary();
}
