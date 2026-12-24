// SPDX-License-Identifier: Apache-2.0
//
// mkdir() is POSIX.1 (not C11), and the mode below strict-C11-builds this
// project with CMAKE_C_EXTENSIONS OFF. On a glibc target, that can hide
// <sys/stat.h>'s declaration under -std=c11 unless a feature-test macro asks
// for it explicitly -- the same class of build failure host_time.c hit for
// clock_gettime()/nanosleep(). The macro has to be defined before the first
// system header this translation unit includes -- so before "adp_display_png.h"
// itself -- or it is too late. 200809L is POSIX.1-2008, the ordinary baseline
// mkdir needs; it is not a realtime-specific level like host_time.c's 199309L,
// so claiming it here is not claiming more than this file actually uses.
#define _POSIX_C_SOURCE 200809L

#include "adp_display_png.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "epd_emulation.h"
#include "epd_glass.h"
#include "epd_model.h"
#include "png_write.h"

#if defined(_WIN32)
#include <direct.h>
#define hac_mkdir(path) _mkdir(path)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define hac_mkdir(path) mkdir((path), 0755)
#endif

static adp_display_png_t *self_of(port_display_t *port)
{
    return (adp_display_png_t *)port->impl;
}

static framebuffer_t *png_get_framebuffer(port_display_t *port)
{
    return &self_of(port)->fb;
}

static void png_assume_shown(port_display_t *port)
{
    adp_display_png_t *d = self_of(port);
    epd_glass_assume_shown(&d->glass, &d->fb);
}

// The whole panel every time, not just the flushed rectangle, and from the glass, not
// from the framebuffer: a frame is the picture a person would be looking at.
static bool write_frame(const adp_display_png_t *d, const char *path)
{
    const size_t count = (size_t)d->glass.width * (size_t)d->glass.height;
    uint8_t *grey = malloc(count);
    if (grey == NULL) {
        return false;
    }
    for (size_t i = 0u; i < count; ++i) {
        grey[i] = d->level_grey[d->glass.shown[i] & 0x0Fu];
    }
    const bool ok = png_write_gray8(path, grey, d->glass.width, d->glass.height);
    free(grey);
    return ok;
}

static hal_status_t png_flush(port_display_t *port, const rect_t *area, refresh_mode_t mode)
{
    adp_display_png_t *d = self_of(port);

    epd_flush_t flush;
    epd_model_flush(&d->model, area, mode, &d->fb, d->glass.believed, &flush);
    epd_model_log(&d->model, &flush);
    epd_glass_transfer(&d->glass, &d->fb, &flush);

    framebuffer_reset_dirty(&d->fb);

    if (!d->write_frames) {
        return HAL_OK;
    }

    char path[600];
    snprintf(path, sizeof(path), "%s/frame_%04u.png", d->out_dir, d->frame_index);

    if (!write_frame(d, path)) {
        fprintf(stderr, "[epd] failed to write %s\n", path);
        return HAL_ERR_IO;
    }
    printf("[epd] wrote %s\n", path);
    d->frame_index++;
    return HAL_OK;
}

hal_status_t adp_display_png_init(adp_display_png_t *d, uint16_t width, uint16_t height,
                                  const char *out_dir)
{
    memset(d, 0, sizeof(*d));

    const size_t fb_size = framebuffer_required_size(width, height, PIXFMT_GRAY4);

    d->pixels = calloc(1u, fb_size);
    if (d->pixels == NULL || !epd_glass_init(&d->glass, width, height)) {
        adp_display_png_deinit(d);
        return HAL_ERR_NO_MEM;
    }
    for (uint8_t level = 0u; level < 16u; ++level) {
        d->level_grey[level] = epd_level_display_grey(level);
    }

    framebuffer_init(&d->fb, d->pixels, fb_size, width, height, PIXFMT_GRAY4);
    epd_model_init(&d->model, width, height, EPD_SIM_MAX_PARTIAL_REFRESHES_BEFORE_FULL);

    if (out_dir != NULL && out_dir[0] != '\0') {
        if (strlen(out_dir) >= sizeof(d->out_dir)) {
            adp_display_png_deinit(d);
            return HAL_ERR_INVALID_ARG;
        }
        strcpy(d->out_dir, out_dir);

        // An existing directory is the normal case, so a failure here is only
        // fatal if the directory is still not usable afterwards.
        (void)hac_mkdir(d->out_dir);

        char probe[600];
        snprintf(probe, sizeof(probe), "%s/.frames", d->out_dir);
        FILE *f = fopen(probe, "wb");
        if (f == NULL) {
            fprintf(stderr, "[epd] cannot write into %s\n", d->out_dir);
            adp_display_png_deinit(d);
            return HAL_ERR_IO;
        }
        fclose(f);
        remove(probe);

        d->write_frames = true;
    }

    d->port.width = width;
    d->port.height = height;
    d->port.format = PIXFMT_GRAY4;
    d->port.min_full_refresh_interval_ms = EPD_SIM_MIN_FULL_REFRESH_INTERVAL_MS;
    d->port.max_partial_refreshes_before_full = EPD_SIM_MAX_PARTIAL_REFRESHES_BEFORE_FULL;
    d->port.get_framebuffer = png_get_framebuffer;
    d->port.flush = png_flush;
    d->port.assume_shown = png_assume_shown;
    d->port.impl = d;

    return HAL_OK;
}

port_display_t *adp_display_png_port(adp_display_png_t *d)
{
    return &d->port;
}

void adp_display_png_restart(adp_display_png_t *d)
{
    memset(d->pixels, 0, d->fb.pixels_size);
    framebuffer_reset_dirty(&d->fb);
    epd_glass_driver_restarts(&d->glass);
}

void adp_display_png_deinit(adp_display_png_t *d)
{
    free(d->pixels);
    d->pixels = NULL;
    epd_glass_deinit(&d->glass);
}
