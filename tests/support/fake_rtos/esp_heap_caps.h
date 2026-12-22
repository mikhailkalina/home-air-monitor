// SPDX-License-Identifier: Apache-2.0
//
// See fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HEAP_CAPS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HEAP_CAPS_H

#include <stddef.h>
#include <stdint.h>

#define MALLOC_CAP_8BIT (1u << 2)
#define MALLOC_CAP_SPIRAM (1u << 10)

void *heap_caps_malloc(size_t bytes, uint32_t caps);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HEAP_CAPS_H
