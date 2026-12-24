// SPDX-License-Identifier: Apache-2.0
//
// Host runner for port_storage_contract.c, the shared body, against
// adp_storage_host -- in memory, and over a file that a power cut makes it read
// again -- then against deliberately broken wrappers over it, each of which the
// suite must catch. And what the adapter alone promises: a file that is not its
// own is left as it is.

#include "port_storage_contract.h"

#include <stdio.h>
#include <string.h>

#include "adp_storage_host.h"
#include "contract_print.h"
#include "hac_test.h"

#define FILE_PATH HAC_TEST_TMP_DIR "/storage_contract.bin"

static adp_storage_host_t g_storage;

static void report_to_hac_test(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
    hac_test_check(ok, check, __FILE__, __LINE__);
}

// The process ends and another one starts, on the same file.
static void start_again(void *ctx)
{
    (void)ctx;
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, FILE_PATH), HAL_OK);
}

static void a_file_satisfies_the_contract(void)
{
    (void)remove(FILE_PATH);
    start_again(NULL);
    const port_storage_contract_env_t env = {.power_cut = start_again, .ctx = NULL};
    contract_print_ctx_t ctx = {.port = "port_storage", .implementation = "adp_storage_host(file)"};
    HAC_CHECK_EQ_INT((int)port_storage_contract_run(adp_storage_host_port(&g_storage), &env,
                                                    report_to_hac_test, &ctx),
                     0);
}

// The simulated board's power, without the process ending.
static void lose_the_retained_block(void *ctx)
{
    (void)ctx;
    adp_storage_host_lose_retained(&g_storage);
}

static void memory_alone_satisfies_the_contract(void)
{
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    const port_storage_contract_env_t env = {.power_cut = lose_the_retained_block, .ctx = NULL};
    contract_print_ctx_t ctx = {.port = "port_storage",
                                .implementation = "adp_storage_host(memory)"};
    HAC_CHECK_EQ_INT((int)port_storage_contract_run(adp_storage_host_port(&g_storage), &env,
                                                    report_to_hac_test, &ctx),
                     0);
}

// --- broken wrappers ------------------------------------------------------------------

typedef enum {
    MUTANT_SET_IS_LOST,
    MUTANT_ANY_SIZE_FOUND,
    MUTANT_ONE_VALUE_FOR_ALL_KEYS,
    MUTANT_SHORT_VALUES_ONLY,
    MUTANT_EMPTY_VALUE_TAKEN,
    MUTANT_ANY_KEY_TAKEN,
    MUTANT_LONGEST_KEY_REFUSED,
    MUTANT_BLOCK_STUCK,
    MUTANT_ANY_BLOCK_FOUND,
    MUTANT_REFUSED_BLOCK_TAKEN,
    MUTANT_SHORT_BLOCKS_ONLY,
    MUTANT_BLOCK_IS_A_VALUE,
    MUTANT_BLOCK_OUTLIVES_THE_POWER,
} mutant_kind_t;

typedef struct {
    port_storage_t port;
    port_storage_t *inner;
    mutant_kind_t kind;
    unsigned sets;
    uint8_t block[PORT_STORAGE_RETAINED_MAX_BYTES];
    size_t block_size;
} mutant_t;

static hal_status_t mutant_kv_get(port_storage_t *self, const char *key, void *data, size_t size)
{
    mutant_t *m = (mutant_t *)self->impl;
    if (m->kind == MUTANT_ONE_VALUE_FOR_ALL_KEYS && port_storage_key_ok(key) &&
        strcmp(key, "ct_never") != 0) {
        key = "ct_a";
    }
    if (m->kind == MUTANT_ANY_KEY_TAKEN && !port_storage_key_ok(key)) {
        return HAL_ERR_NOT_FOUND;
    }
    const hal_status_t st = m->inner->kv_get(m->inner, key, data, size);
    return (m->kind == MUTANT_ANY_SIZE_FOUND && st == HAL_ERR_NOT_FOUND &&
            strcmp(key, "ct_never") != 0)
               ? HAL_OK
               : st;
}

