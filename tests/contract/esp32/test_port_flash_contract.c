// SPDX-License-Identifier: Apache-2.0
//
// On-target runner for port_flash_contract.c: the same body the host runner
// (tests/contract/test_port_flash_contract.c) runs against adp_flash_host, here against adp_flash
// over the partition `storage`, which nothing uses (apps/firmware_esp32/partitions.csv) -- not
// over `history`, which the owner's readings are in. Built into the test app with
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build

#include "unity.h"

#include "adp_flash.h"
#include "contract_print.h"
#include "port_flash_contract.h"

static void report(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
}

TEST_CASE("adp_flash satisfies the port_flash contract", "[contract][port_flash]")
{
    static adp_flash_t flash;
    TEST_ASSERT_EQUAL_INT(HAL_OK, adp_flash_init(&flash, "storage"));
    contract_print_ctx_t ctx = {.port = "port_flash", .implementation = "adp_flash(storage)"};
    TEST_ASSERT_EQUAL_UINT(0u, port_flash_contract_run(adp_flash_port(&flash), report, &ctx));
}

TEST_CASE("a partition that there is not has no sectors", "[port_flash]")
{
    static adp_flash_t flash;
    uint8_t byte = 0u;
    TEST_ASSERT_EQUAL_INT(HAL_ERR_NOT_FOUND, adp_flash_init(&flash, "no_such_label"));
    port_flash_t *port = adp_flash_port(&flash);
    TEST_ASSERT_EQUAL_UINT32(0u, port->sector_count);
    TEST_ASSERT_EQUAL_INT(HAL_ERR_NOT_FOUND, port->read(port, 0u, &byte, 1u));
    TEST_ASSERT_EQUAL_INT(HAL_ERR_NOT_FOUND, port->write(port, 0u, &byte, 1u));
    TEST_ASSERT_EQUAL_INT(HAL_ERR_NOT_FOUND, port->erase(port, 0u));
}
