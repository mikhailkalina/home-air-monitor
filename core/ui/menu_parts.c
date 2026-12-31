// SPDX-License-Identifier: Apache-2.0

#include "ui/menu_parts.h"

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"

#define PATH_BASELINE 47
#define RULE_PX 3

// --- the header ----------------------------------------------------------------------------

static const font_t *const k_path_font = &font_roboto_text_32;

menu_header_t menu_header_of(const language_t *language, word_t page)
{
    menu_header_t header = {.title = language->words[page], .title_end = 960 - MENU_MARGIN};
    if (page != WORD_MENU) {
        header.above[header.above_count++] =
            (menu_ancestor_t){.name = language->words[WORD_MENU], .leads_to = MENU_OPEN};
    }
    return header;
}

menu_header_t menu_header_under(const language_t *language, word_t parent,
                                menu_action_t leads_there, const char *title)
{
    menu_header_t header = menu_header_of(language, parent);
    header.above[header.above_count++] =
        (menu_ancestor_t){.name = header.title, .leads_to = leads_there};
    header.title = title;
    return header;
}

rect_t menu_path_button(const menu_header_t *header, size_t index)
{
    int32_t x = MENU_PATH_X;
    for (size_t i = 0u;; ++i) {
        const int32_t w =
            gfx_text_ink(k_path_font, header->above[i].name).width + 2 * MENU_PATH_PAD;
        if (i == index) {
            return (rect_t){(uint16_t)x, BUTTON_BAR_Y, (uint16_t)w, BUTTON_BAR_H};
        }
        x += w + MENU_JOINT_W;
    }
}

bool menu_on_header(uint16_t y)
{
    return y < MENU_HEADER_H;
}

