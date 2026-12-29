// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h): a line for each page, which answers at the right of its name
// and nowhere else, and one that says which firmware runs. And in every language: what is written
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
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540

// As long as ESP-IDF lets one be (esp_app_desc_t), and as wide as git makes them.
#define LONGEST_VERSION "phase-6-languages-88-g0b480a1-d"

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;
static const vm_signs_t k_signs = {.battery = {.percent = "87", .bars = 3u},
                                   .wifi = VM_WIFI_STRONG,
                                   .broker = VM_BROKER_SENT,
                                   .touch = TOUCH_WORKS};

static const struct {
    menu_action_t opens;
    word_t name;
} k_lines[SCREEN_MENU_LINE_COUNT] = {
    [SCREEN_MENU_LOOK] = {MENU_LOOK, WORD_SCREEN},
    [SCREEN_MENU_LANGUAGES] = {MENU_LANGUAGES, WORD_LANGUAGE},
    [SCREEN_MENU_DIAGNOSTICS] = {MENU_DIAGNOSTICS, WORD_DIAGNOSTICS},
    [SCREEN_MENU_FIRMWARE] = {MENU_NOTHING, WORD_FIRMWARE},
};

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_one, x0, y0, x1, y1);
}

static int32_t top_of(unsigned line)
{
    return MENU_FIRST_LINE_Y + (int32_t)line * MENU_LINE_H;
}

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        screen_menu_render(&g_one, &look, &k_signs, LONGEST_VERSION);
        check(&look);
    }
}

// From where the longest name ends to the panel's edge, over the line's whole height; the name and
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
    } taps[] = {{on_title(), MENU_BACK},
                {on_the_look(), MENU_LOOK},
                {on_the_languages(), MENU_LANGUAGES},
                {on_diagnostics(), MENU_DIAGNOSTICS},
                {on_a_reading(), MENU_NOTHING}};
    for (size_t i = 0u; i < sizeof(taps) / sizeof(taps[0]); ++i) {
        HAC_CHECK_EQ_INT(screen_menu_answer(&look, taps[i].at.x, taps[i].at.y).action,
                         taps[i].action);
    }
}

// The way in is the title, whatever stands beside and under it is not.
static void the_home_screens_title_ends_before_the_time_and_the_readings(void)
{
    const finger_at_t title = on_title();
    HAC_CHECK(screen_home_on_title(title.x, title.y));
    HAC_CHECK(screen_home_on_title(0u, 0u));
    HAC_CHECK(screen_home_on_title(265u, 71u));
    HAC_CHECK(!screen_home_on_title(266u, title.y));
    HAC_CHECK(!screen_home_on_title(title.x, 72u));
    // All of the title is in it, and nothing of the arrow before the time.
    HAC_CHECK(SCREEN_HOME_TITLE_X + gfx_measure_text_ink(&font_roboto_text_40, SCREEN_HOME_TITLE) <
              SCREEN_HOME_TITLE_TARGET_W);
    HAC_CHECK(SCREEN_HOME_UPDATED_X > SCREEN_HOME_TITLE_TARGET_W);
    const finger_at_t reading = on_a_reading();
    HAC_CHECK(!screen_home_on_title(reading.x, reading.y));
}

