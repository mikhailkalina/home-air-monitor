// SPDX-License-Identifier: Apache-2.0
//
// The simulator's panel and its touch: a window whose clicks are taps, or with
// --headless PNG frames; and --taps' script in either
// (docs/adr/0025-touch-input-gt911.md). One port_display and one port_input,
// whichever it is.
//
// hac_platform_host_gui exists only when SIM_GUI is ON and SDL2 was found: a
// build without it has only the headless one, and says so.

#ifndef HAC_APPS_SIMULATOR_SIM_PANEL_H
#define HAC_APPS_SIMULATOR_SIM_PANEL_H

#include <stdbool.h>
#include <stdint.h>

#include "adp_display_png.h"
#include "adp_input_script.h"
#include "epd_model.h"
#include "port_clock.h"
#include "port_display.h"
#include "port_input.h"
#include "sim_args.h"

#ifdef HAC_SIM_GUI
#include "adp_display_sdl.h"
#include "adp_input_sdl.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    port_display_t *display;
    const epd_model_t *model;  // the e-paper behind it: how long a flush takes
    port_input_t input;        // the script's events, then the window's; each printed

    adp_input_script_t script;
    adp_display_png_t png;
    bool png_started;
#ifdef HAC_SIM_GUI
    adp_display_sdl_t *window;
    adp_input_sdl_t mouse;
#endif
} sim_panel_t;

// `clock` stamps the touches. Returns 0, or, having said why, the process's
// exit status: 2 for a script it cannot read, 1 for a panel it cannot start.
int sim_panel_start(sim_panel_t *p, const sim_args_t *args, const port_clock_t *clock);

// When the script's next touch falls due; ADP_INPUT_SCRIPT_NO_EVENT for never.
uint64_t sim_panel_next_touch_ms(const sim_panel_t *p);

// The chip has just booted, from a deep sleep: the panel's driver starts again, the
// picture on the glass is as it was.
void sim_panel_restart(sim_panel_t *p);

// The touches made until now go nowhere: the device is asleep, its touch controller
// too (docs/phase-5-plan.md).
void sim_panel_drop_touches(sim_panel_t *p);

// Keeps the window up to date; false once it has been closed. Headless: true.
bool sim_panel_present(sim_panel_t *p);

void sim_panel_close(sim_panel_t *p);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_PANEL_H
