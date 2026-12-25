// SPDX-License-Identifier: Apache-2.0
//
// See ../driver/i2c_master.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_I2C_PERIPH_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_I2C_PERIPH_H

#include <stdint.h>

typedef struct {
    uint8_t scl_out_sig;
} i2c_signal_conn_t;

extern const i2c_signal_conn_t i2c_periph_signal[1];

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_I2C_PERIPH_H
