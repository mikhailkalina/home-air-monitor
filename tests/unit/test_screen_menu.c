// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h): two pages of tiles, each of which says what is chosen behind it
// or how it is and answers as a whole, and one that leads nowhere while there is nothing there. And
// in every language: what is written has room, and no character of it is missing. Its header is
// test_menu_header.c's; how it looks, the golden frames' (tests/golden/). Where things stand is
// written here by numbers of this file's own.

#include "ui/screen_menu.h"

#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"

#define PANEL_W 960
#define PANEL_H 540
#define HEADER_H 73
#define MARGIN 20
#define TILE_W 452
#define TILE_H 136
// Within a tile: its picture, and the two lines beside it.
#define PICTURE_X 22
#define PICTURE_W 42
#define TEXT_X 84
#define TEXT_END (TEXT_X + 345)

// As long as ESP-IDF lets one be (esp_app_desc_t), and as wide as git makes them.
#define LONGEST_VERSION "phase-6-languages-88-g0b480a1-d"

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

// What the menu is asked to say; each case sets what it is about.
static card_view_t g_card;
static network_view_t g_network;
static firmware_view_t g_firmware;
static screen_menu_facts_t g_facts;
static screen_menu_view_t g_view;

static void an_ordinary_day(const look_t *look)
{
    memset(&g_card, 0, sizeof(g_card));
    g_card.status = CARD_RECORDING;
    g_card.in_short = language_of(look)->words[WORD_CARD_RECORDING];
    (void)strcpy(g_card.free_in_short, "9.6 GB");
    memset(&g_network, 0, sizeof(g_network));
    (void)strcpy(g_network.in_short, "Home");
    memset(&g_firmware, 0, sizeof(g_firmware));
    (void)strcpy(g_firmware.summary, "v0.6.4");
    g_facts = (screen_menu_facts_t){
        .card = &g_card, .network = &g_network, .firmware = &g_firmware, .health = {.known = true}};
}

static void build(uint8_t page, const look_t *look)
{
    screen_menu_build(&g_view, page, look, &g_facts);
}

static void draw(framebuffer_t *fb, uint8_t page, const look_t *look)
{
    build(page, look);
    screen_menu_render(fb, look, &g_view);
}

static int32_t left_of(unsigned slot)
{
    return 20 + 468 * (int32_t)(slot % 2u);
}

static int32_t top_of(unsigned slot)
{
    return 87 + 150 * (int32_t)(slot / 2u);
}

static menu_action_t at(int32_t x, int32_t y)
{
    const look_t look = look_default();
    return screen_menu_answer(&look, &g_view, (uint16_t)x, (uint16_t)y).action;
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_one, x0, y0, x1, y1);
}

// --- what answers ------------------------------------------------------------------------

// Every point under the header: a tile's as that tile, and what is between them as nothing.
static void check_the_tiles(const menu_action_t opens[SCREEN_MENU_PER_PAGE])
{
    unsigned wrong = 0u;
    for (int32_t y = HEADER_H; y < PANEL_H; ++y) {
        for (int32_t x = 0; x < PANEL_W; ++x) {
            menu_action_t asks = MENU_NOTHING;
            for (unsigned slot = 0u; slot < SCREEN_MENU_PER_PAGE; ++slot) {
                const int32_t in_x = x - left_of(slot);
                const int32_t in_y = y - top_of(slot);
                if (in_x >= 0 && in_x < TILE_W && in_y >= 0 && in_y < TILE_H) {
                    asks = opens[slot];
                }
            }
            wrong += (at(x, y) != asks) ? 1u : 0u;
        }
    }
    HAC_CHECK_EQ_INT(wrong, 0);
}

static void a_tile_answers_as_a_whole(void)
{
    static const menu_action_t k_first[SCREEN_MENU_PER_PAGE] = {
        MENU_LOOK, MENU_SENSORS, MENU_LANGUAGES, MENU_NETWORK, MENU_CARD, MENU_DIAGNOSTICS};
    static const menu_action_t k_second[SCREEN_MENU_PER_PAGE] = {MENU_FIRMWARE};
    const look_t look = look_default();
    an_ordinary_day(&look);
    build(0u, &look);
    check_the_tiles(k_first);
    build(1u, &look);
    check_the_tiles(k_second);
}

