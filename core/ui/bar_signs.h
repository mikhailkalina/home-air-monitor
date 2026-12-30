// SPDX-License-Identifier: Apache-2.0
//
// The six signs at the right of the home screen's bar (docs/adr/0057-the-home-screen-in-icons.md):
// what the device is to a PC, the card of its recordings, whether touch works, the way to Home
// Assistant, the Wi-Fi and the battery. Each has one place, whatever it says and the others say: a
// change of one drives its own pixels and nothing else.
//
// What each says is decided in ui/view_model.h.

#ifndef HAC_CORE_UI_BAR_SIGNS_H
#define HAC_CORE_UI_BAR_SIGNS_H

#include <stdint.h>

#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// For the 960x540 panel. Public for the tests and for what stands beside them.
#define BAR_SIGNS_MIDDLE 36  // of every one
#define BAR_SIGNS_USB_X 488
#define BAR_SIGNS_CARD_X 561
#define BAR_SIGNS_TOUCH_X 634
#define BAR_SIGNS_BROKER_X 707
#define BAR_SIGNS_WIFI_X 780
#define BAR_SIGNS_BATTERY_X 853

// Over paper that is empty there.
void bar_signs_draw(framebuffer_t *fb, const vm_signs_t *signs);

// The card's alone, as it is in the bar, for the card's own page: from `x` on, about `middle`.
void bar_signs_draw_card(framebuffer_t *fb, int32_t x, int32_t middle, card_status_t card);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_BAR_SIGNS_H
