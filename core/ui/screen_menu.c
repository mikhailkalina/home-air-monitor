// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_menu.h"

#include <stddef.h>
#include <string.h>

#include "text/text_append.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/home_layout.h"
#include "ui/home_picture.h"
#include "ui/icon.h"
#include "ui/ink.h"
#include "ui/view_model.h"

#define SEPARATOR " · "
#define NO_VALUE "–"

// --- what there is -----------------------------------------------------------------------

typedef enum {
    TILE_LOOK = 0,
    TILE_SENSORS,
    TILE_LANGUAGES,
    TILE_NETWORK,
    TILE_CARD,
    TILE_DIAGNOSTICS,
    TILE_FIRMWARE,
    TILE_COUNT,
} tile_t;
_Static_assert(TILE_COUNT == SCREEN_MENU_TILES, "the menu's pages are as many as its tiles need");

typedef struct {
    const icon_t *icon;
    word_t name;
    menu_action_t opens;
} kind_t;

// In the order that they stand in, a page after the other.
static const kind_t k_kinds[TILE_COUNT] = {
    [TILE_LOOK] = {&home_icons.screen, WORD_SCREEN, MENU_LOOK},
    [TILE_SENSORS] = {&home_icons.sensors, WORD_SENSORS, MENU_SENSORS},
    [TILE_LANGUAGES] = {&home_icons.language, WORD_LANGUAGE, MENU_LANGUAGES},
    [TILE_NETWORK] = {&home_icons.network, WORD_NETWORK, MENU_NETWORK},
    [TILE_CARD] = {&home_icons.card_line, WORD_CARD, MENU_CARD},
    [TILE_DIAGNOSTICS] = {&home_icons.diagnostics, WORD_DIAGNOSTICS, MENU_DIAGNOSTICS},
    [TILE_FIRMWARE] = {&home_icons.firmware, WORD_FIRMWARE, MENU_FIRMWARE},
};

static int32_t tile_at(uint8_t page, int32_t slot)
{
    return page * SCREEN_MENU_PER_PAGE + slot;
}

// --- where it stands ---------------------------------------------------------------------

#define TILE_Y 87
#define TILE_STEP_X 468
#define TILE_STEP_Y 150
#define TILE_W 452
#define TILE_H 136
#define COLUMNS 2
// Within a tile.
#define ICON_MIDDLE_X 43
#define NAME_MIDDLE 45
#define TEXT_X 84
#define VALUE_MIDDLE 92
#define VALUE_W 345
#define VALUE_W_BESIDE_PICTURE 245
#define PICTURE_X 347
#define PICTURE_Y 72
// Which of the pages is up, between the arrows.
#define PAGE_X 825
#define PAGE_MIDDLE 36

static const menu_arrow_t k_arrows[MENU_ARROW_COUNT] = {
    [MENU_ARROW_BACK] = {{710, BUTTON_BAR_Y, BUTTON_CORNER_W, BUTTON_BAR_H},
                         {703, 0, 80, BUTTON_BAR_REACH_H},
                         MENU_PAGE_BEFORE},
    [MENU_ARROW_ON] = {{875, BUTTON_BAR_Y, BUTTON_CORNER_W, BUTTON_BAR_H},
                       {868, 0, 81, BUTTON_BAR_REACH_H},
                       MENU_PAGE_AFTER},
};

static menu_arrows_state_t arrows_of(const screen_menu_view_t *v)
{
    return (menu_arrows_state_t){
        .leads = {
            [MENU_ARROW_BACK] = v->page > 0u, [MENU_ARROW_ON] = v->page + 1 < SCREEN_MENU_PAGES}};
}

rect_t screen_menu_place(uint8_t slot)
{
    return (rect_t){.x = (uint16_t)(MENU_MARGIN + TILE_STEP_X * (slot % COLUMNS)),
                    .y = (uint16_t)(TILE_Y + TILE_STEP_Y * (slot / COLUMNS)),
                    .w = TILE_W,
                    .h = TILE_H};
}

