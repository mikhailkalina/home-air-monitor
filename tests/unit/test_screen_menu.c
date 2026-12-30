// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h): a line for each page, with a button at the right of its name
// that alone answers, and one that says which firmware runs. And in every language: what is written
// has room, and no character of it is missing. Its header is test_menu_header.c's; how it looks,
// the golden frames' (tests/golden/).

#include "ui/screen_menu.h"

#include <stdint.h>

#include "config/look.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_look.h"

#define PANEL_W 960
#define PANEL_H 540
#define BUTTON_PAD 16  // from a button's end to what is on it
#define ANGLE_X 906    // PANEL_W, less the margin, that and the angle's 18

// As long as ESP-IDF lets one be (esp_app_desc_t), and as wide as git makes them.
#define LONGEST_VERSION "phase-6-languages-88-g0b480a1-d"
#define NETWORK "Home \u00b7 Connected"
#define CARD "Recording \u00b7 9.6 GB free"

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

static const struct {
    menu_action_t opens;
    word_t name;
} k_lines[SCREEN_MENU_LINE_COUNT] = {
    [SCREEN_MENU_LOOK] = {MENU_LOOK, WORD_SCREEN},
    [SCREEN_MENU_SENSORS] = {MENU_SENSORS, WORD_SENSORS},
    [SCREEN_MENU_LANGUAGES] = {MENU_LANGUAGES, WORD_LANGUAGE},
    [SCREEN_MENU_CARD] = {MENU_CARD, WORD_CARD},
    [SCREEN_MENU_NETWORK] = {MENU_NETWORK, WORD_NETWORK},
    [SCREEN_MENU_DIAGNOSTICS] = {MENU_DIAGNOSTICS, WORD_DIAGNOSTICS},
    [SCREEN_MENU_FIRMWARE] = {MENU_NOTHING, WORD_FIRMWARE},
};

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_one, x0, y0, x1, y1);
}

static int32_t top_of(unsigned line)
{
    return MENU_FIRST_LINE_Y + (int32_t)line * SCREEN_MENU_LINE_H;
}

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        screen_menu_render(&g_one, &look, CARD, NETWORK, LONGEST_VERSION);
        check(&look);
    }
}

// From where the buttons begin to the panel's edge, over the line's whole height; the name and
// its picture are nothing to tap, and neither is what is under the last line.
static void a_line_answers_at_the_right_of_its_name(void)
{
    const look_t look = look_default();
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const uint16_t ys[] = {(uint16_t)top_of(line), (uint16_t)(top_of(line + 1u) - 1)};
        for (size_t i = 0u; i < 2u; ++i) {
            for (uint16_t x = 0u; x < PANEL_W; ++x) {
                HAC_CHECK_EQ_INT(screen_menu_answer(&look, x, ys[i]).action,
                                 (x < 278u) ? MENU_NOTHING : k_lines[line].opens);
            }
        }
    }
    for (int32_t y = top_of(SCREEN_MENU_LINE_COUNT); y < PANEL_H; ++y) {
        HAC_CHECK_EQ_INT(screen_menu_answer(&look, 600u, (uint16_t)y).action, MENU_NOTHING);
    }
}

// The tests of the other layers tap where fingers.h says.
static void fingers_find_the_lines(void)
{
    const look_t look = look_default();
    const struct {
        finger_at_t at;
        menu_action_t action;
    } taps[] = {{on_the_look(), MENU_LOOK},           {on_the_sensors(), MENU_SENSORS},
                {on_the_languages(), MENU_LANGUAGES}, {on_the_card(), MENU_CARD},
                {on_the_network(), MENU_NETWORK},     {on_diagnostics(), MENU_DIAGNOSTICS},
                {on_a_reading(), MENU_NOTHING}};
    for (size_t i = 0u; i < sizeof(taps) / sizeof(taps[0]); ++i) {
        HAC_CHECK_EQ_INT(screen_menu_answer(&look, taps[i].at.x, taps[i].at.y).action,
                         taps[i].action);
    }
}

// Where the outline of the line's button begins; -1 where it has none.
static int32_t button_x(unsigned line)
{
    const int32_t y = top_of(line) + SCREEN_MENU_LINE_H / 2;
    for (int32_t x = MENU_NAME_X; x < PANEL_W; ++x) {
        if (pixels_all(&g_one, INK_SECONDARY, x, y - 10, x + 2, y + 10)) {
            return x;
        }
    }
    return -1;
}

