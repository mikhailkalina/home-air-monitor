// SPDX-License-Identifier: Apache-2.0
//
// Host runner for port_power_contract.c, the shared body, against
// adp_power_sim -- with the supply changed by the runner, without it, and
// with every reading refused as the board's ADC2 is under Wi-Fi -- then
// against eight deliberately broken wrappers over it, each of which the suite
// must catch (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md).

#include "port_power_contract.h"

#include <stdio.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_power_sim.h"
#include "contract_print.h"
#include "hac_test.h"

// A broken wrapper's slow reading: past PORT_POWER_CONTRACT_MAX_READ_MS.
#define SLOW_READ_MS 50u

static adp_clock_virtual_t g_clock;
static adp_power_sim_t g_sim;

static void report_to_hac_test(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
    hac_test_check(ok, check, __FILE__, __LINE__);
}

static void set(void *ctx, power_source_t source, uint16_t mv)
{
    (void)ctx;
    adp_power_sim_set(&g_sim, source, mv);
}

static void fresh(void)
{
    adp_clock_virtual_init(&g_clock, 1.0);
    adp_power_sim_init(&g_sim, POWER_SOURCE_USB, (uint16_t)ADP_POWER_SIM_USB_MV);
}

static port_power_contract_env_t env_with(bool can_set)
{
    const port_power_contract_env_t env = {
        .clock = adp_clock_virtual_port(&g_clock),
        .set = can_set ? set : NULL,
        .ctx = NULL,
    };
    return env;
}

static void the_simulated_supply_satisfies_the_contract(void)
{
    fresh();
    const port_power_contract_env_t env = env_with(true);
    contract_print_ctx_t ctx = {.port = "port_power", .implementation = "adp_power_sim"};
    HAC_CHECK_EQ_INT(
        (int)port_power_contract_run(adp_power_sim_port(&g_sim), &env, report_to_hac_test, &ctx),
        0);
}

static void a_runner_that_cannot_change_the_supply_still_passes(void)
{
    fresh();
    const port_power_contract_env_t env = env_with(false);
    contract_print_ctx_t ctx = {.port = "port_power", .implementation = "adp_power_sim(fixed)"};
    HAC_CHECK_EQ_INT(
        (int)port_power_contract_run(adp_power_sim_port(&g_sim), &env, report_to_hac_test, &ctx),
        0);
}

static void every_reading_refused_still_passes(void)
{
    fresh();
    adp_power_sim_refuse(&g_sim, true);
    const port_power_contract_env_t env = env_with(false);
    contract_print_ctx_t ctx = {.port = "port_power", .implementation = "adp_power_sim(refused)"};
    HAC_CHECK_EQ_INT(
        (int)port_power_contract_run(adp_power_sim_port(&g_sim), &env, report_to_hac_test, &ctx),
        0);
}

// --- broken wrappers ------------------------------------------------------------------

typedef enum {
    MUTANT_SOURCE_OUT_OF_RANGE,
    MUTANT_SOURCE_FLAPS,
    MUTANT_SOURCE_STUCK,
    MUTANT_NULL_ACCEPTED,
    MUTANT_WRITES_ON_BUSY,
    MUTANT_ODD_STATUS,
    MUTANT_MV_STUCK,
    MUTANT_SLOW_READ,
} mutant_kind_t;

typedef struct {
    port_power_t port;
    port_power_t *inner;
    mutant_kind_t kind;
    unsigned calls;
} mutant_t;

static power_source_t mutant_source(const port_power_t *self)
{
    mutant_t *m = (mutant_t *)self->impl;
    ++m->calls;
    switch (m->kind) {
        case MUTANT_SOURCE_OUT_OF_RANGE:
            return (power_source_t)7;
        case MUTANT_SOURCE_FLAPS:
            return ((m->calls & 1u) != 0u) ? POWER_SOURCE_USB : POWER_SOURCE_BATTERY;
        case MUTANT_SOURCE_STUCK:
            return POWER_SOURCE_USB;
        default:
            return m->inner->source(m->inner);
    }
}

