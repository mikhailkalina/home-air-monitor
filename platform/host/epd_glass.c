// SPDX-License-Identifier: Apache-2.0

#include "epd_glass.h"

#include <stdlib.h>
#include <string.h>

static size_t pixel_count(const epd_glass_t *g)
{
    return (size_t)g->width * (size_t)g->height;
}

bool epd_glass_init(epd_glass_t *g, uint16_t width, uint16_t height)
{
    memset(g, 0, sizeof(*g));
    g->width = width;
    g->height = height;
    g->shown = malloc(pixel_count(g));
    g->believed = malloc(pixel_count(g));
    g->undriven = calloc(pixel_count(g), 1u);
    if (g->shown == NULL || g->believed == NULL || g->undriven == NULL) {
        epd_glass_deinit(g);
        return false;
    }
    memset(g->shown, EPD_MODEL_GRAY4_WHITE, pixel_count(g));
    epd_glass_driver_restarts(g);
    return true;
}

void epd_glass_deinit(epd_glass_t *g)
{
    free(g->shown);
    free(g->believed);
    free(g->undriven);
    memset(g, 0, sizeof(*g));
}

void epd_glass_transfer(epd_glass_t *g, const framebuffer_t *fb, const epd_flush_t *f)
{
    const bool all = (f->performed == REFRESH_FULL || f->performed == REFRESH_CLEAR);
    for (uint32_t y = f->area.y; y < (uint32_t)f->area.y + f->area.h; ++y) {
        for (uint32_t x = f->area.x; x < (uint32_t)f->area.x + f->area.w; ++x) {
            const size_t i = (size_t)y * g->width + x;
            const uint8_t next = (f->performed == REFRESH_CLEAR)
                                     ? (uint8_t)EPD_MODEL_GRAY4_WHITE
                                     : framebuffer_get_pixel(fb, (int32_t)x, (int32_t)y);
            if (all || next != g->believed[i]) {
                g->shown[i] = next;
                g->undriven[i] = 0u;
            } else if (g->undriven[i] < UINT8_MAX) {
                g->undriven[i]++;
            }
            g->believed[i] = next;
        }
    }
}

void epd_glass_assume_shown(epd_glass_t *g, const framebuffer_t *fb)
{
    for (uint32_t y = 0u; y < g->height; ++y) {
        for (uint32_t x = 0u; x < g->width; ++x) {
            g->believed[(size_t)y * g->width + x] =
                framebuffer_get_pixel(fb, (int32_t)x, (int32_t)y);
        }
    }
}

void epd_glass_driver_restarts(epd_glass_t *g)
{
    memset(g->believed, EPD_MODEL_GRAY4_WHITE, pixel_count(g));
}
