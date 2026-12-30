// SPDX-License-Identifier: Apache-2.0
//
// core/history/history.c: when a record is due and what goes into it, and what is read back
// (docs/adr/0062-the-history-of-the-readings.md).

#include "history/history.h"

#include <math.h>
#include <string.h>

#include "adp_flash_host.h"
#include "hac_test.h"

#define SECTORS 64u
#define WALL_MS 1790000000000u  // some time in 2026, at now_ms() = 0
#define MINUTE_MS 60000u

static uint8_t g_bytes[SECTORS * ADP_FLASH_HOST_SECTOR_BYTES];
static adp_flash_host_t g_flash;
static history_t g_history;
static air_sample_t g_air;

static void start(void)
{
    memset(g_bytes, PORT_FLASH_ERASED, sizeof(g_bytes));
    adp_flash_host_init(&g_flash, g_bytes, SECTORS);
    history_init(&g_history, adp_flash_host_port(&g_flash));
    memset(&g_air, 0, sizeof(g_air));
}

static void measure(quantity_t quantity, float value, uint64_t at_ms)
{
    g_air.by_quantity[quantity] = measurement_ok(value, at_ms, 1u);
}

static void measure_all(uint64_t at_ms)
{
    measure(QUANTITY_TEMPERATURE, 23.46f, at_ms);
    measure(QUANTITY_HUMIDITY, 45.67f, at_ms);
    measure(QUANTITY_PRESSURE, 1012.84f, at_ms);
    measure(QUANTITY_CO2, 738.0f, at_ms);
    measure(QUANTITY_IAQ, 51.3f, at_ms);
}

static history_outcome_t step(uint64_t now_ms)
{
    return history_step(&g_history, &g_air, now_ms, WALL_MS + now_ms);
}

static const history_series_t *read(quantity_t quantity, uint64_t now_ms, uint32_t period_s)
{
    const uint32_t now_s = (uint32_t)((WALL_MS + now_ms) / 1000u);
    return history_read(&g_history, quantity, (history_until_t){now_s, now_s}, period_s, 60u);
}

// The only value that the hour before `now_ms` has of `quantity`, in its own unit.
static float only_value(quantity_t quantity, uint64_t now_ms)
{
    const history_series_t *s = read(quantity, now_ms, 3600u);
    return (s->count == 1u) ? history_value(quantity, (float)s->low) : NAN;
}

static void a_record_has_every_number_of_the_home_screen(void)
{
    start();
    measure_all(1000u);
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_RECORDED);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_TEMPERATURE, 2000u), 23.46f, 0.001f);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_HUMIDITY, 2000u), 45.67f, 0.001f);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_PRESSURE, 2000u), 1012.8f, 0.01f);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_CO2, 2000u), 738.0f, 0.0f);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_IAQ, 2000u), 51.3f, 0.001f);
    HAC_CHECK(history_has(QUANTITY_CO2) && !history_has(QUANTITY_GAS_RESISTANCE));
    HAC_CHECK_EQ_U64(read(QUANTITY_GAS_RESISTANCE, 2000u, 3600u)->count, 0u);
}

static void one_a_minute_and_only_of_something_new(void)
{
    start();
    measure_all(1000u);
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_RECORDED);
    measure(QUANTITY_CO2, 740.0f, 6000u);
    HAC_CHECK_EQ_INT(step(6000u), HISTORY_NOT_DUE);
    HAC_CHECK_EQ_INT(step(1000u + MINUTE_MS - 1u), HISTORY_NOT_DUE);
    HAC_CHECK_EQ_INT(step(1000u + MINUTE_MS), HISTORY_RECORDED);
    // Nothing measured since: a battery's wake for something else.
    HAC_CHECK_EQ_INT(step(10u * MINUTE_MS), HISTORY_NOT_DUE);
    measure(QUANTITY_TEMPERATURE, 23.5f, 10u * MINUTE_MS);
    HAC_CHECK_EQ_INT(step(10u * MINUTE_MS), HISTORY_RECORDED);
    HAC_CHECK_EQ_U64(g_history.records, 3u);
}

