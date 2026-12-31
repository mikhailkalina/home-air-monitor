// SPDX-License-Identifier: Apache-2.0
//
// What the menu (ui/screen_menu.h) and the pages under it (ui/screen_look.h, ui/screen_sensors.h,
// ui/screen_history.h, ui/screen_languages.h, ui/screen_card.h, ui/screen_network.h,
// ui/screen_diagnostics.h, ui/screen_firmware.h) have in common
// (docs/adr/0058-the-menu-and-the-look.md): the header, which is the way that leads to a page from
// the home screen -- the house in the corner, a button for each page above this one, and the name
// of this one, joined by short lines; two arrows that turn over pages or times; a row of buttons at
// a page's foot; and what a tap may ask for.
//
// What is under a finger is asked of the header that the page was drawn with: its buttons are as
// wide as the names on them.

#ifndef HAC_CORE_UI_MENU_PARTS_H
#define HAC_CORE_UI_MENU_PARTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/card.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "ui/button.h"
#include "ui/fonts/font.h"
#include "ui/graph_stretch.h"
#include "ui/icon.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_NOTHING = 0,
    MENU_OPEN,  // the menu: its first page from the home screen, else the one it was left at
    MENU_HOME,
    MENU_PAGE_BEFORE,  // of the menu's own
    MENU_PAGE_AFTER,
    MENU_LOOK,
    MENU_SENSORS,
    MENU_HISTORY,  // of `quantity`
    MENU_LANGUAGES,
    MENU_DIAGNOSTICS,
    MENU_CHOICE,   // `choices` are to be made
    MENU_PERIOD,   // the graph is to be of `period`
    MENU_EARLIER,  // ... of as long a time before the one it is of
    MENU_LATER,
    MENU_CARD,              // the page of the recordings' card
    MENU_CARD_EJECT,        // ... that asks before it is given up
    MENU_CARD_ASK,          // `work` is to be done on it
    MENU_NETWORK,           // the page of the network
    MENU_NETWORK_SETUP,     // ... and of its setup from a phone, which is open while that is up
    MENU_FIRMWARE,          // the page of the firmware
    MENU_FIRMWARE_INSTALL,  // the version that is offered there is to be installed
} menu_action_t;

typedef struct {
    menu_action_t action;
    look_choices_t choices;
    quantity_t quantity;
    graph_period_t period;
    card_work_t work;
} menu_answer_t;

// --- the header ----------------------------------------------------------------------------

// A page above the one that is up, and what its button asks for.
typedef struct {
    const char *name;
    menu_action_t leads_to;
} menu_ancestor_t;

#define MENU_ANCESTORS_MAX 2

// What a header says. The words are to outlive the call that is given it, and no more.
typedef struct {
    menu_ancestor_t above[MENU_ANCESTORS_MAX];  // from the menu down
    size_t above_count;                         // 0 on the menu itself
    const char *title;
    int32_t title_end;  // which its ink is to keep short of, in smaller letters if need be
} menu_header_t;

// For a 960x540 frame. The header, with the line that ends it.
#define MENU_HEADER_H 73
#define MENU_MARGIN 20
// The first button begins here, where the house's reach ends, and each of the others as far after
// the one before it as this is after the house. What joins two of them is as long as that and
// MENU_JOINT_PX thick; after the last one the title follows.
#define MENU_PATH_X BUTTON_CORNER_REACH_W
#define MENU_JOINT_W 15
#define MENU_JOINT_Y 35
#define MENU_JOINT_PX 2
#define MENU_TITLE_GAP 8
// On either side of a name on its button; and how far past its end a button answers.
#define MENU_PATH_PAD 10
#define MENU_PATH_REACH 7

// The header of the menu, WORD_MENU, or of a page that it opens.
menu_header_t menu_header_of(const language_t *language, word_t page);

// The header of the page `title` under `parent`, a page of the menu's that `leads_there` opens.
menu_header_t menu_header_under(const language_t *language, word_t parent,
                                menu_action_t leads_there, const char *title);

// The place of the button of `above[index]`.
rect_t menu_path_button(const menu_header_t *header, size_t index);

// Whether a finger at the height `y` is on the header.
bool menu_on_header(uint16_t y);

// What a tap at (x, y) of the header asks for: MENU_HOME, what one of the pages above is opened by,
// or nothing, above all on the title.
menu_answer_t menu_header_answer(const menu_header_t *header, uint16_t x, uint16_t y);

// An empty page under the header.
void menu_draw_page(framebuffer_t *fb, const menu_header_t *header);

// --- two arrows ----------------------------------------------------------------------------

typedef enum { MENU_ARROW_BACK = 0, MENU_ARROW_ON, MENU_ARROW_COUNT } menu_arrow_side_t;

typedef struct {
    rect_t place;
    rect_t reach;
    menu_action_t asks;
} menu_arrow_t;

// Whether each of the two leads anywhere. One that does not is there all the same, and is off.
typedef struct {
    bool leads[MENU_ARROW_COUNT];
} menu_arrows_state_t;

// What one of the two that leads somewhere asks for; MENU_NOTHING on the other and beside them.
menu_answer_t menu_arrows_answer(const menu_arrow_t arrows[MENU_ARROW_COUNT],
                                 const menu_arrows_state_t *state, uint16_t x, uint16_t y);
void menu_draw_arrows(framebuffer_t *fb, const menu_arrow_t arrows[MENU_ARROW_COUNT],
                      const menu_arrows_state_t *state);

// --- text ----------------------------------------------------------------------------------

// Where the ink of a text is.
typedef enum { MENU_FROM_X, MENU_UP_TO_X, MENU_ABOUT_X } menu_hold_t;

// Returns where it ends.
int32_t menu_write(framebuffer_t *fb, menu_hold_t hold, int32_t x, int32_t baseline,
                   const font_t *font, const char *text, uint8_t gray);

// --- the buttons at a page's foot ------------------------------------------------------------

// One from margin to margin, or some as wide as each other with a gap between them. Each answers a
// little past its outline.
#define MENU_FOOT_Y 448
#define MENU_FOOT_H 70
#define MENU_FOOT_GAP 20
#define MENU_FOOT_REACH 10

typedef struct {
    word_t name;
    menu_answer_t asks;
} menu_foot_button_t;

// MENU_NOTHING beside them.
menu_answer_t menu_foot_answer(const menu_foot_button_t *buttons, size_t count, uint16_t x,
                               uint16_t y);
void menu_draw_foot(framebuffer_t *fb, const menu_foot_button_t *buttons, size_t count,
                    const language_t *language);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_MENU_PARTS_H