static hal_status_t mutant_kv_set(port_storage_t *self, const char *key, const void *data,
                                  size_t size)
{
    mutant_t *m = (mutant_t *)self->impl;
    m->sets++;
    switch (m->kind) {
        case MUTANT_SET_IS_LOST:
            if (m->sets == 2u) {
                return HAL_OK;
            }
            break;
        case MUTANT_ONE_VALUE_FOR_ALL_KEYS:
            if (port_storage_key_ok(key)) {
                key = "ct_a";
            }
            break;
        case MUTANT_SHORT_VALUES_ONLY:
            if (size == PORT_STORAGE_VALUE_MAX_BYTES) {
                return HAL_ERR_NO_MEM;
            }
            break;
        case MUTANT_EMPTY_VALUE_TAKEN:
            if (size == 0u) {
                return HAL_OK;
            }
            break;
        case MUTANT_ANY_KEY_TAKEN:
            if (!port_storage_key_ok(key)) {
                return HAL_OK;
            }
            break;
        case MUTANT_LONGEST_KEY_REFUSED:
            if (key != NULL && strlen(key) == PORT_STORAGE_KEY_MAX) {
                return HAL_ERR_INVALID_ARG;
            }
            break;
        default:
            break;
    }
    return m->inner->kv_set(m->inner, key, data, size);
}

static hal_status_t mutant_retained_get(port_storage_t *self, void *data, size_t size)
{
    mutant_t *m = (mutant_t *)self->impl;
    const hal_status_t st = m->inner->retained_get(m->inner, data, size);
    if (m->kind == MUTANT_ANY_BLOCK_FOUND && st == HAL_ERR_NOT_FOUND) {
        return HAL_OK;
    }
    if (m->kind == MUTANT_BLOCK_OUTLIVES_THE_POWER && m->block_size == size) {
        memcpy(data, m->block, size);
        return HAL_OK;
    }
    return st;
}

static hal_status_t mutant_retained_set(port_storage_t *self, const void *data, size_t size)
{
    mutant_t *m = (mutant_t *)self->impl;
    m->sets++;
    switch (m->kind) {
        case MUTANT_BLOCK_STUCK:
            if (m->block_size != 0u) {
                return HAL_OK;
            }
            m->block_size = size;
            break;
        case MUTANT_REFUSED_BLOCK_TAKEN:
            if (size == 0u) {
                adp_storage_host_lose_retained(&g_storage);
            }
            break;
        case MUTANT_SHORT_BLOCKS_ONLY:
            if (size == PORT_STORAGE_RETAINED_MAX_BYTES) {
                return HAL_ERR_INVALID_ARG;
            }
            break;
        case MUTANT_BLOCK_IS_A_VALUE:
            (void)m->inner->kv_set(m->inner, "ct_b", data, 1u);
            break;
        case MUTANT_BLOCK_OUTLIVES_THE_POWER:
            if (port_storage_retained_size_ok(size)) {
                memcpy(m->block, data, size);
                m->block_size = size;
            }
            break;
        default:
            break;
    }
    return m->inner->retained_set(m->inner, data, size);
}

typedef struct {
    const char *must_fail;
    bool failed;
} mutant_watch_t;

