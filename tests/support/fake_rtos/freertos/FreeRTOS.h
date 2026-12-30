// SPDX-License-Identifier: Apache-2.0
//
// See ../fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_FREERTOS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_FREERTOS_H

#include <stdint.h>

typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;

// The board's tick: ESP-IDF's default, which sdkconfig.defaults leaves alone.
#define configTICK_RATE_HZ 100

#define pdFALSE ((BaseType_t)0)
#define pdTRUE ((BaseType_t)1)
#define pdPASS pdTRUE
#define errQUEUE_FULL ((BaseType_t)0)

#define portMAX_DELAY ((TickType_t)0xffffffffu)

// Rounds down, as FreeRTOS's does.
#define pdMS_TO_TICKS(ms) \
    ((TickType_t)(((TickType_t)(ms) * (TickType_t)configTICK_RATE_HZ) / (TickType_t)1000u))

#define portNUM_PROCESSORS 2u

// A spinlock. Taken twice it would spin for ever, and ends the test instead.
typedef int portMUX_TYPE;

#define portMUX_INITIALIZER_UNLOCKED 0

void fake_spinlock_take(portMUX_TYPE *lock);
void fake_spinlock_give(portMUX_TYPE *lock);

#define portENTER_CRITICAL(lock) fake_spinlock_take(lock)
#define portEXIT_CRITICAL(lock) fake_spinlock_give(lock)
#define portENTER_CRITICAL_SAFE(lock) fake_spinlock_take(lock)
#define portEXIT_CRITICAL_SAFE(lock) fake_spinlock_give(lock)

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_FREERTOS_H