static void two_arrows_turn_it_over_and_end_with_its_pages(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    HAC_CHECK_EQ_INT(SCREEN_MENU_PAGES, 2);
    for (uint8_t page = 0u; page < SCREEN_MENU_PAGES; ++page) {
        build(page, &look);
        const menu_action_t before = (page == 1u) ? MENU_PAGE_BEFORE : MENU_NOTHING;
        const menu_action_t after = (page == 0u) ? MENU_PAGE_AFTER : MENU_NOTHING;
        for (int32_t x = 200; x < PANEL_W; ++x) {
            const menu_action_t asks = (x >= 703 && x < 783)   ? before
                                       : (x >= 868 && x < 949) ? after
                                                               : MENU_NOTHING;
            HAC_CHECK_EQ_INT(at(x, 0), asks);
            HAC_CHECK_EQ_INT(at(x, 71), asks);
            HAC_CHECK_EQ_INT(at(x, 72), MENU_NOTHING);
        }
        HAC_CHECK_EQ_INT(at(on_the_page_before().x, on_the_page_before().y), before);
        HAC_CHECK_EQ_INT(at(on_the_page_after().x, on_the_page_after().y), after);
    }
}

// The tests of the other layers tap where fingers.h says.
static void fingers_find_the_tiles(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    const struct {
        uint8_t page;
        finger_at_t at;
        menu_action_t action;
    } taps[] = {{0u, on_the_look(), MENU_LOOK},           {0u, on_the_sensors(), MENU_SENSORS},
                {0u, on_the_languages(), MENU_LANGUAGES}, {0u, on_the_network(), MENU_NETWORK},
                {0u, on_the_card(), MENU_CARD},           {0u, on_diagnostics(), MENU_DIAGNOSTICS},
                {0u, between_the_tiles(), MENU_NOTHING},  {1u, on_the_firmware(), MENU_FIRMWARE},
                {1u, on_the_sensors(), MENU_NOTHING}};
    for (size_t i = 0u; i < sizeof(taps) / sizeof(taps[0]); ++i) {
        build(taps[i].page, &look);
        HAC_CHECK_EQ_INT(at(taps[i].at.x, taps[i].at.y), taps[i].action);
    }
}

// --- what a tile says --------------------------------------------------------------------

typedef enum { LOOK, SENSORS, LANGUAGE, NETWORK, CARD, DIAGNOSTICS, FIRMWARE } tile_t;

static bool says(tile_t tile, const char *text)
{
    const look_t look = look_default();
    build((uint8_t)(tile / SCREEN_MENU_PER_PAGE), &look);
    return strcmp(g_view.values[tile % SCREEN_MENU_PER_PAGE], text) == 0;
}

static void a_tile_says_what_is_chosen_behind_it(void)
{
    look_t look = look_default();
    an_ordinary_day(&look);
    HAC_CHECK(says(LOOK, "Air"));
    HAC_CHECK(says(SENSORS, "\u00b0C \u00b7 hPa"));
    HAC_CHECK(says(LANGUAGE, "English"));
    look.chosen[LOOK_LAYOUT] = LAYOUT_CLIMATE;
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_KPA;
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    build(0u, &look);
    HAC_CHECK(strcmp(g_view.values[LOOK], "Klima") == 0);
    HAC_CHECK(strcmp(g_view.values[SENSORS], "\u00b0F \u00b7 kPa") == 0);
    HAC_CHECK(strcmp(g_view.values[LANGUAGE], "Deutsch") == 0);
}

static void a_tile_says_how_it_is_with_the_rest(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    HAC_CHECK(says(NETWORK, "Home"));
    HAC_CHECK(says(CARD, "Recording \u00b7 9.6 GB"));
    HAC_CHECK(says(DIAGNOSTICS, "No errors"));
    HAC_CHECK(says(FIRMWARE, "v0.6.4"));
    g_card.free_in_short[0] = '\0';
    HAC_CHECK(says(CARD, "Recording"));
    g_facts.health = (diag_health_t){.known = true, .troubles = 3u};
    HAC_CHECK(says(DIAGNOSTICS, "Errors: 3"));
    g_facts.health.known = false;  // one that failed is known, whatever the others do
    HAC_CHECK(says(DIAGNOSTICS, "Errors: 3"));
    g_facts.health.troubles = 0u;
    HAC_CHECK(says(DIAGNOSTICS, "\u2013"));
}

// Of a card that is recorded to the room is news, and of any other what is the matter with it.
static void a_card_with_no_room_for_both_says_what_matters(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    g_card.in_short = "A word as long as any language may ever";
    HAC_CHECK(says(CARD, "9.6 GB"));
    g_card.status = CARD_LOW;
    build(0u, &look);
    HAC_CHECK(strncmp(g_view.values[CARD], "A word as long", 14u) == 0);
}

