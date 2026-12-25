// SPDX-License-Identifier: Apache-2.0
//
// Who has the bus, and for how long: platform/esp32_t5s3/adp_i2c.c, compiled from
// where the firmware compiles it, over the fake FreeRTOS and an I2C driver whose
// transfers take as long as a test says. The task is the touch controller's, which
// keeps the bus; the test is the event loop, whose sensor waits for it, as on the
// board on 2026-12-25 (docs/hardware/board_log.md, "The SCD41's start that failed at
// a USB plug").
//
// What a transfer does on the wire is the port_i2c contract's, on the board.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "adp_i2c.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_rom_gpio.h"
#include "esp_rom_sys.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hac_test.h"
#include "hal_status.h"
#include "port_i2c.h"
#include "soc/i2c_periph.h"

#define TICK_MS 10u

#define TOUCH_ADDR 0x5Du
#define SENSOR_ADDR 0x62u

#define TRANSFERS_MAX 16u
#define DEVICES_MAX 8u

struct i2c_master_bus_t {
    int unused;
};

struct i2c_master_dev_t {
    uint8_t addr;
};

static fake_clock_t g_clock;
static adp_i2c_t g_i2c;

// --- ESP-IDF's driver, and the pins ------------------------------------------

static struct {
    struct i2c_master_bus_t bus;
    struct i2c_master_dev_t devices[DEVICES_MAX];
    size_t device_count;

    TickType_t touch_takes_ticks;  // each of the touch controller's transfers
    bool stuck;                    // no transfer completes, nor a probe

    uint8_t addrs[TRANSFERS_MAX];  // the transfers, as they reached the bus
    size_t transfers;
    unsigned resets;
} g_idf;

const i2c_signal_conn_t i2c_periph_signal[1];

static esp_err_t on_the_wire(uint8_t addr)
{
    if (g_idf.transfers < TRANSFERS_MAX) {
        g_idf.addrs[g_idf.transfers] = addr;
    }
    g_idf.transfers++;
    if (addr == TOUCH_ADDR && g_idf.touch_takes_ticks > 0u) {
        vTaskDelay(g_idf.touch_takes_ticks);
    }
    return g_idf.stuck ? ESP_ERR_INVALID_STATE : ESP_OK;
}

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *cfg, i2c_master_bus_handle_t *out)
{
    (void)cfg;
    *out = &g_idf.bus;
    return ESP_OK;
}

esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus)
{
    (void)bus;
    return ESP_OK;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *cfg,
                                    i2c_master_dev_handle_t *out)
{
    (void)bus;
    if (g_idf.device_count == DEVICES_MAX) {
        return ESP_ERR_NO_MEM;
    }
    *out = &g_idf.devices[g_idf.device_count++];
    (*out)->addr = (uint8_t)cfg->device_address;
    return ESP_OK;
}

esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev)
{
    (void)dev;
    return ESP_OK;
}

esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t bus)
{
    (void)bus;
    g_idf.resets++;
    return ESP_OK;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int timeout_ms)
{
    (void)bus;
    (void)address;
    (void)timeout_ms;
    return g_idf.stuck ? ESP_ERR_TIMEOUT : ESP_OK;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t *data, size_t size,
                              int timeout_ms)
{
    (void)data;
    (void)size;
    (void)timeout_ms;
    return on_the_wire(dev->addr);
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t dev, uint8_t *data, size_t size,
                             int timeout_ms)
{
    memset(data, 0, size);
    (void)timeout_ms;
    return on_the_wire(dev->addr);
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t dev, const uint8_t *out,
                                      size_t out_size, uint8_t *in, size_t in_size, int timeout_ms)
{
    (void)out;
    (void)out_size;
    memset(in, 0, in_size);
    (void)timeout_ms;
    return on_the_wire(dev->addr);
}

esp_err_t gpio_config(const gpio_config_t *cfg)
{
    (void)cfg;
    return ESP_OK;
}

esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode)
{
    (void)pin;
    (void)mode;
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    (void)pin;
    (void)level;
    return ESP_OK;
}

int gpio_get_level(gpio_num_t pin)
{
    (void)pin;
    return 1;  // both lines idle
}

void esp_rom_delay_us(uint32_t us)
{
    (void)us;
}

void esp_rom_gpio_connect_out_signal(uint32_t pin, uint32_t signal, bool invert_out,
                                     bool invert_enable)
{
    (void)pin;
    (void)signal;
    (void)invert_out;
    (void)invert_enable;
}

// --- the two callers ---------------------------------------------------------

static hal_status_t transfer(uint8_t addr, uint32_t to_ms)
{
    port_i2c_t *bus = adp_i2c_port(&g_i2c);
    const uint8_t data[2] = {0u, 0u};
    return bus->write(bus, addr, data, sizeof data, to_ms);
}

