// SPDX-License-Identifier: Apache-2.0
//
// FreeRTOS for one task on a PC, in virtual time: enough to run the firmware's
// event loop or its card task (apps/firmware_esp32/main/event_loop.c,
// card_writer.c) in a unit test, as the firmware compiles them. The headers
// they include -- freertos/ and a few of ESP-IDF's -- are beside this file and
// declare what they call, no more.
//
// The task and the test are two threads that take turns. The task runs only
// while the test waits for it, in fake_rtos_run_until() or in a call that
// blocks until the task has answered, and hands back wherever it would block
// itself: nothing runs at the same time as anything else, and a run comes out
// the same every time. A wait that runs out moves the clock to the tick it
// ends at. Between runs the test is every other task of the board: it posts to
// the queues and waits for answers as they do. Work that takes the task time
// others may run in, a card's say, is a vTaskDelay() in the test's own fakes.
//
// Not modelled: priorities, a second task, stack use.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_H

#include <stdbool.h>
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

// Whether there is a task: one that has ended itself is none.
bool fake_rtos_has_task(void);

// Whether the task has called esp_restart(): it runs no further then.
bool fake_rtos_restarted(void);

// What the code under test has in RTC memory (esp_attr.h's RTC_DATA_ATTR) is as after any start but
// a deep sleep's: zeroes.
void fake_rtos_lose_power(void);

// From now on heap_caps_*() find no memory and no task is made, for want of its stack; or do
// and is again.
void fake_rtos_set_memory(bool there_is);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_H
