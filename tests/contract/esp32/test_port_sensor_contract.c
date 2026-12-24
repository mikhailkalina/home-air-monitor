// SPDX-License-Identifier: Apache-2.0
//
// On-target runner for port_sensor_contract.c: the same body the host runner
// (tests/contract/test_port_sensor_contract.c) runs against the drivers over
// device models, here against the board's real SCD4x and BME68x on adp_i2c.
// Built into the test app with
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build
//
// The test app never runs EPDiy, whose init is what raises PWR_EN in the
// firmware -- and with it the switched 3V3, which the sensors run from on a
// board as sold. So each case raises the rail itself first
// (platform/esp32_t5s3/board_power.h) and waits as the firmware does; the
// drivers then wait their own power-up times.
//
// Time is real here: the suite's advance() waits on adp_clock, so a case
// takes as long as its sensor measures -- about 40 s for the SCD4x in either
// mode, two seconds for the BME68x, some twenty minutes for the BME68x under BSEC,
// each of whose readings but the first waits for the call BSEC had named. That case is
// built only with CONFIG_HAC_BSEC (test_app/CMakeLists.txt, -D HAC_BSEC=ON;
// docs/adr/0020-bsec-iaq.md).
//
// The suite's sleep is not one here: the source is set up again over the same
// sensor, as after a deep sleep, without the chip having been in it.

#include <stdbool.h>
#include <stdint.h>

#include "sdkconfig.h"
#include "unity.h"

#include "adp_clock.h"
#include "adp_i2c.h"
#include "adp_log.h"
#include "bme68x_source.h"
#include "board_config.h"
#include "board_power.h"
#include "contract_print.h"
#include "port_sensor_contract.h"
#include "scd4x_source.h"
#if CONFIG_HAC_BSEC
#include "bme68x_bsec_source.h"
#endif

// Ids for the measurements' source_id, as the firmware gives them.
#define SCD4X_SOURCE_ID 1u
#define BME68X_SOURCE_ID 2u

static void report(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
}

typedef struct {
    adp_log_t log;
    adp_clock_t clock;
    adp_i2c_t bus;
    sensor_source_t *(*set_up)(void);  // the case's source, as from its setup
} rig_t;

static rig_t s_rig;

static void advance(void *ctx, uint64_t ms)
{
    (void)ctx;
    const port_clock_t *clock = adp_clock_port(&s_rig.clock);
    clock->delay_ms(clock, (ms < UINT32_MAX) ? (uint32_t)ms : UINT32_MAX);
}

static sensor_source_t *set_up_again(void *ctx)
{
    (void)ctx;
    return s_rig.set_up();
}

// The rail, the wait the firmware makes after it, the bus.
static void rig_up(void)
{
    adp_log_init(&s_rig.log);
    adp_clock_init(&s_rig.clock, adp_log_port(&s_rig.log));
    board_power_switched_3v3_on(adp_log_port(&s_rig.log));
    const port_clock_t *clock = adp_clock_port(&s_rig.clock);
    clock->delay_ms(clock, BOARD_SWITCHED_3V3_SETTLE_MS);
    TEST_ASSERT_EQUAL(HAL_OK, adp_i2c_init(&s_rig.bus, adp_log_port(&s_rig.log)));
}

static void run(sensor_source_t *(*set_up)(void), const char *implementation)
{
    s_rig.set_up = set_up;
    rig_up();
    const port_sensor_contract_env_t env = {.advance = advance, .set_up_again = set_up_again};
    contract_print_ctx_t ctx = {.port = "port_sensor", .implementation = implementation};
    const unsigned failures = port_sensor_contract_run(set_up(), &env, report, &ctx);
    adp_i2c_deinit(&s_rig.bus);
    TEST_ASSERT_EQUAL_UINT(0u, failures);
}

static sensor_source_t *scd4x_in(scd4x_mode_t mode)
{
    static scd4x_source_t s_source;
    const scd4x_source_config_t cfg = {
        .bus = adp_i2c_port(&s_rig.bus),
        .clock = adp_clock_port(&s_rig.clock),
        .log = adp_log_port(&s_rig.log),
        .address = BOARD_SCD4X_I2C_ADDRESS,
        .id = SCD4X_SOURCE_ID,
        .mode = mode,
    };
    TEST_ASSERT_EQUAL(HAL_OK, scd4x_source_setup(&s_source, &cfg));
    return &s_source.port;
}

static sensor_source_t *scd4x_periodic(void)
{
    return scd4x_in(SCD4X_MODE_PERIODIC);
}

static sensor_source_t *scd4x_single_shot(void)
{
    return scd4x_in(SCD4X_MODE_SINGLE_SHOT);
}

static sensor_source_t *bme68x(void)
{
    static bme68x_source_t s_source;
    const bme68x_source_config_t cfg = {
        .bus = adp_i2c_port(&s_rig.bus),
        .clock = adp_clock_port(&s_rig.clock),
        .log = adp_log_port(&s_rig.log),
        .address = BOARD_BME68X_I2C_ADDRESS,
        .id = BME68X_SOURCE_ID,
    };
    TEST_ASSERT_EQUAL(HAL_OK, bme68x_source_setup(&s_source, &cfg));
    return &s_source.port;
}

TEST_CASE("scd4x_source satisfies the port_sensor contract, periodic", "[contract][port_sensor]")
{
    run(scd4x_periodic, "scd4x_source(periodic)+SCD4x");
}

// Single shot needs an SCD41 or SCD43: on an SCD40 init() refuses it, logs
// "single shot needs an SCD41 or SCD43", and this case fails on
// sensor.init_ok -- which is then the variant's answer, not a defect.
TEST_CASE("scd4x_source satisfies the port_sensor contract, single shot", "[contract][port_sensor]")
{
    run(scd4x_single_shot, "scd4x_source(single_shot)+SCD4x");
}

TEST_CASE("bme68x_source satisfies the port_sensor contract", "[contract][port_sensor]")
{
    run(bme68x, "bme68x_source+BME68x");
}

#if CONFIG_HAC_BSEC
static sensor_source_t *bme68x_bsec(void)
{
    static bme68x_bsec_source_t s_source;
    const bme68x_bsec_source_config_t cfg = {
        .bus = adp_i2c_port(&s_rig.bus),
        .clock = adp_clock_port(&s_rig.clock),
        .log = adp_log_port(&s_rig.log),
        .address = BOARD_BME68X_I2C_ADDRESS,
        .id = BME68X_SOURCE_ID,
    };
    TEST_ASSERT_EQUAL(HAL_OK, bme68x_bsec_source_setup(&s_source, &cfg));
    return &s_source.port;
}

TEST_CASE("bme68x_bsec_source satisfies the port_sensor contract", "[contract][port_sensor]")
{
    run(bme68x_bsec, "bme68x_bsec_source+BME68x");
}
#endif
