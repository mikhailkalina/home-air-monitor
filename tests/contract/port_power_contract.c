// SPDX-License-Identifier: Apache-2.0

#include "port_power_contract.h"

#include <stdbool.h>
#include <stddef.h>

// Calls timed for the non-blocking checks.
#define TIMED_CALLS 8u

// What battery_mv() must leave alone unless it answers HAL_OK.
#define SENTINEL_MV 0xBEEFu

// The supplies a runner that can is asked for.
#define SET_USB_MV 4220u
#define SET_CELL_MV 3700u

static void check(contract_report_fn report, void *ctx, unsigned *failures, const char *name,
                  bool ok)
{
    report(ctx, name, ok);
    if (!ok) {
        (*failures)++;
    }
}

static uint64_t now(const port_power_contract_env_t *env)
{
    return env->clock->now_ms(env->clock);
}

static bool a_source(power_source_t s)
{
    return s == POWER_SOURCE_UNKNOWN || s == POWER_SOURCE_USB || s == POWER_SOURCE_BATTERY;
}

static bool a_read_status(hal_status_t st)
{
    return st == HAL_OK || st == HAL_ERR_BUSY || st == HAL_ERR_NOT_READY;
}

static bool near(uint16_t a, uint16_t b)
{
    const uint16_t d = (uint16_t)((a > b) ? a - b : b - a);
    return d <= PORT_POWER_CONTRACT_MV_TOLERANCE;
}

// One reading, with the sentinel in place first.
static hal_status_t read_mv(port_power_t *p, uint16_t *mv)
{
    *mv = (uint16_t)SENTINEL_MV;
    return p->battery_mv(p, mv);
}

unsigned port_power_contract_run(port_power_t *p, const port_power_contract_env_t *env,
                                 contract_report_fn report, void *report_ctx)
{
    unsigned failures = 0u;

    // --- source() ---
    bool in_range = true;
    bool steady = true;
    uint64_t slowest = 0u;
    const power_source_t first = p->source(p);
    for (unsigned i = 0u; i < TIMED_CALLS; ++i) {
        const uint64_t t0 = now(env);
        const power_source_t s = p->source(p);
        const uint64_t took = now(env) - t0;
        slowest = (took > slowest) ? took : slowest;
        in_range = in_range && a_source(s);
        steady = steady && s == first;
    }
    check(report, report_ctx, &failures, "source() names one of the three sources",
          in_range && a_source(first));
    check(report, report_ctx, &failures, "source() says the same while the supply stays", steady);
    check(report, report_ctx, &failures, "source() never waits (PORT_POWER_CONTRACT_MAX_SOURCE_MS)",
          slowest <= PORT_POWER_CONTRACT_MAX_SOURCE_MS);

    // --- battery_mv() ---
    check(report, report_ctx, &failures, "battery_mv() refuses a NULL out with HAL_ERR_INVALID_ARG",
          p->battery_mv(p, NULL) == HAL_ERR_INVALID_ARG);

    bool statuses = true;
    bool untouched = true;
    bool plausible = true;
    bool any_ok = false;
    slowest = 0u;
    for (unsigned i = 0u; i < TIMED_CALLS; ++i) {
        uint16_t mv;
        const uint64_t t0 = now(env);
        const hal_status_t st = read_mv(p, &mv);
        const uint64_t took = now(env) - t0;
        slowest = (took > slowest) ? took : slowest;
        statuses = statuses && a_read_status(st);
        if (st == HAL_OK) {
            any_ok = true;
            plausible = plausible && mv > 0u && mv <= PORT_POWER_CONTRACT_MAX_MV;
        } else {
            untouched = untouched && mv == (uint16_t)SENTINEL_MV;
        }
    }
    check(report, report_ctx, &failures,
          "battery_mv() answers HAL_OK, HAL_ERR_BUSY or HAL_ERR_NOT_READY", statuses);
    check(report, report_ctx, &failures, "battery_mv() writes the millivolts only on HAL_OK",
          untouched);
    check(report, report_ctx, &failures, "battery_mv()'s millivolts are a node's, 1 to 6,600",
          plausible);
    check(report, report_ctx, &failures,
          "battery_mv() takes a few conversions (PORT_POWER_CONTRACT_MAX_READ_MS)",
          slowest <= PORT_POWER_CONTRACT_MAX_READ_MS);
    report(report_ctx,
           any_ok ? "battery_mv() read the node at least once"
                  : "battery_mv() read nothing: refused or no converter, every time",
           true);

    // --- following the supply ---
    if (env->set == NULL) {
        report(report_ctx, "source() follows the supply: not exercised by this runner", true);
        report(report_ctx, "battery_mv() follows the node: not exercised by this runner", true);
        return failures;
    }
    uint16_t mv;
    env->set(env->ctx, POWER_SOURCE_USB, (uint16_t)SET_USB_MV);
    const power_source_t usb = p->source(p);
    const hal_status_t usb_st = read_mv(p, &mv);
    const bool usb_mv = usb_st == HAL_OK && near(mv, (uint16_t)SET_USB_MV);
    env->set(env->ctx, POWER_SOURCE_BATTERY, (uint16_t)SET_CELL_MV);
    const power_source_t cell = p->source(p);
    const hal_status_t cell_st = read_mv(p, &mv);
    const bool cell_mv = cell_st == HAL_OK && near(mv, (uint16_t)SET_CELL_MV);
    check(report, report_ctx, &failures, "source() follows the supply: USB, then the battery",
          usb == POWER_SOURCE_USB && cell == POWER_SOURCE_BATTERY);
    check(report, report_ctx, &failures, "battery_mv() follows the node", usb_mv && cell_mv);
    return failures;
}
