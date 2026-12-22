// SPDX-License-Identifier: Apache-2.0
//
// See fake_rtos.h.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ASSERT_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ASSERT_H

#include <assert.h>

#define ESP_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_ESP_ASSERT_H
