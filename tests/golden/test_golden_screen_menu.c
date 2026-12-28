// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h) at the panel's real 960x540, byte-compared against
// tests/golden/screen_menu*.bin: with the default look, and with another option chosen on
// each line.

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/screen_menu.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

static void render(const look_t *look, const char *name)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    screen_menu_render(&fb, look);
    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static void the_menu_and_what_is_chosen(void)
{
    look_t look = look_default();
    render(&look, "screen_menu");
    look.chosen[LOOK_LAYOUT] = LAYOUT_CLIMATE;
    look.chosen[LOOK_STYLE] = STYLE_LINES;
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    render(&look, "screen_menu_chosen");
}

int main(void)
{
    HAC_RUN(the_menu_and_what_is_chosen);
    return hac_test_summary();
}
