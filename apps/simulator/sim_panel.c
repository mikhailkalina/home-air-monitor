// SPDX-License-Identifier: Apache-2.0

#include "sim_panel.h"

#include <stdio.h>
#include <string.h>

#include "hal_status.h"

// Room for what --taps can say is wrong.
#define SIM_TAPS_ERROR_MAX 160u

static bool next_event(sim_panel_t *p, input_event_t *out)
{
    port_input_t *script = adp_input_script_port(&p->script);
    if (script->poll(script, out)) {
        return true;
    }
#ifdef HAC_SIM_GUI
    if (p->window != NULL) {
        port_input_t *mouse = adp_input_sdl_port(&p->mouse);
        return mouse->poll(mouse, out);
    }
#endif
    return false;
}

static bool poll(port_input_t *self, input_event_t *out)
{
    sim_panel_t *p = self->impl;
    if (!next_event(p, out)) {
        return false;
    }
    if (out->kind != INPUT_TOUCH_MOVE) {
        printf("[input] %s at %u,%u t=%llu ms\n", (out->kind == INPUT_TOUCH_DOWN) ? "down" : "up",
               out->x, out->y, (unsigned long long)out->ts_ms);
    }
    return true;
}

static bool load_script(sim_panel_t *p, const char *taps, const port_clock_t *clock)
{
    adp_input_script_init(&p->script, clock);
    if (taps == NULL) {
        return true;
    }
    char err[SIM_TAPS_ERROR_MAX];
    if (adp_input_script_add_taps(&p->script, taps, (uint16_t)SIM_PANEL_WIDTH,
                                  (uint16_t)SIM_PANEL_HEIGHT, err, sizeof(err)) != HAL_OK) {
        fprintf(stderr, "--taps: %s\n", err);
        return false;
    }
    return true;
}

static bool start_headless(sim_panel_t *p, const sim_args_t *args)
{
    const hal_status_t st = adp_display_png_init(&p->png, (uint16_t)SIM_PANEL_WIDTH,
                                                 (uint16_t)SIM_PANEL_HEIGHT, args->frames_dir);
    if (st != HAL_OK) {
        fprintf(stderr, "cannot start the headless display (status %d)\n", (int)st);
        return false;
    }
    p->png_started = true;
    p->display = adp_display_png_port(&p->png);
    p->model = &p->png.model;
    return true;
}

static bool start_window(sim_panel_t *p, const sim_args_t *args, const port_clock_t *clock)
{
#ifdef HAC_SIM_GUI
    p->window = adp_display_sdl_create((uint16_t)SIM_PANEL_WIDTH, (uint16_t)SIM_PANEL_HEIGHT,
                                       args->zoom, args->time_scale);
    if (p->window == NULL) {
        return false;
    }
    p->display = adp_display_sdl_port(p->window);
    p->model = adp_display_sdl_model(p->window);
    adp_input_sdl_init(&p->mouse, (uint16_t)SIM_PANEL_WIDTH, (uint16_t)SIM_PANEL_HEIGHT, args->zoom,
                       clock);
    return true;
#else
    (void)p;
    (void)args;
    (void)clock;
    fprintf(stderr,
            "this build has no window: it was configured with SIM_GUI=OFF, or SDL2 was not\n"
            "found. Re-run with --headless (and --frames <dir> to save the screens).\n");
    return false;
#endif
}

int sim_panel_start(sim_panel_t *p, const sim_args_t *args, const port_clock_t *clock)
{
    memset(p, 0, sizeof(*p));
    p->input.poll = poll;
    p->input.impl = p;
    if (!load_script(p, args->taps, clock)) {
        return 2;
    }
    const bool started = args->headless ? start_headless(p, args) : start_window(p, args, clock);
    return started ? 0 : 1;
}

uint64_t sim_panel_next_touch_ms(const sim_panel_t *p)
{
    return adp_input_script_next_ms(&p->script);
}

void sim_panel_restart(sim_panel_t *p)
{
#ifdef HAC_SIM_GUI
    if (p->window != NULL) {
        adp_display_sdl_restart(p->window);
    }
#endif
    if (p->png_started) {
        adp_display_png_restart(&p->png);
    }
}

void sim_panel_drop_touches(sim_panel_t *p)
{
    input_event_t ev;
    while (next_event(p, &ev)) {
        if (ev.kind == INPUT_TOUCH_DOWN) {
            printf("[input] a touch at %u,%u t=%llu ms: the device is asleep\n", ev.x, ev.y,
                   (unsigned long long)ev.ts_ms);
        }
    }
}

bool sim_panel_present(sim_panel_t *p)
{
#ifdef HAC_SIM_GUI
    if (p->window != NULL) {
        adp_display_sdl_present(p->window);
        return !adp_input_sdl_quit_requested(&p->mouse);
    }
#endif
    (void)p;
    return true;
}

void sim_panel_close(sim_panel_t *p)
{
#ifdef HAC_SIM_GUI
    if (p->window != NULL) {
        adp_display_sdl_destroy(p->window);
        p->window = NULL;
    }
#endif
    if (p->png_started) {
        adp_display_png_deinit(&p->png);
        p->png_started = false;
    }
}