// One transfer after another, with nothing in between.
static void touch_task(void *arg)
{
    const unsigned count = *(const unsigned *)arg;
    for (unsigned i = 0u; i < count; ++i) {
        (void)transfer(TOUCH_ADDR, PORT_I2C_TRANSFER_TIMEOUT_MS);
    }
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

static void begin(void)
{
    memset(&g_idf, 0, sizeof g_idf);
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    HAC_CHECK_EQ_INT(adp_i2c_init(&g_i2c, NULL), HAL_OK);
}

// The touch controller's task has the bus, for the first of `count` transfers.
static void begin_with_the_bus_taken(unsigned count, TickType_t ticks_each)
{
    static unsigned s_count;
    s_count = count;
    begin();
    g_idf.touch_takes_ticks = ticks_each;
    HAC_CHECK_EQ_INT(xTaskCreatePinnedToCore(touch_task, "touch", 4096u, &s_count, 6u, NULL, 0),
                     pdPASS);
    fake_rtos_run_until(g_clock.now_ms);
    HAC_CHECK_EQ_INT((int)g_idf.transfers, 1);
}

static void end(void)
{
    adp_i2c_deinit(&g_i2c);
    fake_rtos_stop();
}

// --- the tests ---------------------------------------------------------------

// What the board did: 20 ms are waited for in whole ticks, 30 ms, so the bus can
// come free in time for the wait and too late for the deadline.
static void a_bus_that_comes_free_after_the_deadline_is_busy(void)
{
    begin_with_the_bus_taken(1u, 3u);
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, 20u), HAL_ERR_BUSY);
    HAC_CHECK_EQ_U64(g_clock.now_ms, 3u * TICK_MS);  // it did come free
    HAC_CHECK_EQ_INT((int)g_idf.transfers, 1);       // and nothing was put on it

    // Nothing is wrong with the bus: the next transfer neither fails nor resets it.
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, 20u), HAL_OK);
    HAC_CHECK_EQ_INT((int)g_idf.resets, 0);
    end();
}

static void a_bus_that_does_not_come_free_is_busy(void)
{
    begin_with_the_bus_taken(1u, 10u);
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, 20u), HAL_ERR_BUSY);
    HAC_CHECK(g_clock.now_ms <= 20u + 2u * TICK_MS);
    HAC_CHECK_EQ_INT((int)g_idf.transfers, 1);
    fake_rtos_run_until(10u * TICK_MS);
    end();
}

static void a_drivers_deadline_outlasts_the_longest_hold_seen(void)
{
    begin_with_the_bus_taken(1u, 7u);  // the transfer and the radio's 66 ms
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, PORT_I2C_TRANSFER_TIMEOUT_MS), HAL_OK);
    HAC_CHECK_EQ_U64(g_clock.now_ms, 7u * TICK_MS);
    end();
}

// Parts of a long read are of use to the others only if one of them gets the bus
// in between, and the reader asks for it again within microseconds.
static void whoever_waits_gets_the_bus_between_two_transfers(void)
{
    begin_with_the_bus_taken(6u, 1u);
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, PORT_I2C_TRANSFER_TIMEOUT_MS), HAL_OK);
    HAC_CHECK_EQ_U64(g_clock.now_ms, TICK_MS);  // after the one it found under way
    HAC_CHECK_EQ_INT((int)g_idf.transfers, 2);
    HAC_CHECK_EQ_INT(g_idf.addrs[1], SENSOR_ADDR);

    fake_rtos_run_until(6u * TICK_MS);  // and the reader goes on, to its last part
    HAC_CHECK_EQ_INT((int)g_idf.transfers, 7);
    end();
}

static void a_transfer_that_does_not_complete_is_a_timeout_and_resets_the_controller(void)
{
    begin();
    g_idf.stuck = true;
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, 20u), HAL_ERR_TIMEOUT);
    HAC_CHECK_EQ_INT((int)g_idf.resets, 0);
    g_idf.stuck = false;
    HAC_CHECK_EQ_INT(transfer(SENSOR_ADDR, 20u), HAL_OK);
    HAC_CHECK_EQ_INT((int)g_idf.resets, 1);
    end();
}

int main(void)
{
    HAC_RUN(a_bus_that_comes_free_after_the_deadline_is_busy);
    HAC_RUN(a_bus_that_does_not_come_free_is_busy);
    HAC_RUN(a_drivers_deadline_outlasts_the_longest_hold_seen);
    HAC_RUN(whoever_waits_gets_the_bus_between_two_transfers);
    HAC_RUN(a_transfer_that_does_not_complete_is_a_timeout_and_resets_the_controller);
    return hac_test_summary();
}