// A name ends 10 px before the buttons at the least, which end at the margin and are one under the
// other, with as much white above each as below; nothing is in the panel's margins or under the
// last line, and no character is missing.
static void check_what_is_written(const look_t *look)
{
    const int32_t x = button_x(SCREEN_MENU_LOOK);
    const int32_t right = PANEL_W - MENU_MARGIN;
    int32_t longest = 0;
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const int32_t y = top_of(line);
        const int32_t bottom = y + SCREEN_MENU_LINE_H;
        const char *name = language_of(look)->words[k_lines[line].name];
        const int32_t end = MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, name);
        longest = (end > longest) ? end : longest;
        HAC_CHECK(!clear(MENU_NAME_X, y, end, bottom));
        HAC_CHECK(clear(end, y, x, bottom));
        HAC_CHECK(clear(0, y, PANEL_W, y + 6) && clear(0, bottom - 6, PANEL_W, bottom));
        if (k_lines[line].opens != MENU_NOTHING) {
            HAC_CHECK_EQ_INT(button_x(line), x);
            HAC_CHECK(pixels_all(&g_one, INK_SECONDARY, right - 2, y + 20, right, y + 50));
            HAC_CHECK(pixels_all(&g_one, INK_SECONDARY, x + 20, y + 6, right - 20, y + 8));
            HAC_CHECK(
                pixels_all(&g_one, INK_SECONDARY, x + 20, bottom - 8, right - 20, bottom - 6));
        } else {
            HAC_CHECK_EQ_INT(button_x(line), -1);
        }
    }
    HAC_CHECK_EQ_INT(x, (longest + 10 > 278) ? longest + 10 : 278);
    HAC_CHECK(clear(0, top_of(0), MENU_MARGIN, PANEL_H));
    HAC_CHECK(clear(right, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, top_of(SCREEN_MENU_LINE_COUNT) - 1, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_PRIMARY, INK_BACKGROUND));
}

static void what_is_written_has_room_in_every_language(void)
{
    in_every_language(check_what_is_written);
}

// Of the menu's line `line`: where its picture is, before its name.
#define PICTURE_GAP 10
static rect_t before_the_name(unsigned line)
{
    return (rect_t){.x = MENU_MARGIN,
                    .y = (uint16_t)top_of(line),
                    .w = MENU_NAME_X - PICTURE_GAP - MENU_MARGIN,
                    .h = SCREEN_MENU_LINE_H - 1};
}

// Against the English menu in `g_other`: the pictures are what does not change with the words.
static void check_the_pictures(const look_t *look)
{
    (void)look;
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const rect_t picture = before_the_name(line);
        HAC_CHECK_EQ_INT(pixels_that_differ(&g_one, picture, &g_other, picture), 0);
        HAC_CHECK(clear(picture.x + picture.w, picture.y, MENU_NAME_X, picture.y + picture.h));
    }
}

static void each_line_begins_with_a_picture_of_its_own(void)
{
    const look_t english = look_default();
    screen_menu_render(&g_one, &english, CARD, NETWORK, NULL);
    screen_menu_render(&g_other, &english, CARD, NETWORK, NULL);
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const rect_t picture = before_the_name(line);
        HAC_CHECK(!clear(picture.x, picture.y, picture.x + picture.w, picture.y + picture.h));
        for (unsigned other = 0u; other < line; ++other) {
            HAC_CHECK(pixels_that_differ(&g_one, picture, &g_one, before_the_name(other)) > 50u);
        }
    }
    in_every_language(check_the_pictures);
}

// --- what stands beside the names ----------------------------------------------------

// Whether `text`, and nothing else, stands on the button of `line`, or where that would be, up to
// the angle: 16 px from its beginning, as much as the angle has at its end.
static bool says(unsigned line, const char *text)
{
    framebuffer_clear(&g_other, INK_BACKGROUND);
    const int32_t x = button_x(SCREEN_MENU_LOOK) + BUTTON_PAD;
    const int32_t top = top_of(line);
    (void)gfx_draw_text(&g_other, x, top + 44, &font_roboto_value_30, text, INK_PRIMARY);
    const rect_t place = {.x = (uint16_t)(x - 10),
                          .y = (uint16_t)(top + 9),
                          .w = (uint16_t)(ANGLE_X - x),
                          .h = SCREEN_MENU_LINE_H - 18};
    return pixels_that_differ(&g_one, place, &g_other, place) == 0u;
}

