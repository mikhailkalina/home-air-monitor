// SPDX-License-Identifier: Apache-2.0
//
// platform/host/power_profile.c: the repository's profile read whole, the supply between
// its rows, and a file that is not one refused by its line.

#include "power_profile.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hac_test.h"

#define HOUR_MS 3600000u
#define HEADER "t_offset_s,battery_percent,battery_mv,charging,status\n"

static power_profile_t g_profile;
static char g_err[256];

static void the_repositorys_profile_plays(void)
{
    HAC_CHECK(power_profile_load(&g_profile, HAC_SCENARIOS_DIR "/battery_drain.csv", g_err,
                                 sizeof(g_err)));
    const power_profile_t *p = &g_profile;
    HAC_CHECK_EQ_INT(power_profile_source(p, 0u), POWER_SOURCE_BATTERY);
    HAC_CHECK_EQ_INT(power_profile_mv(p, 0u), 4150);
    HAC_CHECK_EQ_INT(power_profile_mv(p, 3u * HOUR_MS), 4120);  // half way to 4,090 at 6 h
    HAC_CHECK_EQ_INT(power_profile_mv(p, 6u * HOUR_MS), 4090);
    // USB comes at 83 h, and stays past the last row.
    HAC_CHECK_EQ_U64(power_profile_next_usb_ms(p, 0u), 83u * HOUR_MS);
    HAC_CHECK_EQ_INT(power_profile_source(p, 83u * HOUR_MS - 1u), POWER_SOURCE_BATTERY);
    HAC_CHECK_EQ_INT(power_profile_source(p, 83u * HOUR_MS), POWER_SOURCE_USB);
    HAC_CHECK_EQ_INT(power_profile_source(p, 1000u * HOUR_MS), POWER_SOURCE_USB);
    HAC_CHECK_EQ_INT(power_profile_mv(p, 1000u * HOUR_MS), 4180);
    HAC_CHECK_EQ_U64(power_profile_next_usb_ms(p, 85u * HOUR_MS), POWER_PROFILE_NEVER);
}

static bool load(const char *text)
{
    const char *path = HAC_TEST_TMP_DIR "/test_power_profile.csv";
    FILE *f = fopen(path, "w");
    HAC_CHECK(f != NULL);
    if (f == NULL) {
        return false;
    }
    (void)fputs(text, f);
    (void)fclose(f);
    return power_profile_load(&g_profile, path, g_err, sizeof(g_err));
}

static void refused(const char *text, const char *line)
{
    HAC_CHECK(!load(text));
    hac_test_check(strstr(g_err, line) != NULL, text, __FILE__, __LINE__);
}

static void what_is_not_a_profile_is_refused_by_its_line(void)
{
    HAC_CHECK(load("# a remark\n\n" HEADER "0,50,3700,0,ok\r\n10,50,3700,1,ok\n"));
    HAC_CHECK(load(HEADER "10,50,3700,0,ok\n20,40,3600,0,ok\n"));
    HAC_CHECK_EQ_INT(power_profile_mv(&g_profile, 0u), 3700);  // before the first row, its own
    refused("", "no rows");
    refused(HEADER, "no rows");
    refused("t_offset_s,co2_ppm\n0,600\n", "line 1:");
    refused(HEADER "0,50,3700,0\n", "line 2:");
    refused(HEADER "0,50,3700,2,ok\n", "line 2:");
    refused(HEADER "0,50,0,0,ok\n", "line 2:");
    refused(HEADER "0,50,10000,0,ok\n", "line 2:");
    refused(HEADER "-1,50,3700,0,ok\n", "line 2:");
    refused(HEADER "0,50,3700,0,ok,more\n", "line 2:");
    refused(HEADER "5,50,3700,0,ok\n5,50,3700,0,ok\n", "line 3:");
    HAC_CHECK(!power_profile_load(&g_profile, HAC_TEST_TMP_DIR "/no_such_file.csv", g_err,
                                  sizeof(g_err)));
    HAC_CHECK(strstr(g_err, "cannot open") != NULL);
}

static void more_rows_than_fit_are_refused(void)
{
    static char text[32u * (POWER_PROFILE_MAX_ROWS + 2u)];
    size_t n = (size_t)snprintf(text, sizeof(text), HEADER);
    for (unsigned i = 0u; i <= POWER_PROFILE_MAX_ROWS; ++i) {
        if (i == POWER_PROFILE_MAX_ROWS) {
            HAC_CHECK(load(text));
        }
        n += (size_t)snprintf(text + n, sizeof(text) - n, "%u,50,3700,0,ok\n", i);
    }
    refused(text, "more rows than fit");
}

int main(void)
{
    HAC_RUN(the_repositorys_profile_plays);
    HAC_RUN(what_is_not_a_profile_is_refused_by_its_line);
    HAC_RUN(more_rows_than_fit_are_refused);
    return hac_test_summary();
}
