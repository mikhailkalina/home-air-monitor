// SPDX-License-Identifier: Apache-2.0
//
// See ../fake_rtos.h. A semaphore is a queue of items without content, as in
// FreeRTOS itself.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_SEMPHR_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_SEMPHR_H

#include "freertos/queue.h"

typedef QueueHandle_t SemaphoreHandle_t;

SemaphoreHandle_t xSemaphoreCreateBinary(void);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
void vSemaphoreDelete(SemaphoreHandle_t semaphore);
BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore);
BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_SEMPHR_H
