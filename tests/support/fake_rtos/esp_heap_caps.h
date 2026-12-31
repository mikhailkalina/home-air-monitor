// SPDX-License-Identifier: Apache-2.0
//
// See fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HEAP_CAPS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HEAP_CAPS_H

#include <stddef.h>
#include <stdint.h>

#define MALLOC_CAP_8BIT (1u << 2)
#define MALLOC_CAP_SPIRAM (1u << 10)
#define MALLOC_CAP_INTERNAL (1u << 11)

void *heap_caps_malloc(size_t bytes, uint32_t caps);
void *heap_caps_aligned_alloc(size_t alignment, size_t bytes, uint32_t caps);
void heap_caps_free(void *p);
size_t heap_caps_get_free_size(uint32_t caps);
size_t heap_caps_get_minimum_free_size(uint32_t caps);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_HEAP_CAPS_H
