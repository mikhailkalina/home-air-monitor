// SPDX-License-Identifier: Apache-2.0

#include "fake_rtos.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define TICK_MS (1000u / configTICK_RATE_HZ)
#define NEVER_MS UINT64_MAX
#define ALLOCATIONS_MAX 16u
#define STACK_FREE_BYTES 4096u      // what uxTaskGetStackHighWaterMark() always says
#define HEAP_FREE_BYTES 1000000u    // and heap_caps_get_free_size()
#define ALIGNMENT_MAX sizeof(long)  // what calloc() gives at least
#define US_PER_MS 1000

struct fake_queue {
    size_t length;
    size_t item_bytes;  // 0 in a semaphore
    size_t head;
    size_t count;
    uint8_t *items;
};

typedef enum { TURN_TEST = 0, TURN_TASK } turn_t;

// Touched only by the thread whose turn it is; the turn itself, under `lock`,
// is what carries one thread's writes to the other.
static struct {
    fake_clock_t *clock;

    pthread_mutex_t lock;
    pthread_cond_t turned;
    turn_t turn;

    pthread_t thread;
    bool created;
    bool ended;  // by itself, its thread still to be joined
    bool stopping;
    TaskFunction_t entry;
    void *arg;

    const struct fake_queue *waiting_on;  // NULL before the task has first run
    uint64_t wake_ms;
    uint32_t waits;
    bool restarted;

    bool no_memory;
    void *allocations[ALLOCATIONS_MAX];
    size_t allocation_count;
} s;

static _Thread_local bool t_is_task;

// What a task that only sleeps waits on: nothing is ever put in it.
static const struct fake_queue s_nothing;

static _Noreturn void die(const char *why)
{
    (void)fprintf(stderr, "fake_rtos: %s\n", why);
    abort();
}

static void *allocate(size_t bytes)
{
    void *p = calloc(1u, bytes);
    if (p == NULL || s.allocation_count == ALLOCATIONS_MAX) {
        die("out of memory, or of slots to remember it in");
    }
    s.allocations[s.allocation_count++] = p;
    return p;
}

// --- taking turns ------------------------------------------------------------

static void set_turn(turn_t turn)
{
    (void)pthread_mutex_lock(&s.lock);
    s.turn = turn;
    (void)pthread_cond_broadcast(&s.turned);
    (void)pthread_mutex_unlock(&s.lock);
}

static void wait_for_turn(turn_t turn)
{
    (void)pthread_mutex_lock(&s.lock);
    while (s.turn != turn) {
        (void)pthread_cond_wait(&s.turned, &s.lock);
    }
    (void)pthread_mutex_unlock(&s.lock);
}

// On the task's thread, each time it gets its turn: whether that was to end it.
static void end_if_stopping(void)
{
    if (s.stopping) {
        set_turn(TURN_TEST);
        pthread_exit(NULL);
    }
}

static void *task_thread(void *unused)
{
    (void)unused;
    t_is_task = true;
    wait_for_turn(TURN_TASK);
    end_if_stopping();
    s.entry(s.arg);
    die("the task returned, which no FreeRTOS task may");
}

// The task blocks on `q` for `ticks`: until the end of the last of them, so
// for up to a tick less than their length, as in FreeRTOS.
static void block_task(const struct fake_queue *q, TickType_t ticks)
{
    s.waiting_on = q;
    s.wake_ms = (ticks == portMAX_DELAY) ? NEVER_MS : (s.clock->now_ms / TICK_MS + ticks) * TICK_MS;
    s.waits++;
    set_turn(TURN_TEST);
    wait_for_turn(TURN_TASK);
    end_if_stopping();
}

static bool task_ready(void)
{
    return s.waiting_on == NULL || s.waiting_on->count > 0u;
}

// On the test's thread: the task runs from where it blocked to where it blocks
// next -- at once if something was posted for it, else once its wait is over.
static void resume_task(void)
{
    if (!s.created) {
        die("the test waits for a task that was never created");
    }
    if (!task_ready()) {
        if (s.wake_ms == NEVER_MS) {
            die("the test and the task wait for each other");
        }
        if (s.clock->now_ms < s.wake_ms) {
            s.clock->now_ms = s.wake_ms;
        }
    }
    set_turn(TURN_TASK);
    wait_for_turn(TURN_TEST);
    if (s.ended) {
        (void)pthread_join(s.thread, NULL);
        s.created = false;
    }
}

