// SPDX-License-Identifier: Apache-2.0
//
// platform/host/host_args.h: a number is taken whole or refused, and what is
// refused changes nothing. tests/cli/bad_numbers.cmake has the programs that
// ask.

#include "host_args.h"

#include <stddef.h>

#include "hac_test.h"

static void whole_seconds_and_nothing_else(void)
{
    uint32_t v = 7u;
    HAC_CHECK(host_arg_u32("0", &v) && v == 0u);
    HAC_CHECK(host_arg_u32("600", &v) && v == 600u);
    HAC_CHECK(host_arg_u32("4294967295", &v) && v == UINT32_MAX);

    const char *const refused[] = {
        "",    "abc", "6o0", "600s", "-1",         "+1",
        " 60", "60 ", "1.5", "0x10", "4294967296", "99999999999999999999999",
    };
    for (size_t i = 0u; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        v = 7u;
        HAC_CHECK(!host_arg_u32(refused[i], &v));
        HAC_CHECK_EQ_U64(v, 7u);
    }
}

static void a_positive_number_and_nothing_else(void)
{
    double v = 7.0;
    HAC_CHECK(host_arg_positive("60", &v) && v == 60.0);
    HAC_CHECK(host_arg_positive("0.5", &v) && v == 0.5);
    HAC_CHECK(host_arg_positive("1e3", &v) && v == 1000.0);

    const char *const refused[] = {"", "abc", "2x", "1,5", "0", "-1", "inf", "nan", "1e999"};
    for (size_t i = 0u; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        v = 7.0;
        HAC_CHECK(!host_arg_positive(refused[i], &v));
        HAC_CHECK(v == 7.0);
    }
}

int main(void)
{
    HAC_RUN(whole_seconds_and_nothing_else);
    HAC_RUN(a_positive_number_and_nothing_else);
    return hac_test_summary();
}
