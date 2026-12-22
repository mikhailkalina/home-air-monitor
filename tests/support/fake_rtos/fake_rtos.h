// SPDX-License-Identifier: Apache-2.0
//
// FreeRTOS for one task on a PC, in virtual time: enough to run the firmware's
// event loop (apps/firmware_esp32/main/event_loop.c) in a unit test, as the
// firmware compiles it. The headers it includes -- freertos/ and
// esp_heap_caps.h -- are beside this file and declare what it calls, no more.
//
// The task and the test are two threads that take turns. The task runs only
// while the test waits for it, in fake_rtos_run_until() or in a call that
// blocks until the task has answered, and hands back wherever it would block
// itself: nothing runs at the same time as anything else, and a run comes out
// the same every time. A wait that runs out moves the clock to the tick it
// ends at. Between runs the test is every other task of the board, and posts
// to the queues as they do.
//
// Not modelled: priorities, a second task, stack use.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_H

#include <stdint.h>

#include "fake_clock.h"

// Before the code under test creates anything. `clock` is the time its waits
// are measured on.
void fake_rtos_start(fake_clock_t *clock);

// Runs the task until it would wait past `until_ms`. The clock is there then,
// or later if something the task called took it further.
void fake_rtos_run_until(uint64_t until_ms);

// Ends the task where it waits and frees all that the code under test
// created, so that the next test can start it again.
void fake_rtos_stop(void);

// How many times the task has blocked since fake_rtos_start().
uint32_t fake_rtos_waits(void);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_H