// A name ends before the place that answers, and what stands beside it 20 px before the angle;
// nothing is in the panel's margins or under the last line, and no character is missing.
static void check_what_is_written(const look_t *look)
{
    const int32_t angle = PANEL_W - MENU_MARGIN - home_icons.on.width;
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const int32_t y = top_of(line);
        const int32_t bottom = y + MENU_LINE_H - 1;
        const char *name = language_of(look)->words[k_lines[line].name];
        const int32_t end = MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, name);
        HAC_CHECK(end <= SCREEN_MENU_TARGET_X);
        HAC_CHECK(!clear(MENU_NAME_X, y, end, bottom));
        HAC_CHECK(clear(end, y, MENU_VALUE_X, bottom));
        HAC_CHECK(clear(angle - 20, y, angle, bottom));
    }
    HAC_CHECK(clear(0, 0, MENU_MARGIN, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, top_of(SCREEN_MENU_LINE_COUNT) - 1, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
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
                    .h = MENU_LINE_H - 1};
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
    screen_menu_render(&g_one, &english, &k_signs, NULL);
    screen_menu_render(&g_other, &english, &k_signs, NULL);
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

// Whether `text`, and nothing else, stands beside the name of `line`, from `x` on and as heavy
// as that.
static bool says_at(int32_t x, unsigned line, const char *text)
{
    framebuffer_clear(&g_other, INK_BACKGROUND);
    (void)gfx_draw_text(&g_other, x, top_of(line) + MENU_BASELINE, &font_roboto_text_32, text,
                        INK_PRIMARY);
    const rect_t place = {.x = MENU_VALUE_X,
                          .y = (uint16_t)top_of(line),
                          .w = SCREEN_MENU_VALUE_W,
                          .h = MENU_LINE_H - 1};
    return pixels_that_differ(&g_one, place, &g_other, place) == 0u;
}

static bool says(unsigned line, const char *text)
{
    return says_at(MENU_VALUE_X, line, text);
}

// Each of them whole, one under the other, and none so near to a name that the two read as one:
// where a name is long they all stand further right.
static void check_the_values(const look_t *look)
{
    const language_t *language = language_of(look);
    int32_t x = MENU_VALUE_X;
    while (x < MENU_VALUE_X + 30 && !says_at(x, SCREEN_MENU_LANGUAGES, language->name)) {
        ++x;
    }
    bool no_further = x == MENU_VALUE_X;
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const int32_t bottom = top_of(line + 1u) - 1;
        HAC_CHECK(clear(x - 20, top_of(line), x, bottom));
        no_further = no_further || !clear(x - 22, top_of(line), x - 20, bottom);
    }
    HAC_CHECK(no_further);
    HAC_CHECK(says_at(x, SCREEN_MENU_LOOK, language->words[WORD_SCREEN_HOLDS]));
    HAC_CHECK(says_at(x, SCREEN_MENU_LANGUAGES, language->name));
    HAC_CHECK(says_at(x, SCREEN_MENU_FIRMWARE, LONGEST_VERSION));
    HAC_CHECK(says_at(x, SCREEN_MENU_DIAGNOSTICS, language->words[WORD_DIAGNOSTICS_HOLDS]));
}

static void beside_a_name_stands_what_the_line_is_for(void)
{
    in_every_language(check_the_values);
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, &k_signs, NULL);
    HAC_CHECK(says(SCREEN_MENU_FIRMWARE, ""));
}

// Whatever a tag is called: nobody asks the font first.
static void a_version_may_be_of_any_characters(void)
{
    static const char *const parts[] = {"0123456789.-_+/", "abcdefghijklmnopqr", "stuvwxyz",
                                        "ABCDEFGHIJKLMN", "OPQRSTUVWXYZ"};
    const look_t look = look_default();
    for (size_t i = 0u; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        screen_menu_render(&g_one, &look, &k_signs, parts[i]);
        HAC_CHECK(says(SCREEN_MENU_FIRMWARE, parts[i]));
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    }
}

// A tag may be as long as whoever makes it likes, and the line keeps its end free all the same.
static void a_version_too_long_for_its_line_is_cut(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, &k_signs, "a-branch-of-a-long-name-" LONGEST_VERSION);
    const int32_t end = MENU_VALUE_X + SCREEN_MENU_VALUE_W;
    const int32_t top = top_of(SCREEN_MENU_FIRMWARE);
    HAC_CHECK(!clear(end - 60, top, end, top + MENU_LINE_H - 1));
    HAC_CHECK(clear(end, top, PANEL_W, top + MENU_LINE_H - 1));
}

// An angle ends the lines that lead on, the header's turned over; the firmware's has none.
static void the_angle_on_is_the_angle_back_turned_over(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, &k_signs, NULL);
    const icon_t *back = &home_icons.back;
    const int32_t right = PANEL_W - MENU_MARGIN;
    for (unsigned line = 0u; line < SCREEN_MENU_LINE_COUNT; ++line) {
        const int32_t top = top_of(line) + (MENU_LINE_H - back->height) / 2;
        if (k_lines[line].opens == MENU_NOTHING) {
            HAC_CHECK(clear(right - back->width, top_of(line), right, top_of(line + 1u) - 1));
            continue;
        }
        unsigned ink = 0u;
        for (int32_t y = 0; y < back->height; ++y) {
            for (int32_t x = 0; x < back->width; ++x) {
                const bool on = !clear(right - 1 - x, top + y, right - x, top + y + 1);
                HAC_CHECK(on == !clear(32 + x, 20 + y, 33 + x, 21 + y));
                ink += on ? 1u : 0u;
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
    HAC_RUN(the_home_screens_title_ends_before_the_time_and_the_readings);
    HAC_RUN(what_is_written_has_room_in_every_language);
    HAC_RUN(each_line_begins_with_a_picture_of_its_own);
    HAC_RUN(beside_a_name_stands_what_the_line_is_for);
    HAC_RUN(a_version_may_be_of_any_characters);
    HAC_RUN(a_version_too_long_for_its_line_is_cut);
    HAC_RUN(the_angle_on_is_the_angle_back_turned_over);
    return hac_test_summary();
}
