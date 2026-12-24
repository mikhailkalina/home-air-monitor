// SPDX-License-Identifier: Apache-2.0
//
// On-target runner for port_storage_contract.c: the same body the host runner
// (tests/contract/test_port_storage_contract.c) runs against adp_storage_host,
// here against adp_storage -- the board's own NVS partition and its RTC slow
// memory. Built into the test app with
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build
//
// The power is not cut in one boot, so that check says it was not exercised. The
// suite's keys stay in the partition, a byte each, and the next run writes them
// again.

#include "unity.h"

#include "adp_storage.h"
#include "contract_print.h"
#include "port_storage_contract.h"

static void report(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
}

TEST_CASE("adp_storage satisfies the port_storage contract", "[contract][port_storage]")
{
    static adp_storage_t storage;
    adp_storage_init(&storage);
    const port_storage_contract_env_t env = {.power_cut = NULL, .ctx = NULL};
    contract_print_ctx_t ctx = {.port = "port_storage",
                                .implementation = "adp_storage+NVS+RTC memory"};
    TEST_ASSERT_EQUAL_UINT(
        0u, port_storage_contract_run(adp_storage_port(&storage), &env, report, &ctx));
}
