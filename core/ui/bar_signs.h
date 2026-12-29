// SPDX-License-Identifier: Apache-2.0
//
// The five signs at the right of the home screen's bar and of the header of the menu and its pages
// (docs/adr/0057-the-home-screen-in-icons.md, docs/adr/0058-the-menu-and-the-look.md): what the
// device is to a PC, whether touch works, the way to Home Assistant, the Wi-Fi and the battery.
// Each has one place, the same on every screen that has them, whatever it says and the others say:
// a change of one drives its own pixels and nothing else, and none moves as the menu opens.
//
// What each says is decided in ui/view_model.h.

#ifndef HAC_CORE_UI_BAR_SIGNS_H
#define HAC_CORE_UI_BAR_SIGNS_H

#include "frame/framebuffer.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// For the 960x540 panel. Public for the tests and for what stands beside them.
#define BAR_SIGNS_MIDDLE 36  // of every one
#define BAR_SIGNS_USB_X 561
#define BAR_SIGNS_TOUCH_X 634
#define BAR_SIGNS_BROKER_X 707
#define BAR_SIGNS_WIFI_X 780
#define BAR_SIGNS_BATTERY_X 853

// Over paper that is empty there.
void bar_signs_draw(framebuffer_t *fb, const vm_signs_t *signs);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_BAR_SIGNS_H
