// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h), the page of the look (core/ui/screen_look.h) and that of the
// languages (core/ui/screen_languages.h) at the panel's real 960x540, byte-compared against
// tests/golden/screen_menu*.bin, screen_look*.bin and screen_languages*.bin: with the default
// look, with another option chosen on each line, and in another language.

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/view_model.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

// A battery's device, its last report delivered.
static const vm_signs_t k_signs = {.battery = {.percent = "87", .bars = 3u},
                                   .wifi = VM_WIFI_STRONG,
                                   .broker = VM_BROKER_SENT,
                                   .touch = TOUCH_WORKS};

// The version as the board has it from git.
static void draw_menu(framebuffer_t *fb, const look_t *look)
{
    screen_menu_render(fb, look, &k_signs, "f47154f-dirty");
}

static void draw_look(framebuffer_t *fb, const look_t *look)
{
    screen_look_render(fb, look, &k_signs);
}

static void draw_languages(framebuffer_t *fb, const look_t *look)
{
    screen_languages_render(fb, look, &k_signs);
}

static void render(void (*draw)(framebuffer_t *fb, const look_t *look), const look_t *look,
                   const char *name)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    draw(&fb, look);
    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static void the_menu_and_what_is_chosen(void)
{
    look_t look = look_default();
    render(draw_menu, &look, "screen_menu");
    render(draw_look, &look, "screen_look");
    look.chosen[LOOK_LAYOUT] = LAYOUT_CLIMATE;
    look.chosen[LOOK_STYLE] = STYLE_LINES;
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    render(draw_look, &look, "screen_look_chosen");
}

static void in_the_language_that_is_chosen(void)
{
    look_t look = look_default();
    render(draw_languages, &look, "screen_languages");
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_UKRAINIAN;
    look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;
    render(draw_menu, &look, "screen_menu_ukrainian");
    render(draw_look, &look, "screen_look_ukrainian");
    render(draw_languages, &look, "screen_languages_ukrainian");
}

int main(void)
{
    HAC_RUN(the_menu_and_what_is_chosen);
    HAC_RUN(in_the_language_that_is_chosen);
    return hac_test_summary();
}
