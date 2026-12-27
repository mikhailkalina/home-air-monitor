// SPDX-License-Identifier: Apache-2.0

#include "event_loop.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define EVENT_LOOP_TAG "event_loop"

#define EVENT_LOOP_QUEUE_DEPTH 8u

// CHOICE: settings typed at the console and not taken yet; the pump comes for them
// within a redraw.
#define EVENT_LOOP_SETTINGS_DEPTH 4u

// Room for any setting's text, "600" and "off" the longest.
#define EVENT_LOOP_SETTING_TEXT_MAX 8u

// CHOICE: how long the card's task waits for a milestone of an update to be
// drawn. A full refresh under way when it is posted and the milestone's own,
// 3.9 s each at their longest during an update (2026-10-23), fit in twice over.
#define EVENT_LOOP_MILESTONE_WAIT_MS 15000u

// Why the pump was woken before its deadline. It makes no difference to what
// it does -- the core looks at everything -- and what happened waits in its
// port, with its own time.
typedef enum {
    PUMP_EVENT_INPUT = 1,
    PUMP_EVENT_NETWORK,
    PUMP_EVENT_USB,
    PUMP_EVENT_TIME,
    PUMP_EVENT_UPDATE,
    PUMP_EVENT_SETTINGS,
} pump_event_t;

typedef struct {
    setting_t setting;
    char text[EVENT_LOOP_SETTING_TEXT_MAX];
} asked_setting_t;

typedef struct {
    event_loop_deps_t deps;
    QueueHandle_t queue;
    QueueHandle_t update_queue;  // one producer: the card's task
    SemaphoreHandle_t update_done;
    bool update_unanswered;        // the card's task's: the last milestone was given up on
    QueueHandle_t settings_queue;  // one producer: the console's
    QueueHandle_t settings_now;    // one item, the settings in force: the console looks at it

    // The least free stack this task has had, in bytes, as last logged.
    uint32_t stack_free_min_bytes;
} event_loop_state_t;

// Outlives pump_task, which never returns. At file scope for the posts, which
// other tasks call.
static event_loop_state_t s_state;

static uint32_t wait_ms_until(uint64_t wake_at_ms, uint64_t now_ms)
{
    if (wake_at_ms <= now_ms) {
        return 0u;
    }
    const uint64_t wait = wake_at_ms - now_ms;  // NO_DEADLINE lands here too, and is clamped
    return (wait < EVENT_LOOP_LONGEST_WAIT_MS) ? (uint32_t)wait : EVENT_LOOP_LONGEST_WAIT_MS;
}

// The task's least free stack so far, logged at INFO each time it reaches a
// new low -- so the figure the stack size is chosen from is in the ordinary
// boot log, and a quiet run adds no lines once it has settled.
// uxTaskGetStackHighWaterMark() counts StackType_t, which ESP-IDF's Xtensa
// port defines as uint8_t (portmacro.h): bytes, not 32-bit words.
static void log_stack_low(event_loop_state_t *s)
{
    const uint32_t free_bytes = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
    if (free_bytes >= s->stack_free_min_bytes) {
        return;
    }
    s->stack_free_min_bytes = free_bytes;
    const log_field_t fields[] = {log_u64("stack_free_min_bytes", free_bytes)};
    port_log_write(s->deps.log, LOG_LEVEL_INFO, EVENT_LOOP_TAG, "stack low-water mark", fields, 1u);
}

// Each alone, on top of the settings in force: the other may have changed since the console
// saw it.
static void take_settings(event_loop_state_t *s)
{
    asked_setting_t asked;
    while (xQueueReceive(s->settings_queue, &asked, 0) == pdTRUE) {
        settings_t settings = s->deps.core->duty.settings;
        if (settings_set(&settings, asked.setting, asked.text, strlen(asked.text))) {
            (void)app_core_change_settings(s->deps.core, &settings);
        }
    }
}

// One pass, and how long to wait after it.
static uint32_t pass(event_loop_state_t *s)
{
    if (s->deps.alive != NULL) {
        s->deps.alive(s->deps.alive_ctx);
    }

    take_settings(s);
    firmware_update_progress_t progress;
    const bool milestone = xQueueReceive(s->update_queue, &progress, 0) == pdTRUE;
    if (milestone) {
        app_core_firmware_update(s->deps.core, &progress);
    }
    const uint64_t wake_at = app_core_step(s->deps.core);
    (void)xQueueOverwrite(s->settings_now, &s->deps.core->duty.settings);
    if (milestone) {
        // The panel is idle, so the updater may erase and write its next
        // portion -- whether or not the milestone reached the glass.
        (void)xSemaphoreGive(s->update_done);
    }
    const uint32_t wait_ms = wait_ms_until(wake_at, s->deps.clock->now_ms(s->deps.clock));

    log_stack_low(s);
    const log_field_t fields[] = {
        log_u64("wait_ms", wait_ms),
        log_u64("failures", s->deps.core->failures),
    };
    port_log_write(s->deps.log, LOG_LEVEL_DEBUG, EVENT_LOOP_TAG, "tick", fields,
                   sizeof(fields) / sizeof(fields[0]));
    return wait_ms;
}

