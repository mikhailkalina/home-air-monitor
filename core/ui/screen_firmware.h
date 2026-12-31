// SPDX-License-Identifier: Apache-2.0
//
// The page of the firmware (docs/adr/0067-firmware-over-the-network.md): which version runs, and a
// newer one if somebody has put one out in the home network, with a button that installs it. What
// comes then is ui/screen_firmware_update.h. What is said is ui/firmware_view.h's.

#ifndef HAC_CORE_UI_SCREEN_FIRMWARE_H
#define HAC_CORE_UI_SCREEN_FIRMWARE_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/firmware_view.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// What a tap at (x, y) asks for: what the header does, MENU_FIRMWARE_INSTALL where the page
// `offered` a version, or nothing.
menu_answer_t screen_firmware_answer(const look_t *look, bool offered, uint16_t x, uint16_t y);

// Repaints the whole of `fb`. `v` was built in the language of `look`.
void screen_firmware_render(framebuffer_t *fb, const look_t *look, const firmware_view_t *v);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_FIRMWARE_H