static bool has_item(const struct fake_queue *q)
{
    return q->count > 0u;
}

static bool has_room(const struct fake_queue *q)
{
    return q->count < q->length;
}

// The test waits, as another task of the board: the card's or the loop's task
// runs meanwhile, until `ready(q)` or `ticks` are over.
static bool test_waits(const struct fake_queue *q, bool (*ready)(const struct fake_queue *q),
                       TickType_t ticks)
{
    const uint64_t until_ms =
        (ticks == portMAX_DELAY) ? NEVER_MS : (s.clock->now_ms / TICK_MS + ticks) * TICK_MS;
    while (!ready(q)) {
        if (!task_ready() && s.wake_ms > until_ms) {
            s.clock->now_ms = (s.clock->now_ms < until_ms) ? until_ms : s.clock->now_ms;
            return false;
        }
        resume_task();
    }
    return true;
}

// --- what the test calls -----------------------------------------------------

void fake_rtos_start(fake_clock_t *clock)
{
    memset(&s, 0, sizeof(s));
    s.clock = clock;
    if (pthread_mutex_init(&s.lock, NULL) != 0 || pthread_cond_init(&s.turned, NULL) != 0) {
        die("no mutex or condition variable");
    }
}

void fake_rtos_run_until(uint64_t until_ms)
{
    while (!s.ended && (task_ready() || s.wake_ms <= until_ms)) {
        resume_task();
    }
    if (s.clock->now_ms < until_ms) {
        s.clock->now_ms = until_ms;
    }
}

void fake_rtos_stop(void)
{
    if (s.created) {
        s.stopping = true;
        set_turn(TURN_TASK);
        (void)pthread_join(s.thread, NULL);
        s.created = false;
    }
    while (s.allocation_count > 0u) {
        free(s.allocations[--s.allocation_count]);
    }
    (void)pthread_cond_destroy(&s.turned);
    (void)pthread_mutex_destroy(&s.lock);
}

uint32_t fake_rtos_waits(void)
{
    return s.waits;
}

bool fake_rtos_has_task(void)
{
    return s.created;
}

bool fake_rtos_restarted(void)
{
    return s.restarted;
}

// The linker's names for the ends of esp_attr.h's section, none where nothing is in it.
extern uint8_t __start_fake_rtc_data[] __attribute__((weak));
extern uint8_t __stop_fake_rtc_data[] __attribute__((weak));

void fake_rtos_lose_power(void)
{
    for (uint8_t *at = __start_fake_rtc_data; at != __stop_fake_rtc_data; ++at) {
        *at = 0u;
    }
}

void fake_rtos_set_memory(bool there_is)
{
    s.no_memory = !there_is;
}

// --- what the code under test calls ------------------------------------------

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_bytes)
{
    struct fake_queue *q = allocate(sizeof(*q));
    q->length = length;
    q->item_bytes = item_bytes;
    q->items = (item_bytes > 0u) ? allocate((size_t)length * item_bytes) : NULL;
    return q;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t ticks)
{
    if (!has_room(queue)) {
        if (ticks == 0u) {
            return errQUEUE_FULL;
        }
        if (t_is_task) {
            die("blocking on a full queue is modelled for the test alone");
        }
        if (!test_waits(queue, has_room, ticks)) {
            return errQUEUE_FULL;
        }
    }
    if (queue->item_bytes > 0u) {
        const size_t slot = (queue->head + queue->count) % queue->length;
        memcpy(queue->items + slot * queue->item_bytes, item, queue->item_bytes);
    }
    queue->count++;
    return pdPASS;
}

BaseType_t xQueueOverwrite(QueueHandle_t queue, const void *item)
{
    if (queue->length != 1u) {
        die("only a queue of one is overwritten");
    }
    queue->count = 0u;
    return xQueueSend(queue, item, 0u);
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks)
{
    if (!has_item(queue) && ticks > 0u) {
        if (t_is_task) {
            block_task(queue, ticks);
        } else {
            (void)test_waits(queue, has_item, ticks);
        }
    }
    if (!has_item(queue)) {
        return pdFALSE;
    }
    if (queue->item_bytes > 0u) {
        memcpy(item, queue->items + queue->head * queue->item_bytes, queue->item_bytes);
    }
    queue->head = (queue->head + 1u) % queue->length;
    queue->count--;
    return pdTRUE;
}

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t queue)
{
    return (UBaseType_t)queue->count;
}