menu_answer_t menu_header_answer(const menu_header_t *header, uint16_t x, uint16_t y)
{
    if (button_on_corner(x, y)) {
        return (menu_answer_t){.action = MENU_HOME};
    }
    for (size_t i = 0u; i < header->above_count && y < BUTTON_BAR_REACH_H; ++i) {
        const rect_t button = menu_path_button(header, i);
        if (x < button.x + button.w + MENU_PATH_REACH) {
            return (menu_answer_t){.action = header->above[i].leads_to};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

// What joins the button that ends at `x` to whatever follows it. Returns where that begins.
static int32_t draw_joint(framebuffer_t *fb, int32_t x)
{
    gfx_fill_rect(fb, x, MENU_JOINT_Y, MENU_JOINT_W, MENU_JOINT_PX, ink_in(fb, INK_SECONDARY));
    return x + MENU_JOINT_W;
}

// From `x` on, in the largest of the pages' letters in which it ends where it is to, or the least.
static void draw_title(framebuffer_t *fb, const menu_header_t *header, int32_t x)
{
    static const struct {
        const font_t *font;
        int32_t baseline;  // about the middle of the joint
    } k_sizes[] = {
        {&font_roboto_text_40, 49}, {&font_roboto_text_36, 49}, {&font_roboto_text_32, 47}};
    const size_t last = sizeof(k_sizes) / sizeof(k_sizes[0]) - 1u;
    size_t i = 0u;
    while (i < last && x + gfx_text_ink(k_sizes[i].font, header->title).width > header->title_end) {
        ++i;
    }
    (void)menu_write(fb, MENU_FROM_X, x, k_sizes[i].baseline, k_sizes[i].font, header->title,
                     INK_PRIMARY);
}

void menu_draw_page(framebuffer_t *fb, const menu_header_t *header)
{
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));
    const button_inks_t corner = button_draw(fb, &button_corner, BUTTON_AVAILABLE);
    button_draw_icon(fb, &button_corner, &home_icons.house, corner.second);
    int32_t x = draw_joint(fb, BUTTON_CORNER_X + BUTTON_CORNER_W);
    for (size_t i = 0u; i < header->above_count; ++i) {
        const rect_t place = menu_path_button(header, i);
        const button_inks_t inks = button_draw(fb, &place, BUTTON_AVAILABLE);
        (void)menu_write(fb, MENU_FROM_X, place.x + MENU_PATH_PAD, PATH_BASELINE, k_path_font,
                         header->above[i].name, inks.ink);
        x = draw_joint(fb, place.x + place.w);
    }
    draw_title(fb, header, x + MENU_TITLE_GAP);
    gfx_fill_rect(fb, MENU_MARGIN, MENU_HEADER_H - RULE_PX, (int32_t)fb->width - 2 * MENU_MARGIN,
                  RULE_PX, ink_in(fb, INK_SECONDARY));
}

// --- two arrows ----------------------------------------------------------------------------

menu_answer_t menu_arrows_answer(const menu_arrow_t arrows[MENU_ARROW_COUNT],
                                 const menu_arrows_state_t *state, uint16_t x, uint16_t y)
{
    for (size_t i = 0u; i < MENU_ARROW_COUNT; ++i) {
        if (state->leads[i] && button_reached(&arrows[i].reach, x, y)) {
            return (menu_answer_t){.action = arrows[i].asks};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

void menu_draw_arrows(framebuffer_t *fb, const menu_arrow_t arrows[MENU_ARROW_COUNT],
                      const menu_arrows_state_t *state)
{
    const icon_t *const angles[MENU_ARROW_COUNT] = {
        [MENU_ARROW_BACK] = &home_icons.back, [MENU_ARROW_ON] = &home_icons.on};
    for (size_t i = 0u; i < MENU_ARROW_COUNT; ++i) {
        const button_inks_t inks =
            button_draw(fb, &arrows[i].place, state->leads[i] ? BUTTON_AVAILABLE : BUTTON_OFF);
        button_draw_icon(fb, &arrows[i].place, angles[i], inks.ink);
    }
}

// --- text ----------------------------------------------------------------------------------

int32_t menu_write(framebuffer_t *fb, menu_hold_t hold, int32_t x, int32_t baseline,
                   const font_t *font, const char *text, uint8_t gray)
{
    const gfx_ink_t ink = gfx_text_ink(font, text);
    const int32_t before = (hold == MENU_FROM_X)    ? 0
                           : (hold == MENU_UP_TO_X) ? ink.width
                                                    : ink.width / 2;
    (void)gfx_draw_text(fb, x - before - ink.left, baseline, font, text, ink_in(fb, gray));
    return x - before + ink.width;
}

// --- the buttons at a page's foot ------------------------------------------------------------

#define FOOT_W (960 - 2 * MENU_MARGIN)
#define FOOT_BASELINE 47  // from its top

// The `index`-th of `count`.
static rect_t foot_button(size_t index, size_t count)
{
    const int32_t w = (FOOT_W - ((int32_t)count - 1) * MENU_FOOT_GAP) / (int32_t)count;
    const int32_t x = MENU_MARGIN + (int32_t)index * (w + MENU_FOOT_GAP);
    return (rect_t){(uint16_t)x, MENU_FOOT_Y, (uint16_t)w, MENU_FOOT_H};
}

menu_answer_t menu_foot_answer(const menu_foot_button_t *buttons, size_t count, uint16_t x,
                               uint16_t y)
{
    for (size_t i = 0u; i < count; ++i) {
        const rect_t b = foot_button(i, count);
        if (x + MENU_FOOT_REACH >= b.x && x < b.x + b.w + MENU_FOOT_REACH &&
            y + MENU_FOOT_REACH >= b.y && y < b.y + b.h + MENU_FOOT_REACH) {
            return buttons[i].asks;
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

void menu_draw_foot(framebuffer_t *fb, const menu_foot_button_t *buttons, size_t count,
                    const language_t *language)
{
    for (size_t i = 0u; i < count; ++i) {
        const rect_t place = foot_button(i, count);
        const button_inks_t inks = button_draw(fb, &place, BUTTON_AVAILABLE);
        (void)menu_write(fb, MENU_ABOUT_X, place.x + place.w / 2, place.y + FOOT_BASELINE,
                         &font_roboto_text_32, language->words[buttons[i].name], inks.ink);
    }
}
