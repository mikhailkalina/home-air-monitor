// SPDX-License-Identifier: Apache-2.0
//
// On-target runner for port_power_contract.c: the same body the host runner
// (tests/contract/test_port_power_contract.c) runs against adp_power_sim,
// here against adp_power -- G1 on IO10 and the cell's divider on GPIO14
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md). Built into the
// test app with
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build
//
// The test app runs on the bench's USB, which nobody unplugs during it: the
// checks that change the supply are reported as not exercised, and what the
// board reads is printed -- USB, and the node's millivolts, the charger's
// float with or without a cell. Plugging and unplugging is the board check
// (docs/hardware/board_notes.md, open item "USB sensed and the rail down").
// No Wi-Fi runs here, so ADC2 is the test's alone.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "unity.h"

#include "adp_clock.h"
#include "adp_log.h"
#include "adp_power.h"
#include "contract_print.h"
#include "port_power_contract.h"

#define IMPLEMENTATION "adp_power+G1+GPIO14"

static void report(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
}

TEST_CASE("adp_power satisfies the port_power contract", "[contract][port_power]")
{
    static adp_log_t log;
    static adp_clock_t clock;
    static adp_power_t power;
    adp_log_init(&log);
    adp_clock_init(&clock, adp_log_port(&log));
    (void)adp_power_init(&power, adp_log_port(&log));
    port_power_t *p = adp_power_port(&power);

    const port_power_contract_env_t env = {
        .clock = adp_clock_port(&clock),
        .set = NULL,
        .ctx = NULL,
    };
    contract_print_ctx_t ctx = {.port = "port_power", .implementation = IMPLEMENTATION};
    const unsigned failures = port_power_contract_run(p, &env, report, &ctx);

    uint16_t mv = 0u;
    const hal_status_t st = p->battery_mv(p, &mv);
    printf("contract port_power " IMPLEMENTATION " source=%s battery_mv=%u status=%d\n",
           power_source_name(p->source(p)), (unsigned)mv, (int)st);
    TEST_ASSERT_EQUAL_UINT(0u, failures);
}
