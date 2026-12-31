// SPDX-License-Identifier: Apache-2.0
//
// See ../fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_TASK_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_TASK_H

#include "freertos/FreeRTOS.h"

#define taskENTER_CRITICAL(lock) fake_spinlock_take(lock)
#define taskEXIT_CRITICAL(lock) fake_spinlock_give(lock)

typedef struct fake_task *TaskHandle_t;
typedef void (*TaskFunction_t)(void *arg);

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t entry, const char *name, uint32_t stack_bytes,
                                   void *arg, UBaseType_t priority, TaskHandle_t *out,
                                   BaseType_t core);
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task);

// The task's own end, with NULL alone. The next one can be made then.
void vTaskDelete(TaskHandle_t task);

// The task's alone: the test waits with fake_rtos_run_until().
void vTaskDelay(TickType_t ticks);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_TASK_H
