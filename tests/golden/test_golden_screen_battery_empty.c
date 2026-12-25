// SPDX-License-Identifier: Apache-2.0

#include <stdint.h>

#include "domain/civil_time.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/screen_battery_empty.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

#define SINCE_MS 1798207500000u  // 2026-12-25T14:05:00Z

static void render(uint64_t since_wall_ms, const char *name)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    const time_zone_t zone = time_zone_eu(120);
    screen_battery_empty_render(&fb, since_wall_ms, &zone);
    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static void the_last_frame_with_a_time_and_without(void)
{
    render(SINCE_MS, "screen_battery_empty");
    render(0u, "screen_battery_empty_no_time");
}

int main(void)
{
    HAC_RUN(the_last_frame_with_a_time_and_without);
    return hac_test_summary();
}