static void only_what_can_be_believed_goes_in(void)
{
    start();
    measure_all(1000u);
    g_air.temperature_c.status = VAL_STALE;
    g_air.humidity_rh.status = VAL_WARMUP;
    g_air.pressure_hpa.status = VAL_ERROR;
    g_air.iaq.status = VAL_UNAVAILABLE;
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_RECORDED);
    HAC_CHECK_EQ_U64(read(QUANTITY_TEMPERATURE, 2000u, 3600u)->count, 0u);
    HAC_CHECK_EQ_U64(read(QUANTITY_HUMIDITY, 2000u, 3600u)->count, 0u);
    HAC_CHECK_EQ_U64(read(QUANTITY_PRESSURE, 2000u, 3600u)->count, 0u);
    HAC_CHECK_EQ_U64(read(QUANTITY_IAQ, 2000u, 3600u)->count, 0u);
    HAC_CHECK_EQ_U64(read(QUANTITY_CO2, 2000u, 3600u)->count, 1u);

    // Nothing at all of it: no record.
    g_air.co2_ppm.status = VAL_ERROR;
    HAC_CHECK_EQ_INT(step(10u * MINUTE_MS), HISTORY_NOT_DUE);
}

static void a_value_too_large_is_the_largest(void)
{
    start();
    measure(QUANTITY_CO2, 40000.0f, 1000u);
    measure(QUANTITY_TEMPERATURE, -400.0f, 1000u);
    measure(QUANTITY_IAQ, NAN, 1000u);
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_RECORDED);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_CO2, 2000u), 32767.0f, 0.0f);
    HAC_CHECK_EQ_F32(only_value(QUANTITY_TEMPERATURE, 2000u), -327.67f, 0.001f);
    HAC_CHECK_EQ_U64(read(QUANTITY_IAQ, 2000u, 3600u)->count, 0u);
}

static void without_a_wall_clock_nothing_is_kept_or_read(void)
{
    start();
    measure_all(1000u);
    HAC_CHECK_EQ_INT(history_step(&g_history, &g_air, 1000u, 0u), HISTORY_NOT_DUE);
    HAC_CHECK_EQ_U64(
        history_read(&g_history, QUANTITY_CO2, (history_until_t){0u, 0u}, 3600u, 60u)->count, 0u);
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_RECORDED);  // the clock is set
}

// Measured on a clock that began at 0 again; what was before the restart is there.
static void a_restart_goes_on(void)
{
    start();
    measure_all(500u * MINUTE_MS);
    HAC_CHECK_EQ_INT(step(500u * MINUTE_MS), HISTORY_RECORDED);
    history_init(&g_history, adp_flash_host_port(&g_flash));
    measure_all(1000u);
    HAC_CHECK_EQ_INT(history_step(&g_history, &g_air, 1000u, WALL_MS + 505u * MINUTE_MS),
                     HISTORY_RECORDED);
    HAC_CHECK_EQ_U64(read(QUANTITY_CO2, 506u * MINUTE_MS, 3600u)->count, 2u);
}

// A record a minute of a day, and of it the hour that ended so many hours ago: whatever came after
// it has been read past, and is not in it.
static void a_stretch_that_is_past_has_its_own_records(void)
{
    start();
    HAC_CHECK_EQ_U64(history_oldest_s(&g_history), 0u);
    const uint32_t from_s = (uint32_t)(WALL_MS / 1000u) + 1u;
    for (uint32_t minute = 0u; minute < 24u * 60u; ++minute) {
        const uint64_t at_ms = 1000u + minute * MINUTE_MS;
        measure(QUANTITY_CO2, 400.0f + (float)minute, at_ms);
        HAC_CHECK_EQ_INT(step(at_ms), HISTORY_RECORDED);
    }
    HAC_CHECK_EQ_U64(history_oldest_s(&g_history), from_s);
    const uint32_t now_s = from_s + (24u * 60u - 1u) * 60u;
    for (uint32_t hours = 0u; hours < 23u; ++hours) {
        const history_until_t until = {now_s - hours * 3600u, now_s};
        const history_series_t *s = history_read(&g_history, QUANTITY_CO2, until, 3600u, 60u);
        HAC_CHECK_EQ_U64(s->count, 61u);  // both ends are in it
        HAC_CHECK_EQ_INT(s->high, (int)(400u + 24u * 60u - 1u - hours * 60u));
        HAC_CHECK_EQ_INT(s->low, s->high - 60);
    }
    const history_until_t before = {from_s - 100u, now_s};
    HAC_CHECK_EQ_U64(history_read(&g_history, QUANTITY_CO2, before, 3600u, 60u)->count, 0u);
    // The clock was set back while somebody looked at it: nothing, and no read of all there is.
    const history_until_t ahead = {now_s, now_s - 1u};
    HAC_CHECK_EQ_U64(history_read(&g_history, QUANTITY_CO2, ahead, 3600u, 60u)->count, 0u);
}

