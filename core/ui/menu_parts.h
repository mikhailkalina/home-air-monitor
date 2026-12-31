// SPDX-License-Identifier: Apache-2.0
//
// What the menu (ui/screen_menu.h) and the pages under it (ui/screen_look.h, ui/screen_sensors.h,
// ui/screen_sensor.h, ui/screen_history.h, ui/screen_languages.h, ui/screen_card.h,
// ui/screen_network.h, ui/screen_diagnostics.h, ui/screen_firmware.h) have in common
// (docs/adr/0058-the-menu-and-the-look.md): the header, which says in its middle where one is, with
// a house in the corner that leads home from every one of them and beside it, on a page, the button
// that leads one level up; lines of one height, a button that turns over when it is chosen, one
// that leads on, a row of them at a page's foot, and what a tap may ask for.
//
// What is under a finger is asked of the header that the page was drawn with: the way back is as
// wide as the name on it.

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
#include "ui/graph_view.h"
#include "ui/icon.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_NOTHING = 0,
    MENU_OPEN,  // from the home screen to the menu
    MENU_HOME,
    MENU_BACK,  // one level up: from a page of the menu's to the menu
    MENU_LOOK,
    MENU_SENSORS,
    MENU_SENSOR,   // the page of `quantity`
    MENU_HISTORY,  // its history
    MENU_LANGUAGES,
    MENU_DIAGNOSTICS,
    MENU_CHOICE,   // `item` is to be `option`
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
    look_item_t item;
    uint8_t option;
    quantity_t quantity;
    graph_period_t period;
    card_work_t work;
} menu_answer_t;

// What a header says. The words are to outlive the call that is given it, and no more.
typedef struct {
    const char *back;  // the name of the page one level up; NULL on the menu, which has none
    const char *title;
    const font_t *title_font;  // NULL: the pages' own
} menu_header_t;

// For a 960x540 frame. The header, with the line that ends it.
#define MENU_HEADER_H 73
#define MENU_TITLE_BASELINE 50
#define MENU_BACK_X 120  // the button's; the corner's is ui/button.h's
#define MENU_MARGIN 20
// The lines under it are as high as a finger and more; each answers over its whole height. The
// numbers of what is in a line are for this height, and less by half of what a lower one lacks.
#define MENU_FIRST_LINE_Y MENU_HEADER_H
#define MENU_LINE_H 77
#define MENU_NO_LINE (-1)
// A line's name, after its picture, and what can be chosen at the right of it.
#define MENU_NAME_X 68
#define MENU_VALUE_X 288
// A button in its line.
#define MENU_BUTTON_Y 9
#define MENU_BUTTON_H 59
#define MENU_BASELINE 50  // of whatever is written on a line
// The options of a choice stand side by side from MENU_VALUE_X on: four of them end at the margin.
#define MENU_OPTION_W 157
#define MENU_OPTION_GAP 8
// A button that leads on begins here, or further right where a name is longer, and ends at the
// margin; the line answers from here to the panel's edge, and not on its name.
#define MENU_WAY_ON_X 278
#define MENU_WAY_ON_VALUE_END 890  // of what is written on it, 16 px before the angle

// The header of the menu, WORD_MENU, or of a page that it opens.
menu_header_t menu_header_of(const language_t *language, word_t page);

// What a tap at (x, y) of the header asks for: MENU_HOME; MENU_BACK, but on the menu; or nothing,
// above all on the title.
menu_answer_t menu_header_answer(const menu_header_t *header, uint16_t x, uint16_t y);

// Which line a finger at the height `y` is on, from 0; MENU_NO_LINE on the header. The second for
// lines `line_h` high instead of MENU_LINE_H.
int32_t menu_line_at(uint16_t y);
int32_t menu_low_line_at(uint16_t y, int32_t line_h);

// An empty page under the header. The title is in the middle of the panel, or further right beside
// a way back that is long.
void menu_draw_page(framebuffer_t *fb, const menu_header_t *header);

// Where the line `index` begins.
int32_t menu_line_y(int32_t index);

// The line `index`: its picture and its name.
void menu_draw_line(framebuffer_t *fb, int32_t index, const icon_t *icon, const char *name);

// A button `w` wide, its left end at `x`, in the line that begins at `line_y`: black when it
// is chosen, else a frame. Returns what to draw on it with.
button_inks_t menu_draw_button(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t w,
                               bool chosen);

// `text` on a button of the line that begins at `line_y`, about `middle`.
void menu_draw_button_text(framebuffer_t *fb, int32_t middle, int32_t line_y, const char *text,
                           uint8_t ink);

// Which option of `item` a finger at `x` is on, each half way to the next one: MENU_CHOICE, or
// nothing.
menu_answer_t menu_option_at(look_item_t item, uint16_t x);

// The `option` of a line's choice. Returns where it begins, and in `inks` what to draw on it with.
int32_t menu_draw_option(framebuffer_t *fb, int32_t line_y, uint8_t option, bool chosen,
                         button_inks_t *inks);

// A line that leads on, by its button.
typedef struct {
    const icon_t *icon;
    const char *name;
    const char *value;  // what is found there; cut where it is too long
} menu_line_t;

// The `count` first lines of a page, `line_h` high, their buttons one under the other from `x` on,
// or further right where one of the names would touch them.
void menu_draw_lines(framebuffer_t *fb, const menu_line_t *lines, int32_t count, int32_t line_h,
                     int32_t x);

// Where the ink of a text is.
typedef enum { MENU_FROM_X, MENU_UP_TO_X, MENU_ABOUT_X } menu_hold_t;

// Returns where it ends.
int32_t menu_write(framebuffer_t *fb, menu_hold_t hold, int32_t x, int32_t baseline,
                   const font_t *font, const char *text, uint8_t gray);

// The buttons at a page's foot: one from margin to margin, or some as wide as each other with a
// gap between them. Each answers a little past its outline.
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