static void what_the_other_page_says_asks_for_no_redraw(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    static screen_menu_view_t first;
    static screen_menu_view_t second;
    screen_menu_build(&first, 0u, &look, &g_facts);
    screen_menu_build(&second, 1u, &look, &g_facts);
    HAC_CHECK(!screen_menu_equal(&first, &second));
    (void)strcpy(g_firmware.summary, "v0.6.5 available");
    build(0u, &look);
    HAC_CHECK(screen_menu_equal(&g_view, &first));
    build(1u, &look);
    HAC_CHECK(!screen_menu_equal(&g_view, &second));

    (void)strcpy(g_network.in_short, "Not found");
    build(0u, &look);
    HAC_CHECK(!screen_menu_equal(&g_view, &first));
}

// --- how it is drawn -----------------------------------------------------------------------

static void in_every_language(uint8_t page, void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        an_ordinary_day(&look);
        (void)strcpy(g_network.in_short, "A network of thirty-two letters!");
        (void)strcpy(g_firmware.summary, LONGEST_VERSION);
        draw(&g_one, page, &look);
        check(&look);
    }
}

// Within its outline: some paper before the picture, between that and the two lines, which begin
// under each other, and after them.
static void check_a_tile(unsigned slot)
{
    const int32_t x = left_of(slot);
    const int32_t y = top_of(slot);
    HAC_CHECK(clear(x + 3, y + 10, x + PICTURE_X - 4, y + TILE_H - 10));
    HAC_CHECK(!clear(x + PICTURE_X, y + 20, x + PICTURE_X + PICTURE_W, y + 70));
    HAC_CHECK(clear(x + PICTURE_X + PICTURE_W, y + 10, x + TEXT_X, y + TILE_H - 10));
    HAC_CHECK(!clear(x + TEXT_X, y + 30, x + TEXT_X + 1, y + 62));
    HAC_CHECK(!clear(x + TEXT_X, y + 78, x + TEXT_X + 12, y + 108));
    HAC_CHECK(clear(x + TEXT_END, y + 10, x + TILE_W - 3, y + TILE_H - 10));
    HAC_CHECK(clear(x + TEXT_X, y + 3, x + TEXT_END, y + 12));
    HAC_CHECK(clear(x + TEXT_X, y + TILE_H - 14, x + TEXT_END, y + TILE_H - 3));
}

static void check_the_first_page(const look_t *look)
{
    (void)look;
    for (unsigned slot = 0u; slot < SCREEN_MENU_PER_PAGE; ++slot) {
        check_a_tile(slot);
    }
    HAC_CHECK(clear(0, HEADER_H, PANEL_W, top_of(0u)));
    HAC_CHECK(clear(left_of(0u) + TILE_W, HEADER_H, left_of(1u), PANEL_H));
    HAC_CHECK(clear(0, top_of(4u) + TILE_H, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_SECONDARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_SECONDARY, INK_BACKGROUND));
}

// The one tile that is left, and white where the first page had the others.
static void check_the_second_page(const look_t *look)
{
    (void)look;
    check_a_tile(0u);
    HAC_CHECK(clear(left_of(0u) + TILE_W, HEADER_H, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, top_of(0u) + TILE_H, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_SECONDARY, INK_BACKGROUND));
}

static void what_is_written_has_room_in_every_language(void)
{
    in_every_language(0u, check_the_first_page);
    in_every_language(1u, check_the_second_page);
}

static rect_t picture_at(unsigned slot)
{
    return (rect_t){.x = (uint16_t)(left_of(slot) + PICTURE_X),
                    .y = (uint16_t)(top_of(slot) + 20),
                    .w = PICTURE_W,
                    .h = 50u};
}

// Against the English menu in `g_other`: the pictures are what does not change with the words.
static void check_the_pictures(const look_t *look)
{
    (void)look;
    for (unsigned slot = 0u; slot < SCREEN_MENU_PER_PAGE; ++slot) {
        const rect_t picture = picture_at(slot);
        HAC_CHECK_EQ_INT(pixels_that_differ(&g_one, picture, &g_other, picture), 0);
    }
}