// The pace, what is new and the end of the log go through it, and the flash is not looked over.
static void a_deep_sleep_goes_on(void)
{
    start();
    measure_all(1000u);
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_RECORDED);
    history_kept_t kept;
    history_keep(&g_history, &kept);
    history_init(&g_history, adp_flash_host_port(&g_flash));
    history_resume(&g_history, &kept);
    HAC_CHECK(g_history.log.end.open);
    HAC_CHECK_EQ_INT(step(5u * MINUTE_MS), HISTORY_NOT_DUE);
    measure(QUANTITY_CO2, 800.0f, 5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(step(1000u + MINUTE_MS - 1u), HISTORY_NOT_DUE);
    HAC_CHECK_EQ_INT(step(5u * MINUTE_MS), HISTORY_RECORDED);
    HAC_CHECK_EQ_U64(read(QUANTITY_CO2, 6u * MINUTE_MS, 3600u)->count, 2u);
}

static hal_status_t broken_write(port_flash_t *self, uint32_t offset, const void *data, size_t size)
{
    (void)self;
    (void)offset;
    (void)data;
    (void)size;
    return HAL_ERR_IO;
}

static void a_flash_that_fails_is_tried_again_a_minute_later(void)
{
    start();
    port_flash_t broken = *adp_flash_host_port(&g_flash);
    broken.write = broken_write;
    history_init(&g_history, &broken);
    measure_all(1000u);
    HAC_CHECK_EQ_INT(step(1000u), HISTORY_FAILED);
    HAC_CHECK_EQ_INT(g_history.status, HAL_ERR_IO);
    HAC_CHECK_EQ_INT(step(2000u), HISTORY_NOT_DUE);
    broken.write = adp_flash_host_port(&g_flash)->write;
    HAC_CHECK_EQ_INT(step(1000u + MINUTE_MS), HISTORY_RECORDED);  // of the same reading
    HAC_CHECK_EQ_INT(g_history.status, HAL_OK);
    HAC_CHECK_EQ_U64(g_history.records, 1u);
}

// A week and two hours of minutes: the week's own, and the hour's.
static void a_week_is_read_whole(void)
{
    start();
    const uint32_t minutes = 7u * 1440u + 120u;
    for (uint32_t m = 0u; m < minutes; ++m) {
        measure(QUANTITY_CO2, 400.0f + (float)m / 10.0f, m * MINUTE_MS);
        (void)step(m * (uint64_t)MINUTE_MS);
    }
    const uint64_t now_ms = (minutes - 1u) * (uint64_t)MINUTE_MS;
    const history_series_t *week = read(QUANTITY_CO2, now_ms, 7u * 86400u);
    HAC_CHECK_EQ_U64(week->count, 7u * 1440u + 1u);
    HAC_CHECK_EQ_INT(week->low, 412);  // of the 120th minute
    const history_series_t *hour = read(QUANTITY_CO2, now_ms, 3600u);
    HAC_CHECK_EQ_U64(hour->count, 61u);
    HAC_CHECK(hour->column[0].any);
    HAC_CHECK_EQ_INT(g_history.status, HAL_OK);
}

int main(void)
{
    HAC_RUN(a_record_has_every_number_of_the_home_screen);
    HAC_RUN(one_a_minute_and_only_of_something_new);
    HAC_RUN(only_what_can_be_believed_goes_in);
    HAC_RUN(a_value_too_large_is_the_largest);
    HAC_RUN(without_a_wall_clock_nothing_is_kept_or_read);
    HAC_RUN(a_restart_goes_on);
    HAC_RUN(a_stretch_that_is_past_has_its_own_records);
    HAC_RUN(a_deep_sleep_goes_on);
    HAC_RUN(a_flash_that_fails_is_tried_again_a_minute_later);
    HAC_RUN(a_week_is_read_whole);
    return hac_test_summary();
}
