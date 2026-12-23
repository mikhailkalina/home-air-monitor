// SPDX-License-Identifier: Apache-2.0
//
// hal_status_t carries one invariant that every adapter relies on when it maps
// esp_err_t, errno or a driver-specific code onto it.

#include <stddef.h>
#include <string.h>

#include "hac_test.h"
#include "hal_status.h"

static void ok_is_zero_and_every_error_is_not(void)
{
    HAC_CHECK_EQ_INT(HAL_OK, 0);

    const hal_status_t errors[] = {
        HAL_ERR_TIMEOUT, HAL_ERR_IO,          HAL_ERR_NOT_FOUND, HAL_ERR_INVALID_ARG,
        HAL_ERR_NO_MEM,  HAL_ERR_UNSUPPORTED, HAL_ERR_BUSY,      HAL_ERR_NOT_READY,
    };

    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        HAC_CHECK(errors[i] != HAL_OK);
    }
}

// What a log is searched for: a word for every status, no two alike.
static void every_status_has_a_name_of_its_own(void)
{
    const hal_status_t all[] = {
        HAL_OK,         HAL_ERR_TIMEOUT,     HAL_ERR_IO,   HAL_ERR_NOT_FOUND, HAL_ERR_INVALID_ARG,
        HAL_ERR_NO_MEM, HAL_ERR_UNSUPPORTED, HAL_ERR_BUSY, HAL_ERR_NOT_READY,
    };
    for (size_t i = 0u; i < sizeof(all) / sizeof(all[0]); ++i) {
        HAC_CHECK(strcmp(hal_status_name(all[i]), "?") != 0);
        for (size_t k = 0u; k < i; ++k) {
            HAC_CHECK(strcmp(hal_status_name(all[i]), hal_status_name(all[k])) != 0);
        }
    }
    HAC_CHECK(strcmp(hal_status_name(HAL_OK), "ok") == 0);
    HAC_CHECK(strcmp(hal_status_name(HAL_ERR_NOT_FOUND), "not_found") == 0);
    HAC_CHECK(strcmp(hal_status_name((hal_status_t)99), "?") == 0);
}

int main(void)
{
    HAC_RUN(ok_is_zero_and_every_error_is_not);
    HAC_RUN(every_status_has_a_name_of_its_own);
    return hac_test_summary();
}