static void check_the_values(const look_t *look)
{
    const language_t *language = language_of(look);
    HAC_CHECK(says(SCREEN_MENU_LOOK, language->words[WORD_SCREEN_HOLDS]));
    HAC_CHECK(says(SCREEN_MENU_SENSORS, language->words[WORD_SENSORS_HOLD]));
    HAC_CHECK(says(SCREEN_MENU_LANGUAGES, language->name));
    HAC_CHECK(says(SCREEN_MENU_CARD, CARD));
    HAC_CHECK(says(SCREEN_MENU_NETWORK, NETWORK));
    HAC_CHECK(says(SCREEN_MENU_DIAGNOSTICS, language->words[WORD_DIAGNOSTICS_HOLDS]));
    HAC_CHECK(says(SCREEN_MENU_FIRMWARE, LONGEST_VERSION));
    HAC_CHECK(!says(SCREEN_MENU_FIRMWARE, "phase-6"));
}

static void beside_a_name_stands_what_the_line_is_for(void)
{
    in_every_language(check_the_values);
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, CARD, NETWORK, NULL);
    HAC_CHECK(says(SCREEN_MENU_FIRMWARE, ""));
}

// Whatever a tag is called: nobody asks the font first.
static void a_version_may_be_of_any_characters(void)
{
    static const char *const parts[] = {"0123456789.-_+/", "abcdefghijklmnopqr", "stuvwxyz",
                                        "ABCDEFGHIJKLMN", "OPQRSTUVWXYZ"};
    const look_t look = look_default();
    for (size_t i = 0u; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        screen_menu_render(&g_one, &look, CARD, NETWORK, parts[i]);
        HAC_CHECK(says(SCREEN_MENU_FIRMWARE, parts[i]));
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_PRIMARY, INK_BACKGROUND));
    }
}

// A tag may be as long as whoever makes it likes, and the line keeps its end free all the same.
static void a_version_too_long_for_its_line_is_cut(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, CARD, NETWORK, "a-branch-of-a-long-name-" LONGEST_VERSION);
    const int32_t end = ANGLE_X - BUTTON_PAD;
    const int32_t top = top_of(SCREEN_MENU_FIRMWARE);
    HAC_CHECK(!clear(end - 60, top, end, top + SCREEN_MENU_LINE_H));
    HAC_CHECK(clear(end, top, PANEL_W, top + SCREEN_MENU_LINE_H));
}

// An angle ends the lines that lead on, the way back's turned over and as far from its button's
// end as from its top; the firmware's has none.
static void the_angle_on_is_the_angle_back_turned_over(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, CARD, NETWORK, NULL);
    screen_look_render(&g_other, &look);
    const icon_t *back = &home_icons.back;
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const int32_t top = top_of(line) + (SCREEN_MENU_LINE_H - back->height) / 2;
        if (k_lines[line].opens == MENU_NOTHING) {
            HAC_CHECK(clear(ANGLE_X, top_of(line), PANEL_W, top_of(line + 1u)));
            continue;
        }
        unsigned ink = 0u;
        for (int32_t y = 0; y < back->height; ++y) {
            for (int32_t x = 0; x < back->width; ++x) {
                const uint8_t on =
                    framebuffer_get_pixel(&g_one, ANGLE_X + back->width - 1 - x, top + y);
                HAC_CHECK_EQ_INT(on, framebuffer_get_pixel(&g_other, 140 + x, 20 + y));
                ink += (on == INK_PRIMARY) ? 1u : 0u;
            }
        }
        HAC_CHECK(ink > 100u);
    }
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(a_line_answers_at_the_right_of_its_name);
    HAC_RUN(fingers_find_the_lines);
    HAC_RUN(what_is_written_has_room_in_every_language);
    HAC_RUN(each_line_begins_with_a_picture_of_its_own);
    HAC_RUN(beside_a_name_stands_what_the_line_is_for);
    HAC_RUN(a_version_may_be_of_any_characters);
    HAC_RUN(a_version_too_long_for_its_line_is_cut);
    HAC_RUN(the_angle_on_is_the_angle_back_turned_over);
    return hac_test_summary();
}
