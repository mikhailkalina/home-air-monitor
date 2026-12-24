// SPDX-License-Identifier: Apache-2.0
//
// core/config/settings.c: the two settings through the storage, their limits, and what
// is taken for them when nothing valid is kept.

#include "config/settings.h"

#include <stdint.h>
#include <string.h>

#include "adp_storage_host.h"
#include "hac_test.h"

static adp_storage_host_t g_storage;

static port_storage_t *empty_storage(void)
{
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    return adp_storage_host_port(&g_storage);
}

static void check_default(const settings_t *s)
{
    HAC_CHECK_EQ_INT(s->interval_s, 300);
    HAC_CHECK(s->dynamic);
}

static void nothing_kept_is_the_default(void)
{
    const settings_t s = settings_load(empty_storage());
    check_default(&s);
    HAC_CHECK(settings_valid(&s));
}

static void what_is_saved_is_loaded(void)
{
    port_storage_t *storage = empty_storage();
    const settings_t mine = {.interval_s = 120u, .dynamic = false};
    HAC_CHECK_EQ_INT(settings_save(storage, &mine), HAL_OK);
    const settings_t s = settings_load(storage);
    HAC_CHECK_EQ_INT(s.interval_s, 120);
    HAC_CHECK(!s.dynamic);
}

static void one_minute_to_ten(void)
{
    port_storage_t *storage = empty_storage();
    const uint32_t valid[] = {60u, 300u, 600u};
    for (size_t i = 0u; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        const settings_t s = {.interval_s = valid[i], .dynamic = false};
        HAC_CHECK_EQ_INT(settings_save(storage, &s), HAL_OK);
    }
    const uint32_t invalid[] = {0u, 59u, 601u, UINT32_MAX};
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        const settings_t s = {.interval_s = invalid[i], .dynamic = true};
        HAC_CHECK_EQ_INT(settings_save(storage, &s), HAL_ERR_INVALID_ARG);
    }
    HAC_CHECK_EQ_INT(settings_load(storage).interval_s, 600);  // the last valid one stays
}

// By an older firmware, or a newer: a record of another shape, or with an interval that
// this one does not allow.
static void what_is_not_valid_is_the_default(void)
{
    port_storage_t *storage = empty_storage();
    const uint32_t too_long[2] = {3600u, 1u};
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "settings", too_long, sizeof(too_long)), HAL_OK);
    settings_t s = settings_load(storage);
    check_default(&s);
    const uint32_t three[3] = {120u, 1u, 7u};
    HAC_CHECK_EQ_INT(storage->kv_set(storage, "settings", three, sizeof(three)), HAL_OK);
    s = settings_load(storage);
    check_default(&s);
}

int main(void)
{
    HAC_RUN(nothing_kept_is_the_default);
    HAC_RUN(what_is_saved_is_loaded);
    HAC_RUN(one_minute_to_ten);
    HAC_RUN(what_is_not_valid_is_the_default);
    return hac_test_summary();
}
