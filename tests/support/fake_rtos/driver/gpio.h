// SPDX-License-Identifier: Apache-2.0
//
// See i2c_master.h: the pins, for the code that drives the bus by hand.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_GPIO_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_GPIO_H

#include <stdint.h>

#include "esp_err.h"

typedef int gpio_num_t;
typedef enum { GPIO_MODE_INPUT_OUTPUT_OD = 0 } gpio_mode_t;
typedef enum { GPIO_PULLUP_ENABLE = 1 } gpio_pullup_t;
typedef enum { GPIO_PULLDOWN_DISABLE = 0 } gpio_pulldown_t;
typedef enum { GPIO_INTR_DISABLE = 0 } gpio_int_type_t;

typedef struct {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    gpio_int_type_t intr_type;
} gpio_config_t;

esp_err_t gpio_config(const gpio_config_t *cfg);
esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode);
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);
int gpio_get_level(gpio_num_t pin);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_GPIO_H
