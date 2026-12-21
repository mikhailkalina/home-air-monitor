// SPDX-License-Identifier: Apache-2.0

#include "board_markers.h"

#include <stddef.h>

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"

#include "board_config.h"

static const int s_pins[BOARD_MARKER_COUNT] = {
    BOARD_MARKER_D0_GPIO,
    BOARD_MARKER_D1_GPIO,
    BOARD_MARKER_D2_GPIO,
    BOARD_MARKER_D3_GPIO,
};

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_reasons[BOARD_MARKER_COUNT];
static bool s_enabled;

esp_err_t board_markers_init(void)
{
    uint64_t mask = 0u;
    for (size_t i = 0u; i < BOARD_MARKER_COUNT; ++i) {
        mask |= 1ull << (unsigned)s_pins[i];
    }
    const gpio_config_t cfg = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    // A deep sleep's hold first: a held pad ignores what follows.
    for (size_t i = 0u; i < BOARD_MARKER_COUNT; ++i) {
        (void)gpio_hold_dis((gpio_num_t)s_pins[i]);
    }
    esp_err_t err = gpio_config(&cfg);
    for (size_t i = 0u; err == ESP_OK && i < BOARD_MARKER_COUNT; ++i) {
        err = gpio_set_level((gpio_num_t)s_pins[i], 0u);
        // A light sleep keeps the level the line has, not a sleep setting of
        // its own: a window's high stays high through one.
        if (err == ESP_OK) {
            err = gpio_sleep_sel_dis((gpio_num_t)s_pins[i]);
        }
    }
    s_enabled = err == ESP_OK;
    return err;
}

bool board_markers_enabled(void)
{
    return s_enabled;
}

void board_marker(board_marker_t line, uint32_t by, bool on)
{
    if (!s_enabled || (unsigned)line >= BOARD_MARKER_COUNT) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    s_reasons[line] = on ? (s_reasons[line] | by) : (s_reasons[line] & ~by);
    const bool high = s_reasons[line] != 0u;
    portEXIT_CRITICAL(&s_lock);
    (void)gpio_set_level((gpio_num_t)s_pins[line], high ? 1u : 0u);
}

void board_marker_pulses(board_marker_t line, unsigned count)
{
    if (!s_enabled || (unsigned)line >= BOARD_MARKER_COUNT) {
        return;
    }
    const gpio_num_t pin = (gpio_num_t)s_pins[line];
    for (unsigned i = 0u; i < count; ++i) {
        (void)gpio_set_level(pin, 1u);
        esp_rom_delay_us(BOARD_MARKER_PULSE_US);
        (void)gpio_set_level(pin, 0u);
        esp_rom_delay_us(BOARD_MARKER_PULSE_US);
    }
}

void board_markers_hold(bool hold)
{
    if (!s_enabled) {
        return;
    }
    for (size_t i = 0u; i < BOARD_MARKER_COUNT; ++i) {
        const gpio_num_t pin = (gpio_num_t)s_pins[i];
        (void)(hold ? gpio_hold_en(pin) : gpio_hold_dis(pin));
    }
}
