// SPDX-License-Identifier: Apache-2.0
//
// See ../fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_IDF_ADDITIONS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_IDF_ADDITIONS_H

#include "freertos/queue.h"

QueueHandle_t xQueueCreateWithCaps(UBaseType_t length, UBaseType_t item_bytes, UBaseType_t caps);
void vQueueDeleteWithCaps(QueueHandle_t queue);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_IDF_ADDITIONS_H
