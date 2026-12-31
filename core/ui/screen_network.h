// SPDX-License-Identifier: Apache-2.0
//
// The page of the network and the broker (docs/adr/0066-the-network-set-up-from-a-phone.md): which
// they are and how it goes with them, and a button for whoever wants to give others. And the page
// that button opens: how a phone joins the device, which is a network of its own while that page
// is up, by its name and password or by a code for the camera, and where the form is that it shows
// (ui/setup_form.h). What is said is ui/network_view.h's.

#ifndef HAC_CORE_UI_SCREEN_NETWORK_H
#define HAC_CORE_UI_SCREEN_NETWORK_H

#include <stdint.h>

#include "config/look.h"
#include "domain/network.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"
#include "ui/network_view.h"

#ifdef __cplusplus
extern "C" {
#endif

// For a 960x540 frame: where the code is, and how large a module of it. Public for the tests, as
// is how far what stands beside it may go.
#define SCREEN_NETWORK_CODE_X 688
#define SCREEN_NETWORK_CODE_Y 112
#define SCREEN_NETWORK_MODULE_PX 8

// What a tap at (x, y) asks for: MENU_NETWORK_SETUP, what the header does, or nothing.
menu_answer_t screen_network_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`. `v` was built in the language of `look`.
void screen_network_render(framebuffer_t *fb, const look_t *look, const network_view_t *v);

// The setup: MENU_NETWORK for the button of that name in the header and for "Cancel", which is
// there until something is kept.
menu_answer_t screen_network_setup_answer(const look_t *look, network_setup_state_t state,
                                          uint16_t x, uint16_t y);
void screen_network_setup_render(framebuffer_t *fb, const look_t *look,
                                 const network_setup_t *setup);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_NETWORK_H