// `wait_ms` less what the composition slept of it. Not with something posted: it is looked
// at first.
static uint32_t rest(event_loop_state_t *s, uint32_t wait_ms)
{
    if (s->deps.rest == NULL || uxQueueMessagesWaiting(s->queue) > 0u) {
        return wait_ms;
    }
    return s->deps.rest(s->deps.rest_ctx, wait_ms);
}

static void pump_task(void *arg)
{
    event_loop_state_t *s = (event_loop_state_t *)arg;
    s->stack_free_min_bytes = UINT32_MAX;

    for (;;) {
        // At least one tick is always waited: a deadline that is "due now" at
        // every pass would otherwise spin this task at 100% CPU and starve the
        // idle task.
        const TickType_t ticks = pdMS_TO_TICKS(rest(s, pass(s)));
        pump_event_t ignored;
        (void)xQueueReceive(s->queue, &ignored, (ticks > 0u) ? ticks : (TickType_t)1u);
    }
}

bool event_loop_start(const event_loop_deps_t *deps, uint32_t stack_bytes, int priority,
                      int core_id)
{
    memset(&s_state, 0, sizeof(s_state));
    s_state.deps = *deps;
    s_state.queue = xQueueCreate(EVENT_LOOP_QUEUE_DEPTH, sizeof(pump_event_t));
    if (s_state.queue == NULL) {
        // pump_task calls xQueueReceive() on this handle every pass; a NULL
        // handle there is worse than never starting the task at all.
        port_log_write(deps->log, LOG_LEVEL_ERROR, EVENT_LOOP_TAG, "xQueueCreate failed", NULL, 0u);
        return false;
    }

    s_state.update_queue = xQueueCreate(1u, sizeof(firmware_update_progress_t));
    s_state.update_done = xSemaphoreCreateBinary();
    s_state.settings_queue = xQueueCreate(EVENT_LOOP_SETTINGS_DEPTH, sizeof(asked_setting_t));
    s_state.settings_now = xQueueCreate(1u, sizeof(settings_t));
    if (s_state.update_queue == NULL || s_state.update_done == NULL ||
        s_state.settings_queue == NULL || s_state.settings_now == NULL) {
        port_log_write(deps->log, LOG_LEVEL_ERROR, EVENT_LOOP_TAG,
                       "could not create what the other tasks hand over in", NULL, 0u);
        return false;
    }

    (void)xQueueOverwrite(s_state.settings_now, &deps->core->duty.settings);

    // xTaskCreatePinnedToCore's stack-size parameter is in BYTES on every
    // ESP-IDF FreeRTOS port (unlike vanilla FreeRTOS, where it is in words of
    // StackType_t) -- passed through unconverted on purpose.
    const BaseType_t created =
        xTaskCreatePinnedToCore(pump_task, "hac_pump", stack_bytes, &s_state, (UBaseType_t)priority,
                                NULL, (BaseType_t)core_id);

    // A failure here (heap exhaustion sizing the stack, most plausibly) would
    // otherwise be a silent hang: app_main() returns, no pump ever runs, and
    // nothing explains why.
    if (created != pdPASS) {
        const log_field_t fields[] = {log_i64("result", (int64_t)created)};
        port_log_write(deps->log, LOG_LEVEL_ERROR, EVENT_LOOP_TAG, "xTaskCreatePinnedToCore failed",
                       fields, 1u);
        return false;
    }
    return true;
}

static void post(pump_event_t event)
{
    if (s_state.queue == NULL) {
        return;
    }
    (void)xQueueSend(s_state.queue, &event, 0);
}

void event_loop_post_input(void)
{
    post(PUMP_EVENT_INPUT);
}

void event_loop_post_network(void)
{
    post(PUMP_EVENT_NETWORK);
}

void event_loop_post_usb(void)
{
    post(PUMP_EVENT_USB);
}

void event_loop_post_time(void)
{
    post(PUMP_EVENT_TIME);
}

bool event_loop_change_setting(setting_t setting, const char *text)
{
    asked_setting_t asked = {.setting = setting};
    const size_t len = strlen(text);
    if (s_state.settings_queue == NULL || len >= sizeof(asked.text)) {
        return false;
    }
    memcpy(asked.text, text, len);
    if (xQueueSend(s_state.settings_queue, &asked, 0) != pdPASS) {
        return false;
    }
    post(PUMP_EVENT_SETTINGS);
    return true;
}

bool event_loop_settings(settings_t *out)
{
    return s_state.settings_now != NULL && xQueuePeek(s_state.settings_now, out, 0) == pdTRUE;
}

// The card's task is the only caller. The queue holds one milestone, and a
// newer one takes the place of one the pump has not come for.
void event_loop_firmware_update(const firmware_update_progress_t *progress)
{
    event_loop_state_t *s = &s_state;
    if (xSemaphoreTake(s->update_done, 0) == pdTRUE) {
        s->update_unanswered = false;  // late, but the pump is back
    }
    (void)xQueueOverwrite(s->update_queue, progress);
    post(PUMP_EVENT_UPDATE);
    const TickType_t wait = s->update_unanswered ? 0 : pdMS_TO_TICKS(EVENT_LOOP_MILESTONE_WAIT_MS);
    if (xSemaphoreTake(s->update_done, wait) != pdTRUE) {
        s->update_unanswered = true;
    }
}
