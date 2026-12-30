// SPDX-License-Identifier: Apache-2.0
//
// The page of the card that the device records to (docs/adr/0064-the-card-on-the-screen.md): the
// bar's sign with what it says in words and when the card was last looked at; under them how much
// room there is on it, or what is to be said in that place, and what there is to do about it; and
// one button, for the one thing to ask for. And the page that asks once more before the card is
// given up. What is said is ui/card_view.h's.

#ifndef HAC_CORE_UI_SCREEN_CARD_H
#define HAC_CORE_UI_SCREEN_CARD_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/card_view.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// For a 960x540 frame. The buttons stand at its foot: one from margin to margin, or two halves
// with this between them. Each answers a little past its outline. Public for the tests.
#define SCREEN_CARD_BUTTON_Y 448
#define SCREEN_CARD_BUTTON_H 70
#define SCREEN_CARD_BUTTON_GAP 20
#define SCREEN_CARD_BUTTON_REACH 10
// The bar of the room that is used: its box, and how far within it what is filled goes.
#define SCREEN_CARD_BAR_X 32
#define SCREEN_CARD_BAR_Y 340
#define SCREEN_CARD_BAR_W 896
#define SCREEN_CARD_BAR_H 32
#define SCREEN_CARD_BAR_PAD 6

// What a tap at (x, y) asks for, of a page with this button: MENU_HOME, MENU_BACK, MENU_CARD_EJECT
// to be asked once more, MENU_CARD_ASK for a look, or nothing.
menu_answer_t screen_card_answer(const look_t *look, card_button_t button, uint16_t x, uint16_t y);

// Repaints the whole of `fb`. `v` was built in the language of `look`.
void screen_card_render(framebuffer_t *fb, const look_t *look, const card_view_t *v);

// The page that asks: MENU_BACK for its way back and for "Cancel", MENU_CARD_ASK for "Eject".
menu_answer_t screen_card_eject_answer(const look_t *look, uint16_t x, uint16_t y);
void screen_card_eject_render(framebuffer_t *fb, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_CARD_H
