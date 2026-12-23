// SPDX-License-Identifier: Apache-2.0

#include "app/redraw_hold.h"

bool redraw_hold_step(redraw_hold_t *h, uint64_t now_ms, uint64_t sensors_due_ms, uint32_t max_ms)
{
    const uint64_t since_ms = h->holding ? h->since_ms : now_ms;
    const uint64_t until_ms = since_ms + max_ms;
    if (now_ms >= until_ms || sensors_due_ms > until_ms) {
        return false;  // still held, if it was, until redraw_hold_end() says how long
    }
    h->holding = true;
    h->since_ms = since_ms;
    return true;
}

uint64_t redraw_hold_until(const redraw_hold_t *h, uint32_t max_ms)
{
    return h->holding ? h->since_ms + max_ms : 0u;
}

uint32_t redraw_hold_end(redraw_hold_t *h, uint64_t now_ms)
{
    const uint32_t held_ms = h->holding ? (uint32_t)(now_ms - h->since_ms) : 0u;
    h->holding = false;
    h->since_ms = 0u;
    return held_ms;
}