static void watch_report(void *ctx, const char *check, bool ok)
{
    mutant_watch_t *w = (mutant_watch_t *)ctx;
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
        {MUTANT_SET_IS_LOST, "set_is_lost", "kv_get() gives what kv_set() last set"},
        {MUTANT_ANY_SIZE_FOUND, "any_size_found",
         "a value of another size is none: HAL_ERR_NOT_FOUND"},
        {MUTANT_ONE_VALUE_FOR_ALL_KEYS, "one_value_for_all_keys",
         "one key's value leaves another's alone"},
        {MUTANT_SHORT_VALUES_ONLY, "short_values_only",
         "a value may be from 1 byte to PORT_STORAGE_VALUE_MAX_BYTES, and is replaced whole"},
        {MUTANT_EMPTY_VALUE_TAKEN, "empty_value_taken",
         "a size that cannot be is HAL_ERR_INVALID_ARG, and the value stays"},
        {MUTANT_ANY_KEY_TAKEN, "any_key_taken",
         "a key too long, empty or of other characters is HAL_ERR_INVALID_ARG"},
        {MUTANT_LONGEST_KEY_REFUSED, "longest_key_refused",
         "a key may have PORT_STORAGE_KEY_MAX characters"},
        {MUTANT_BLOCK_STUCK, "block_stuck", "retained_get() gives what retained_set() last set"},
        {MUTANT_ANY_BLOCK_FOUND, "any_block_found",
         "a retained block of another size is none: HAL_ERR_NOT_FOUND"},
        {MUTANT_REFUSED_BLOCK_TAKEN, "refused_block_taken",
         "a retained block's size that cannot be is HAL_ERR_INVALID_ARG, and the block stays"},
        {MUTANT_SHORT_BLOCKS_ONLY, "short_blocks_only",
         "a retained block may have PORT_STORAGE_RETAINED_MAX_BYTES"},
        {MUTANT_BLOCK_IS_A_VALUE, "block_is_a_value",
         "the retained block and the values by key leave each other alone"},
        {MUTANT_BLOCK_OUTLIVES_THE_POWER, "block_outlives_the_power",
         "a power cut leaves the values by key, and no retained block"},
    };
    static mutant_t m;
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
        memset(&m, 0, sizeof(m));
        m.inner = adp_storage_host_port(&g_storage);
        m.kind = cases[i].kind;
        m.port.kv_get = mutant_kv_get;
        m.port.kv_set = mutant_kv_set;
        m.port.retained_get = mutant_retained_get;
        m.port.retained_set = mutant_retained_set;
        m.port.impl = &m;
        const port_storage_contract_env_t env = {.power_cut = lose_the_retained_block, .ctx = NULL};
        mutant_watch_t w = {.must_fail = cases[i].must_fail, .failed = false};
        const unsigned failures = port_storage_contract_run(&m.port, &env, watch_report, &w);
        printf("contract port_storage mutant %s: %u checks failed, \"%s\" %s\n", cases[i].name,
               failures, cases[i].must_fail, w.failed ? "caught" : "NOT CAUGHT");
        hac_test_check(failures > 0u && w.failed, "the suite catches the mutant", cases[i].name,
                       __LINE__);
    }
}

// --- the adapter's own ------------------------------------------------------------------

static void a_file_that_is_not_ours_is_left_alone(void)
{
    static const char TEXT[] = "somebody's notes\n";
    FILE *f = fopen(FILE_PATH, "wb");
    HAC_CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    (void)fputs(TEXT, f);
    (void)fclose(f);
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, FILE_PATH), HAL_ERR_IO);

    char back[sizeof(TEXT) + 1u] = {0};
    f = fopen(FILE_PATH, "rb");
    HAC_CHECK(f != NULL);
    if (f != NULL) {
        HAC_CHECK_EQ_INT((int)fread(back, 1u, sizeof(back), f), (int)strlen(TEXT));
        (void)fclose(f);
    }
    HAC_CHECK(strcmp(back, TEXT) == 0);
    (void)remove(FILE_PATH);
}

static void no_room_for_another_value_is_said(void)
{
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    port_storage_t *s = adp_storage_host_port(&g_storage);
    char key[] = "k0";
    for (unsigned i = 0u; i < ADP_STORAGE_HOST_MAX_VALUES; ++i) {
        key[1] = (char)('0' + i);
        HAC_CHECK_EQ_INT(s->kv_set(s, key, &i, sizeof(i)), HAL_OK);
    }
    HAC_CHECK_EQ_INT(s->kv_set(s, "one_more", key, sizeof(key)), HAL_ERR_NO_MEM);
    HAC_CHECK_EQ_INT(s->kv_set(s, "k0", key, sizeof(key)), HAL_OK);  // it has its place
}

int main(void)
{
    HAC_RUN(a_file_satisfies_the_contract);
    HAC_RUN(memory_alone_satisfies_the_contract);
    HAC_RUN(the_suite_catches_each_broken_wrapper);
    HAC_RUN(a_file_that_is_not_ours_is_left_alone);
    HAC_RUN(no_room_for_another_value_is_said);
    return hac_test_summary();
}
