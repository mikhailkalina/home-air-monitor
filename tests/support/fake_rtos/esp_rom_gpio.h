// SPDX-License-Identifier: Apache-2.0
//
// See driver/i2c_master.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ROM_GPIO_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ROM_GPIO_H

#include <stdbool.h>
#include <stdint.h>

void esp_rom_gpio_connect_out_signal(uint32_t pin, uint32_t signal, bool invert_out,
                                     bool invert_enable);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ROM_GPIO_H
