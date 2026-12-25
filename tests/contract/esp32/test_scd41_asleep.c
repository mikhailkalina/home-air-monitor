// SPDX-License-Identifier: Apache-2.0
//
// On-target check of what the SCD41's datasheet does not say and the cut-off relies on
// (docs/adr/0054-the-cut-off.md): sent power_down, it sleeps on while the bus serves the
// other devices and through a scan's empty probe, as at a press of the button; and a
// command wakes it within the time that the driver waits. What the board showed is in
// docs/hardware/board_log.md, "What the SCD41 does where its datasheet is silent". Built into
// the test app with
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build
//
// The i2c.master's NACK lines meanwhile are the sensor asleep, not failures.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_timer.h"
#include "unity.h"

#include "adp_clock.h"
#include "adp_i2c.h"
#include "adp_log.h"
#include "board_config.h"
#include "board_power.h"
#include "scd4x_limits.h"
#include "scd4x_source.h"

#define SCD4X_SOURCE_ID 1u

// Datasheet v1.7, Table 9.
static const uint8_t GET_SERIAL_NUMBER[] = {0x36u, 0x82u};
static const uint8_t POWER_DOWN[] = {0x36u, 0xE0u};

// CHOICE: several times the 1 ms that power_down takes and the 30 ms of a wake_up.
#define SETTLE_MS 100u
// CHOICE: more traffic than the firmware makes between the sensor's sleep and its own.
#define OTHERS_ROUNDS 50u
// CHOICE: a sensor not back by then is not coming back.
#define ANSWERS_WITHIN_US 1000000

typedef struct {
    adp_log_t log;
    adp_clock_t clock;
    adp_i2c_t bus;
    scd4x_source_t source;
} rig_t;

static rig_t s_rig;

static void wait_ms(uint32_t ms)
{
    const port_clock_t *clock = adp_clock_port(&s_rig.clock);
    clock->delay_ms(clock, ms);
}

static void rig_up(void)
{
    adp_log_init(&s_rig.log);
    adp_clock_init(&s_rig.clock, adp_log_port(&s_rig.log));
    board_power_switched_3v3_on(adp_log_port(&s_rig.log));
    wait_ms(BOARD_SWITCHED_3V3_SETTLE_MS);
    TEST_ASSERT_EQUAL(HAL_OK, adp_i2c_init(&s_rig.bus, adp_log_port(&s_rig.log)));
}

// The sensor idle, whatever it was doing, by its own driver.
static sensor_source_t *start_over(void)
{
    const scd4x_source_config_t cfg = {
        .bus = adp_i2c_port(&s_rig.bus),
        .clock = adp_clock_port(&s_rig.clock),
        .log = adp_log_port(&s_rig.log),
        .address = BOARD_SCD4X_I2C_ADDRESS,
        .id = SCD4X_SOURCE_ID,
        .mode = SCD4X_MODE_SINGLE_SHOT,
    };
    TEST_ASSERT_EQUAL(HAL_OK, scd4x_source_setup(&s_rig.source, &cfg));
    sensor_source_t *src = &s_rig.source.port;
    TEST_ASSERT_EQUAL(HAL_OK, src->init(src));
    return src;
}

static hal_status_t send(const uint8_t *command, size_t size)
{
    port_i2c_t *bus = adp_i2c_port(&s_rig.bus);
    return bus->write(bus, BOARD_SCD4X_I2C_ADDRESS, command, size, PORT_I2C_TRANSFER_TIMEOUT_MS);
}

static bool answers(void)
{
    return send(GET_SERIAL_NUMBER, sizeof GET_SERIAL_NUMBER) == HAL_OK;
}

// The RTC and the BME680, a register of each: reads that change nothing.
static void talk_to_the_others(void)
{
    port_i2c_t *bus = adp_i2c_port(&s_rig.bus);
    const uint8_t first_register = 0x00u;
    uint8_t value = 0u;
    for (unsigned i = 0u; i < OTHERS_ROUNDS; ++i) {
        TEST_ASSERT_EQUAL(HAL_OK, bus->write_read(bus, BOARD_RTC_I2C_ADDRESS, &first_register, 1u,
                                                  &value, 1u, PORT_I2C_TRANSFER_TIMEOUT_MS));
        TEST_ASSERT_EQUAL(HAL_OK, bus->write_read(bus, BOARD_BME68X_I2C_ADDRESS, &first_register,
                                                  1u, &value, 1u, PORT_I2C_TRANSFER_TIMEOUT_MS));
    }
}

// How long from now until the sensor answers.
static int64_t answers_after_us(void)
{
    const int64_t from_us = esp_timer_get_time();
    int64_t us = 0;
    while (!answers() && us < ANSWERS_WITHIN_US) {
        us = esp_timer_get_time() - from_us;
    }
    return us;
}

TEST_CASE("the SCD41 sleeps on while the bus serves the others", "[board][scd4x]")
{
    rig_up();
    sensor_source_t *src = start_over();
    TEST_ASSERT_EQUAL(HAL_OK, src->power_down(src));
    wait_ms(SETTLE_MS);
    talk_to_the_others();
    const bool slept = !answers();
    const int64_t back_us = answers_after_us();
    wait_ms(SETTLE_MS);

    TEST_ASSERT_EQUAL(HAL_OK, send(POWER_DOWN, sizeof POWER_DOWN));
    wait_ms(SETTLE_MS);
    const bool probe_refused = send(NULL, 0u) != HAL_OK;
    wait_ms(SETTLE_MS);
    const bool awake_after_probe = answers();
    wait_ms(SETTLE_MS);

    printf("scd41 asleep slept_through_the_others=%d answers_after_us=%lld probe_refused=%d "
           "awake_after_probe=%d\n",
           slept, (long long)back_us, probe_refused, awake_after_probe);
    src = start_over();
    src->deinit(src);
    adp_i2c_deinit(&s_rig.bus);
    TEST_ASSERT_TRUE_MESSAGE(slept, "woken by what was sent to the other devices");
    TEST_ASSERT_TRUE_MESSAGE(back_us <= SCD4X_WAKE_UP_MS * 1000, "longer awakening than waited");
    TEST_ASSERT_FALSE_MESSAGE(awake_after_probe, "woken by an empty probe");
}