static void each_tile_begins_with_a_picture_of_its_own(void)
{
    const look_t english = look_default();
    an_ordinary_day(&english);
    draw(&g_other, 0u, &english);
    for (unsigned slot = 1u; slot < SCREEN_MENU_PER_PAGE; ++slot) {
        for (unsigned other = 0u; other < slot; ++other) {
            HAC_CHECK(pixels_that_differ(&g_other, picture_at(slot), &g_other, picture_at(other)) >
                      50u);
        }
    }
    in_every_language(0u, check_the_pictures);
}

// In the look's tile the home screen as it is chosen, another one for each choice.
static void the_looks_tile_has_a_picture_of_the_home_screen(void)
{
    const rect_t picture = {367u, 159u, 66u, 40u};
    const rect_t beside = {104u, 159u, 245u, 40u};
    const look_t first = look_default();
    an_ordinary_day(&first);
    draw(&g_one, 0u, &first);
    HAC_CHECK(clear(349, 100, picture.x, 210));  // whatever the layout is called
    for (uint8_t i = 1u; i < STYLE_COUNT * LAYOUT_COUNT; ++i) {
        look_t look = look_default();
        look.chosen[LOOK_LAYOUT] = i / STYLE_COUNT;
        look.chosen[LOOK_STYLE] = i % STYLE_COUNT;
        const bool same = look.chosen[LOOK_STYLE] == first.chosen[LOOK_STYLE] &&
                          look.chosen[LOOK_LAYOUT] == first.chosen[LOOK_LAYOUT];
        const bool same_name = look.chosen[LOOK_LAYOUT] == first.chosen[LOOK_LAYOUT];
        draw(&g_other, 0u, &look);
        HAC_CHECK((pixels_that_differ(&g_one, picture, &g_other, picture) == 0u) == same);
        HAC_CHECK((pixels_that_differ(&g_one, beside, &g_other, beside) == 0u) == same_name);
    }
}

// Every tile leads somewhere, the firmware's without an offer too; the arrow that has no page to
// turn to is grey.
static void the_arrow_that_leads_nowhere_is_faint(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    draw(&g_one, 1u, &look);
    HAC_CHECK(pixels_all(&g_one, INK_SECONDARY, 40, 87, 460, 89));
    HAC_CHECK(pixels_all(&g_one, INK_SECONDARY, 720, 9, 765, 11));   // back to the first page
    HAC_CHECK(pixels_all(&g_one, INK_HOME_FAINT, 885, 9, 930, 11));  // and on to no third
}

// Whatever a tag is called: nobody asks the font first.
static void a_version_may_be_of_any_characters(void)
{
    static const char *const parts[] = {"0123456789.-_+/", "abcdefghijklmnopqr", "stuvwxyz",
                                        "ABCDEFGHIJKLMN", "OPQRSTUVWXYZ"};
    const look_t look = look_default();
    an_ordinary_day(&look);
    for (size_t i = 0u; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        (void)strcpy(g_firmware.summary, parts[i]);
        HAC_CHECK(says(FIRMWARE, parts[i]));
        draw(&g_one, 1u, &look);
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_SECONDARY, INK_BACKGROUND));
    }
}

// A tag may be as long as whoever makes it likes, and the tile keeps its end free all the same.
static void a_version_too_long_for_its_tile_is_cut(void)
{
    const look_t look = look_default();
    an_ordinary_day(&look);
    (void)strcpy(g_firmware.summary, "a-branch-of-a-long-name-" LONGEST_VERSION);
    draw(&g_one, 1u, &look);
    HAC_CHECK(!clear(20 + TEXT_END - 40, 160, 20 + TEXT_END, 200));
    HAC_CHECK(clear(20 + TEXT_END, 100, 20 + TILE_W - 3, 210));
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(a_tile_answers_as_a_whole);
    HAC_RUN(two_arrows_turn_it_over_and_end_with_its_pages);
    HAC_RUN(fingers_find_the_tiles);
    HAC_RUN(a_tile_says_what_is_chosen_behind_it);
    HAC_RUN(a_tile_says_how_it_is_with_the_rest);
    HAC_RUN(a_card_with_no_room_for_both_says_what_matters);
    HAC_RUN(what_the_other_page_says_asks_for_no_redraw);
    HAC_RUN(what_is_written_has_room_in_every_language);
    HAC_RUN(each_tile_begins_with_a_picture_of_its_own);
    HAC_RUN(the_looks_tile_has_a_picture_of_the_home_screen);
    HAC_RUN(the_arrow_that_leads_nowhere_is_faint);
    HAC_RUN(a_version_may_be_of_any_characters);
    HAC_RUN(a_version_too_long_for_its_tile_is_cut);
    return hac_test_summary();
}
