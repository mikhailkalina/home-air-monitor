// SPDX-License-Identifier: Apache-2.0
//
// platform/host/epd_glass.c, and the headless display over it: what stays on the
// emulated glass when the chip behind it has slept and its driver has forgotten what
// it drew (docs/adr/0051-what-survives-a-deep-sleep.md).

#include "epd_glass.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "adp_display_png.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "port_display.h"

#define W 16u
#define H 8u
#define WHITE 0x0Fu
#define BLACK 0x00u
#define GREY 0x07u

static uint8_t g_pixels[W / 2u * H];

static framebuffer_t frame_of(uint8_t level)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), W, H, PIXFMT_GRAY4);
    framebuffer_clear(&fb, level);
    return fb;
}

static epd_flush_t flushed(refresh_mode_t mode, rect_t area)
{
    epd_flush_t f;
    memset(&f, 0, sizeof(f));
    f.performed = mode;
    f.area = area;
    return f;
}

static const rect_t ALL = {0u, 0u, W, H};

static size_t count(const uint8_t *plane, uint8_t level)
{
    size_t n = 0u;
    for (size_t i = 0u; i < (size_t)W * H; ++i) {
        n += (plane[i] == level) ? 1u : 0u;
    }
    return n;
}

static void a_new_panel_is_white_and_known_to_be(void)
{
    epd_glass_t g;
    HAC_CHECK(epd_glass_init(&g, W, H));
    HAC_CHECK_EQ_U64(count(g.shown, WHITE), W * H);
    HAC_CHECK_EQ_U64(count(g.believed, WHITE), W * H);
    epd_glass_deinit(&g);
}

static void a_partial_refresh_drives_what_differs_and_ages_the_rest(void)
{
    epd_glass_t g;
    HAC_CHECK(epd_glass_init(&g, W, H));
    framebuffer_t fb = frame_of(WHITE);
    framebuffer_set_pixel(&fb, 3, 2, BLACK);
    framebuffer_set_pixel(&fb, 12, 2, BLACK);  // outside the area
    const epd_flush_t f = flushed(REFRESH_PARTIAL, (rect_t){0u, 0u, 8u, 4u});
    epd_glass_transfer(&g, &fb, &f);
    HAC_CHECK_EQ_U64(count(g.shown, BLACK), 1u);
    HAC_CHECK_EQ_INT(g.shown[2u * W + 3u], BLACK);
    HAC_CHECK_EQ_INT(g.undriven[2u * W + 3u], 0);
    HAC_CHECK_EQ_INT(g.undriven[0], 1);
    HAC_CHECK_EQ_INT(g.undriven[12], 0);  // nobody passed over it
    epd_glass_deinit(&g);
}

static void a_full_refresh_and_a_clear_need_no_belief(void)
{
    epd_glass_t g;
    HAC_CHECK(epd_glass_init(&g, W, H));
    framebuffer_t fb = frame_of(GREY);
    const epd_flush_t full = flushed(REFRESH_FULL, ALL);
    epd_glass_transfer(&g, &fb, &full);
    epd_glass_driver_restarts(&g);
    fb = frame_of(WHITE);
    epd_glass_transfer(&g, &fb, &full);
    HAC_CHECK_EQ_U64(count(g.shown, WHITE), W * H);

    fb = frame_of(GREY);
    epd_glass_transfer(&g, &fb, &full);
    epd_glass_driver_restarts(&g);
    const epd_flush_t clear = flushed(REFRESH_CLEAR, ALL);
    epd_glass_transfer(&g, &fb, &clear);
    HAC_CHECK_EQ_U64(count(g.shown, WHITE), W * H);  // whatever the framebuffer holds
    HAC_CHECK_EQ_U64(count(g.believed, WHITE), W * H);
    epd_glass_deinit(&g);
}

// The mistake this is here to show: after a sleep the driver takes the glass for
// white, sees a white frame as nothing to do, and the old picture stays.
static void a_wrong_belief_leaves_the_old_ink(void)
{
    epd_glass_t g;
    HAC_CHECK(epd_glass_init(&g, W, H));
    framebuffer_t fb = frame_of(BLACK);
    const epd_flush_t partial = flushed(REFRESH_PARTIAL, ALL);
    epd_glass_transfer(&g, &fb, &partial);
    HAC_CHECK_EQ_U64(count(g.shown, BLACK), W * H);

    epd_glass_driver_restarts(&g);
    HAC_CHECK_EQ_U64(count(g.shown, BLACK), W * H);
    fb = frame_of(WHITE);
    epd_glass_transfer(&g, &fb, &partial);
    HAC_CHECK_EQ_U64(count(g.shown, BLACK), W * H);

    // And told what is there, it drives every pixel of it.
    epd_glass_driver_restarts(&g);
    fb = frame_of(BLACK);
    epd_glass_assume_shown(&g, &fb);
    fb = frame_of(WHITE);
    epd_glass_transfer(&g, &fb, &partial);
    HAC_CHECK_EQ_U64(count(g.shown, WHITE), W * H);
    epd_glass_deinit(&g);
}

static void the_headless_display_keeps_its_picture_through_a_restart(void)
{
    static adp_display_png_t d;
    HAC_CHECK_EQ_INT(adp_display_png_init(&d, W, H, NULL), HAL_OK);
    port_display_t *port = adp_display_png_port(&d);
    framebuffer_t *fb = port->get_framebuffer(port);
    framebuffer_clear(fb, GREY);
    HAC_CHECK_EQ_INT(port->flush(port, NULL, REFRESH_FULL), HAL_OK);

    adp_display_png_restart(&d);
    fb = port->get_framebuffer(port);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(fb, 0, 0), 0);  // the frame is gone
    HAC_CHECK_EQ_U64(count(d.glass.shown, GREY), W * H);   // the picture is not

    framebuffer_clear(fb, GREY);
    port->assume_shown(port);
    framebuffer_clear(fb, WHITE);
    HAC_CHECK_EQ_INT(port->flush(port, &ALL, REFRESH_PARTIAL), HAL_OK);
    HAC_CHECK_EQ_U64(count(d.glass.shown, WHITE), W * H);
    adp_display_png_deinit(&d);
}

int main(void)
{
    HAC_RUN(a_new_panel_is_white_and_known_to_be);
    HAC_RUN(a_partial_refresh_drives_what_differs_and_ages_the_rest);
    HAC_RUN(a_full_refresh_and_a_clear_need_no_belief);
    HAC_RUN(a_wrong_belief_leaves_the_old_ink);
    HAC_RUN(the_headless_display_keeps_its_picture_through_a_restart);
    return hac_test_summary();
}