static hal_status_t mutant_battery_mv(port_power_t *self, uint16_t *mv)
{
    mutant_t *m = (mutant_t *)self->impl;
    switch (m->kind) {
        case MUTANT_NULL_ACCEPTED:
            if (mv == NULL) {
                return HAL_OK;
            }
            break;
        case MUTANT_WRITES_ON_BUSY:
            if (mv != NULL) {
                *mv = 0u;
            }
            return HAL_ERR_BUSY;
        case MUTANT_ODD_STATUS:
            return (mv == NULL) ? HAL_ERR_INVALID_ARG : HAL_ERR_IO;
        case MUTANT_MV_STUCK:
            if (mv == NULL) {
                return HAL_ERR_INVALID_ARG;
            }
            *mv = 4000u;
            return HAL_OK;
        case MUTANT_SLOW_READ:
            adp_clock_virtual_advance(&g_clock, SLOW_READ_MS);
            break;
        default:
            break;
    }
    return m->inner->battery_mv(m->inner, mv);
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
        {MUTANT_SOURCE_OUT_OF_RANGE, "source_out_of_range",
         "source() names one of the three sources"},
        {MUTANT_SOURCE_FLAPS, "source_flaps", "source() says the same while the supply stays"},
        {MUTANT_SOURCE_STUCK, "source_stuck", "source() follows the supply: USB, then the battery"},
        {MUTANT_NULL_ACCEPTED, "null_accepted",
         "battery_mv() refuses a NULL out with HAL_ERR_INVALID_ARG"},
        {MUTANT_WRITES_ON_BUSY, "writes_on_busy",
         "battery_mv() writes the millivolts only on HAL_OK"},
        {MUTANT_ODD_STATUS, "odd_status",
         "battery_mv() answers HAL_OK, HAL_ERR_BUSY or HAL_ERR_NOT_READY"},
        {MUTANT_MV_STUCK, "mv_stuck", "battery_mv() follows the node"},
        {MUTANT_SLOW_READ, "slow_read",
         "battery_mv() takes a few conversions (PORT_POWER_CONTRACT_MAX_READ_MS)"},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fresh();
        mutant_t m = {.inner = adp_power_sim_port(&g_sim), .kind = cases[i].kind, .calls = 0u};
        m.port.source = mutant_source;
        m.port.battery_mv = mutant_battery_mv;
        m.port.impl = &m;
        const port_power_contract_env_t env = env_with(true);
        mutant_watch_t w = {.must_fail = cases[i].must_fail, .failed = false};
        const unsigned failures = port_power_contract_run(&m.port, &env, watch_report, &w);
        printf("contract port_power mutant %s: %u checks failed, \"%s\" %s\n", cases[i].name,
               failures, cases[i].must_fail, w.failed ? "caught" : "NOT CAUGHT");
        hac_test_check(failures > 0u && w.failed, "the suite catches the mutant", cases[i].name,
                       __LINE__);
    }
}

// --- the command line -----------------------------------------------------------------

static void the_command_line_says_usb_or_a_cell(void)
{
    adp_power_sim_t sim;
    adp_power_sim_init(&sim, POWER_SOURCE_UNKNOWN, 0u);
    HAC_CHECK(adp_power_sim_parse(&sim, "usb"));
    HAC_CHECK_EQ_INT((int)sim.source, (int)POWER_SOURCE_USB);
    HAC_CHECK_EQ_INT(sim.battery_mv, (int)ADP_POWER_SIM_USB_MV);
    HAC_CHECK(adp_power_sim_parse(&sim, "battery:3812"));
    HAC_CHECK_EQ_INT((int)sim.source, (int)POWER_SOURCE_BATTERY);
    HAC_CHECK_EQ_INT(sim.battery_mv, 3812);
    HAC_CHECK(adp_power_sim_parse(&sim, "battery:1"));
    HAC_CHECK(adp_power_sim_parse(&sim, "battery:9999"));
    static const char *const bad[] = {
        "", "USB", "battery", "battery:", "battery:0", "battery:10000", "battery:38x", "cell:3800",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        adp_power_sim_set(&sim, POWER_SOURCE_BATTERY, 3700u);
        HAC_CHECK(!adp_power_sim_parse(&sim, bad[i]));
        HAC_CHECK_EQ_INT(sim.battery_mv, 3700);  // untouched
    }
    HAC_CHECK(!adp_power_sim_parse(&sim, NULL));
}

int main(void)
{
    HAC_RUN(the_simulated_supply_satisfies_the_contract);
    HAC_RUN(a_runner_that_cannot_change_the_supply_still_passes);
    HAC_RUN(every_reading_refused_still_passes);
    HAC_RUN(the_suite_catches_each_broken_wrapper);
    HAC_RUN(the_command_line_says_usb_or_a_cell);
    return hac_test_summary();
}