QueueHandle_t xQueueCreateWithCaps(UBaseType_t length, UBaseType_t item_bytes, UBaseType_t caps)
{
    (void)caps;
    return xQueueCreate(length, item_bytes);
}

void vQueueDelete(QueueHandle_t queue)
{
    heap_caps_free(queue->items);
    heap_caps_free(queue);
}

void vQueueDeleteWithCaps(QueueHandle_t queue)
{
    vQueueDelete(queue);
}

SemaphoreHandle_t xSemaphoreCreateBinary(void)
{
    return xQueueCreate(1u, 0u);
}

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    SemaphoreHandle_t mutex = xSemaphoreCreateBinary();
    (void)xSemaphoreGive(mutex);
    return mutex;
}

void vSemaphoreDelete(SemaphoreHandle_t semaphore)
{
    heap_caps_free(semaphore);
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    return xQueueSend(semaphore, NULL, 0u);
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks)
{
    return xQueueReceive(semaphore, NULL, ticks);
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t entry, const char *name, uint32_t stack_bytes,
                                   void *arg, UBaseType_t priority, TaskHandle_t *out,
                                   BaseType_t core)
{
    (void)name;
    (void)stack_bytes;
    (void)priority;
    (void)core;
    if (s.created || out != NULL) {
        die("one task, and nobody holds its handle");
    }
    if (s.no_memory) {
        return pdFALSE;
    }
    s.entry = entry;
    s.arg = arg;
    s.ended = false;
    s.waiting_on = NULL;
    if (pthread_create(&s.thread, NULL, task_thread, NULL) != 0) {
        return pdFALSE;
    }
    s.created = true;
    return pdPASS;
}

UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task)
{
    (void)task;
    return STACK_FREE_BYTES;
}

void vTaskDelete(TaskHandle_t task)
{
    if (!t_is_task || task != NULL) {
        die("a task ends itself alone");
    }
    s.ended = true;
    set_turn(TURN_TEST);
    pthread_exit(NULL);
}

void vTaskDelay(TickType_t ticks)
{
    if (!t_is_task) {
        die("the test does not sleep");
    }
    block_task(&s_nothing, ticks);
}

void fake_spinlock_take(portMUX_TYPE *lock)
{
    if (*lock != 0) {
        die("a spinlock taken twice");
    }
    *lock = 1;
}

void fake_spinlock_give(portMUX_TYPE *lock)
{
    *lock = 0;
}

void *heap_caps_malloc(size_t bytes, uint32_t caps)
{
    (void)caps;
    return s.no_memory ? NULL : allocate(bytes);
}

void *heap_caps_aligned_alloc(size_t alignment, size_t bytes, uint32_t caps)
{
    if (alignment > ALIGNMENT_MAX) {
        die("an alignment past calloc()'s");
    }
    return heap_caps_malloc(bytes, caps);
}

void heap_caps_free(void *p)
{
    if (p == NULL) {
        return;
    }
    for (size_t i = 0u; i < s.allocation_count; ++i) {
        if (s.allocations[i] == p) {
            s.allocations[i] = s.allocations[--s.allocation_count];
            free(p);
            return;
        }
    }
    die("freed twice, or never allocated");
}

size_t heap_caps_get_free_size(uint32_t caps)
{
    (void)caps;
    return HEAP_FREE_BYTES;
}

size_t heap_caps_get_minimum_free_size(uint32_t caps)
{
    return heap_caps_get_free_size(caps);
}

int64_t esp_timer_get_time(void)
{
    return (int64_t)s.clock->now_ms * US_PER_MS;
}

void esp_restart(void)
{
    if (!t_is_task) {
        die("the test restarts the board");
    }
    s.restarted = true;
    for (;;) {
        block_task(&s_nothing, portMAX_DELAY);
    }
}