menu_answer_t screen_menu_answer(const look_t *look, const screen_menu_view_t *v, uint16_t x,
                                 uint16_t y)
{
    if (menu_on_header(y)) {
        const menu_arrows_state_t arrows = arrows_of(v);
        const menu_answer_t turned = menu_arrows_answer(k_arrows, &arrows, x, y);
        const menu_header_t header = menu_header_of(language_of(look), WORD_MENU);
        return (turned.action != MENU_NOTHING) ? turned : menu_header_answer(&header, x, y);
    }
    for (uint8_t slot = 0u; slot < SCREEN_MENU_PER_PAGE; ++slot) {
        const rect_t place = screen_menu_place(slot);
        const int32_t tile = tile_at(v->page, slot);
        if (tile < TILE_COUNT && button_reached(&place, x, y)) {
            return (menu_answer_t){.action = k_kinds[tile].opens};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

// --- what a tile says --------------------------------------------------------------------

static bool fits(const char *value)
{
    return gfx_text_ink(&font_roboto_value_30, value).width <= VALUE_W;
}

// "Recording · 9.6 GB"; where there is no room for both, what is free of a card that is recorded
// to, and else what is the matter with it.
static void say_card(char *dst, size_t cap, const card_view_t *card)
{
    size_t len = text_append_str(dst, cap, 0u, card->in_short);
    if (card->free_in_short[0] == '\0') {
        return;
    }
    len = text_append_str(dst, cap, len, SEPARATOR);
    (void)text_append_str(dst, cap, len, card->free_in_short);
    if (!fits(dst)) {
        const bool well = card->status == CARD_RECORDING;
        (void)text_append_str(dst, cap, 0u, well ? card->free_in_short : card->in_short);
    }
}

static void say_health(char *dst, size_t cap, const diag_health_t *health,
                       const language_t *language)
{
    if (health->troubles > 0u) {
        char count[VM_TEXT_MAX];
        (void)text_append_u64(count, sizeof(count), 0u, health->troubles, 1u);
        language_fill(dst, cap, language->words[WORD_ERRORS], count);
        return;
    }
    (void)text_append_str(dst, cap, 0u, health->known ? language->words[WORD_NO_ERRORS] : NO_VALUE);
}

static void say_units(char *dst, size_t cap, const look_t *look)
{
    size_t len =
        text_append_str(dst, cap, 0u, view_model_describe(QUANTITY_TEMPERATURE, look).unit);
    len = text_append_str(dst, cap, len, SEPARATOR);
    (void)text_append_str(dst, cap, len, view_model_describe(QUANTITY_PRESSURE, look).unit);
}

static const char *layout_name(const look_t *look)
{
    const bool air = look->chosen[LOOK_LAYOUT] == LAYOUT_AIR;
    return language_of(look)->words[air ? WORD_AIR : WORD_CLIMATE];
}

static void say(char *dst, size_t cap, tile_t tile, const look_t *look,
                const screen_menu_facts_t *facts)
{
    switch (tile) {
        case TILE_LOOK:
            (void)text_append_str(dst, cap, 0u, layout_name(look));
            return;
        case TILE_SENSORS:
            say_units(dst, cap, look);
            return;
        case TILE_LANGUAGES:  // as its own speakers call it
            (void)text_append_str(dst, cap, 0u, language_of(look)->name);
            return;
        case TILE_NETWORK:
            (void)text_append_str(dst, cap, 0u, facts->network->in_short);
            return;
        case TILE_CARD:
            say_card(dst, cap, facts->card);
            return;
        case TILE_DIAGNOSTICS:
            say_health(dst, cap, &facts->health, language_of(look));
            return;
        case TILE_FIRMWARE:
            (void)text_append_str(dst, cap, 0u, facts->firmware->summary);
            return;
        case TILE_COUNT:
        default:
            return;
    }
}

void screen_menu_build(screen_menu_view_t *v, uint8_t page, const look_t *look,
                       const screen_menu_facts_t *facts)
{
    memset(v, 0, sizeof(*v));
    v->page = page;
    for (int32_t slot = 0; slot < SCREEN_MENU_PER_PAGE; ++slot) {
        const int32_t tile = tile_at(page, slot);
        if (tile >= TILE_COUNT) {
            return;
        }
        char value[LANGUAGE_TEXT_MAX];
        say(value, sizeof(value), (tile_t)tile, look, facts);
        gfx_fit_text(v->values[slot], sizeof(v->values[slot]), &font_roboto_value_30, value,
                     (tile == TILE_LOOK) ? VALUE_W_BESIDE_PICTURE : VALUE_W);
    }
}

bool screen_menu_equal(const screen_menu_view_t *a, const screen_menu_view_t *b)
{
    bool same = a->page == b->page;
    for (size_t i = 0u; same && i < SCREEN_MENU_PER_PAGE; ++i) {
        same = strcmp(a->values[i], b->values[i]) == 0;
    }
    return same;
}

// --- drawing -------------------------------------------------------------------------------

// Its baseline where the middle of its capitals is at `middle`.
static int32_t baseline_about(int32_t middle, const font_t *font)
{
    return middle + (int32_t)font->cap_height / 2;
}

static void draw_tile(framebuffer_t *fb, const look_t *look, uint8_t slot, tile_t tile,
                      const char *value)
{
    const kind_t *kind = &k_kinds[tile];
    const rect_t place = screen_menu_place(slot);
    const button_inks_t inks = button_draw(fb, &place, BUTTON_AVAILABLE);
    const font_t *name_font = &font_roboto_text_32;
    // The units are drawn as those of the page behind it.
    const font_t *value_font = (tile == TILE_SENSORS) ? name_font : &font_roboto_value_30;
    icon_draw(fb, place.x + ICON_MIDDLE_X - kind->icon->width / 2, place.y + NAME_MIDDLE,
              kind->icon, inks.ink);
    (void)menu_write(fb, MENU_FROM_X, place.x + TEXT_X,
                     place.y + baseline_about(NAME_MIDDLE, name_font), name_font,
                     language_of(look)->words[kind->name], inks.ink);
    (void)menu_write(fb, MENU_FROM_X, place.x + TEXT_X,
                     place.y + baseline_about(VALUE_MIDDLE, value_font), value_font, value,
                     inks.second);
    if (tile == TILE_LOOK) {
        home_picture_draw_small(fb, place.x + PICTURE_X, place.y + PICTURE_Y, home_layout_of(look),
                                inks.second, inks.paper);
    }
}

static void draw_page_number(framebuffer_t *fb, uint8_t page)
{
    char text[VM_TEXT_MAX];
    size_t len = text_append_u64(text, sizeof(text), 0u, page + 1u, 1u);
    len = text_append_str(text, sizeof(text), len, " / ");
    (void)text_append_u64(text, sizeof(text), len, SCREEN_MENU_PAGES, 1u);
    const font_t *font = &font_roboto_text_32;
    (void)menu_write(fb, MENU_ABOUT_X, PAGE_X, baseline_about(PAGE_MIDDLE, font), font, text,
                     INK_PRIMARY);
}

void screen_menu_render(framebuffer_t *fb, const look_t *look, const screen_menu_view_t *v)
{
    const menu_header_t header = menu_header_of(language_of(look), WORD_MENU);
    const menu_arrows_state_t arrows = arrows_of(v);
    menu_draw_page(fb, &header);
    menu_draw_arrows(fb, k_arrows, &arrows);
    draw_page_number(fb, v->page);
    for (uint8_t slot = 0u; slot < SCREEN_MENU_PER_PAGE; ++slot) {
        const int32_t tile = tile_at(v->page, slot);
        if (tile < TILE_COUNT) {
            draw_tile(fb, look, slot, (tile_t)tile, v->values[slot]);
        }
    }
}
