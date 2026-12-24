// SPDX-License-Identifier: Apache-2.0

#include "board_sleep.h"

#include <stdbool.h>
#include <stddef.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"

#include "adp_clock.h"
#include "board_button.h"
#include "board_config.h"
#include "board_power.h"

#define TAG "board_sleep"
#define US_PER_MS 1000u

static const int k_panel_pins[] = {BOARD_EPD_DATA_GPIOS, BOARD_EPD_CLOCK_GPIOS};
#define PANEL_PINS (sizeof(k_panel_pins) / sizeof(k_panel_pins[0]))

board_wake_t board_sleep_wake(void)
{
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP) {
        return BOARD_WAKE_NONE;
    }
    switch (esp_sleep_get_wakeup_cause()) {
        case ESP_SLEEP_WAKEUP_EXT0:
            return BOARD_WAKE_BUTTON;
        case ESP_SLEEP_WAKEUP_EXT1:
            return BOARD_WAKE_USB;
        default:
            return BOARD_WAKE_TIMER;
    }
}

const char *board_wake_name(board_wake_t wake)
{
    switch (wake) {
        case BOARD_WAKE_NONE:
            return "none";
        case BOARD_WAKE_TIMER:
            return "timer";
        case BOARD_WAKE_BUTTON:
            return "button";
        case BOARD_WAKE_USB:
            return "usb";
    }
    return "?";
}

// Whether the panel's lines are held, by one of them that is an RTC GPIO: the chip's own
// word, since a crash during a wake leaves a boot that is no wake with its pads held.
static bool panel_held(void)
{
    return (REG_READ(RTC_CNTL_PAD_HOLD_REG) & (1u << BOARD_EPD_CFG_CLK_GPIO)) != 0u;
}

// A panel line a GPIO at 0. One that is held takes nothing written to it.
static void drive_low(int pin)
{
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ull << pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_set_level((gpio_num_t)pin, 0);
    (void)gpio_config(&cfg);
    (void)gpio_set_level((gpio_num_t)pin, 0);
}

static void hold_the_pads(void)
{
    board_power_hold(true);
    for (size_t i = 0u; i < PANEL_PINS; ++i) {
        drive_low(k_panel_pins[i]);
        (void)gpio_hold_en((gpio_num_t)k_panel_pins[i]);
    }
    (void)gpio_hold_en((gpio_num_t)BOARD_TOUCH_IRQ_GPIO);
    gpio_deep_sleep_hold_en();
}

// Each of the wake's sources; what one refused, in the log's last line before the sleep.
static esp_err_t wake_by(uint64_t ms, bool button)
{
    esp_err_t err = ESP_OK;
    if (ms != BOARD_SLEEP_NO_TIMER) {
        err = esp_sleep_enable_timer_wakeup(ms * US_PER_MS);
    }
    if (button) {
        esp_err_t e = board_button_pull_up_asleep();
        err = (err == ESP_OK) ? e : err;
        e = esp_sleep_enable_ext0_wakeup((gpio_num_t)BOARD_BUTTON_GPIO, 0);  // low: pressed
        err = (err == ESP_OK) ? e : err;
    }
    if (BOARD_USB_SENSE_FITTED) {
        const esp_err_t e =
            esp_sleep_enable_ext1_wakeup_io(1ull << BOARD_USB_SENSE_GPIO, ESP_EXT1_WAKEUP_ANY_HIGH);
        err = (err == ESP_OK) ? e : err;
    }
    return err;
}

void board_sleep_for(uint64_t ms, const port_log_t *log)
{
    const bool button = !board_button_pressed();
    const esp_err_t err = wake_by(ms, button);
    if (err != ESP_OK) {
        const log_field_t fields[] = {log_i64("esp_err", (int64_t)err)};
        port_log_write(log, LOG_LEVEL_ERROR, TAG, "a wake source was refused", fields, 1u);
    }
    hold_the_pads();
    adp_clock_prepare_sleep();
    esp_deep_sleep_start();
}

hal_status_t board_sleep_lightly(uint32_t ms)
{
    if (!panel_held()) {
        return HAL_ERR_NOT_READY;
    }
    if (esp_sleep_enable_timer_wakeup((uint64_t)ms * US_PER_MS) != ESP_OK) {
        return HAL_ERR_IO;
    }
    const esp_err_t err = esp_light_sleep_start();
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    return (err == ESP_OK) ? HAL_OK : HAL_ERR_IO;
}

// The boot has reset the pins under the held pads. Written first to the levels the pads
// have, they move nothing as the pads are let go: a stray edge on the register's clock
// would shift its outputs, PWR_EN among them.
void board_sleep_give_back_panel(void)
{
    if (!panel_held()) {
        return;
    }
    board_power_switched_3v3(false);
    gpio_deep_sleep_hold_dis();
    board_power_hold(false);
    for (size_t i = 0u; i < PANEL_PINS; ++i) {
        drive_low(k_panel_pins[i]);
        (void)gpio_hold_dis((gpio_num_t)k_panel_pins[i]);
    }
}

void board_sleep_give_back_touch(void)
{
    gpio_deep_sleep_hold_dis();
    (void)gpio_hold_dis((gpio_num_t)BOARD_TOUCH_IRQ_GPIO);
}
