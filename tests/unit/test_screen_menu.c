// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h): what is under a finger is what is drawn there. For each
// option the drawing is asked by choosing it, which turns it over: every pixel that does so
// must answer as that option. And in every language: what is written has room, and no
// character of it is missing. How it looks is the golden frames' (tests/golden/).

#include "ui/screen_menu.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/bar_signs.h"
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
// Clear of the frame's edges.
#define MARGIN_X 20
#define MARGIN_Y 6
#define BOTTOM_MARGIN 20

// As long as ESP-IDF lets one be (esp_app_desc_t), and as wide as git makes them.
#define LONGEST_VERSION "phase-6-languages-88-g0b480a1-d"

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;
static vm_signs_t g_signs;  // every one there, as wide as it can be: every_sign_there()

static air_reading_t every_sign_there(void)
{
    air_reading_t r;
    air_reading_init(&r);
    r.power_source = POWER_SOURCE_BATTERY;
    r.battery_percent = measurement_ok(100.0f, 0u, 3u);
    r.battery_bars = BATTERY_BARS;
    r.link = LINK_SENT;
    r.wifi_rssi_dbm = -50;
    r.touch = TOUCH_WORKS;
    r.usb = USB_LINK_SERIAL;
    return r;
}

static menu_answer_t answer_at(finger_at_t at)
{
    return screen_menu_answer(at.x, at.y);
}

// What of the menu's line `line` the options `a` and `b` of `item` change between them.
static bool changed_in_line(unsigned line, look_item_t item, uint8_t a, uint8_t b, rect_t *changed)
{
    look_t look = look_default();
    look.chosen[item] = a;
    screen_menu_render(&g_one, &look, &g_signs, LONGEST_VERSION);
    look.chosen[item] = b;
    screen_menu_render(&g_other, &look, &g_signs, LONGEST_VERSION);
    const size_t y = MENU_FIRST_LINE_Y + (size_t)line * MENU_LINE_H;
    framebuffer_t of_one;
    framebuffer_t of_other;
    framebuffer_init(&of_one, g_one_pixels + y * g_one.stride, MENU_LINE_H * g_one.stride, PANEL_W,
                     MENU_LINE_H, PIXFMT_GRAY4);
    framebuffer_init(&of_other, g_other_pixels + y * g_one.stride, MENU_LINE_H * g_one.stride,
                     PANEL_W, MENU_LINE_H, PIXFMT_GRAY4);
    const bool any = framebuffer_diff_dirty_rect(&of_one, &of_other, changed);
    changed->y = (uint16_t)(changed->y + y);
    return any;
}

// The first of two options is drawn at the left end of what they turn over, the second at its
// right end; each answers there, corner by corner, as itself.
static void check_corners(look_item_t item, uint8_t option, const rect_t *r)
{
    const uint16_t xs[] = {r->x, (uint16_t)(r->x + r->w - 1u)};
    const uint16_t ys[] = {r->y, (uint16_t)(r->y + r->h - 1u)};
    for (size_t i = 0u; i < 4u; ++i) {
        const menu_answer_t a = screen_menu_answer(xs[i % 2u], ys[i / 2u]);
        HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
        HAC_CHECK_EQ_INT(a.item, item);
        HAC_CHECK_EQ_INT(a.option, option);
    }
}

static void every_option_answers_where_it_is_drawn(void)
{
    for (unsigned item = 0u; item < LOOK_LANGUAGE; ++item) {
        const look_item_t kind = (look_item_t)item;
        for (uint8_t right = 1u; right < look_option_count(kind); ++right) {
            const uint8_t left = (uint8_t)(right - 1u);
            rect_t both;
            HAC_CHECK(changed_in_line(item, kind, left, right, &both));
            // Two options side by side, of one width.
            rect_t first = both;
            first.w = SCREEN_MENU_OPTION_W;
            check_corners(kind, left, &first);
            rect_t second = both;
            second.x = (uint16_t)(both.x + both.w - SCREEN_MENU_OPTION_W);
            second.w = SCREEN_MENU_OPTION_W;
            check_corners(kind, right, &second);
        }
    }
}

// Where the picture of a style is: right of the letter in its option.
static rect_t picture_of(uint8_t style)
{
    const finger_at_t middle = on_option(LOOK_STYLE, style);
    return (rect_t){
        .x = (uint16_t)(middle.x - 20u), .y = (uint16_t)(middle.y - 24u), .w = 80u, .h = 48u};
}

// How many pixels the pictures `a` of one frame and `b` of the other differ in.
static unsigned pictures_differ(const framebuffer_t *one, rect_t a, const framebuffer_t *other,
                                rect_t b)
{
    unsigned differ = 0u;
    for (int32_t y = 0; y < a.h; ++y) {
        for (int32_t x = 0; x < a.w; ++x) {
            const uint8_t of_a = framebuffer_get_pixel(one, a.x + x, a.y + y);
            const uint8_t of_b = framebuffer_get_pixel(other, b.x + x, b.y + y);
            differ += (of_a != of_b) ? 1u : 0u;
        }
    }
    return differ;
}

// Beside each letter the layout that is chosen, as that style has it: another picture in each
// style, and another for the other layout where a line or a card of it stands elsewhere, as all
// but the list's do. No other line changes with the layout.
static void a_styles_picture_is_of_the_chosen_layout(void)
{
    for (uint8_t style = 0u; style < STYLE_COUNT; ++style) {
        const rect_t picture = picture_of(style);
        rect_t changed;
        (void)changed_in_line(LOOK_STYLE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed);
        const unsigned differ = pictures_differ(&g_one, picture, &g_other, picture);
        HAC_CHECK((differ > 0u) == (style != STYLE_LIST));
        HAC_CHECK(
            !changed_in_line(LOOK_TEMPERATURE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed));
        HAC_CHECK(
            !changed_in_line(LOOK_PRESSURE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed));
        // The two that are not chosen, which are drawn in the same inks.
        const uint8_t next = (uint8_t)((style + 1u) % STYLE_COUNT);
        const uint8_t last = (uint8_t)((style + 2u) % STYLE_COUNT);
        look_t look = look_default();
        look.chosen[LOOK_STYLE] = style;
        screen_menu_render(&g_one, &look, &g_signs, NULL);
        HAC_CHECK(pictures_differ(&g_one, picture_of(next), &g_one, picture_of(last)) > 20u);
    }
}

// The tests of the other layers tap where fingers.h says.
static void a_tap_in_the_middle_of_an_option_chooses_it(void)
{
    for (unsigned item = 0u; item < LOOK_LANGUAGE; ++item) {
        for (uint8_t option = 0u; option < look_option_count((look_item_t)item); ++option) {
            const menu_answer_t a = answer_at(on_option((look_item_t)item, option));
            HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
            HAC_CHECK_EQ_INT(a.item, item);
            HAC_CHECK_EQ_INT(a.option, option);
        }
        // Past the last one there is nothing.
        const uint8_t none = look_option_count((look_item_t)item);
        HAC_CHECK_EQ_INT(answer_at(on_option((look_item_t)item, none)).action, MENU_NOTHING);
        // Nor is a line's name an option.
        HAC_CHECK_EQ_INT(answer_at(in_menu_line(item, 60u)).action, MENU_NOTHING);
    }
}

// The whole of such a line answers: its name, and the angle at its end.
static void the_header_leads_back_and_two_lines_open_other_screens(void)
{
    // All of the header, to the last row of the line under it.
    HAC_CHECK_EQ_INT(answer_at(on_title()).action, MENU_BACK);
    HAC_CHECK_EQ_INT(screen_menu_answer(0u, 0u).action, MENU_BACK);
    HAC_CHECK_EQ_INT(screen_menu_answer(PANEL_W - 1, 72u).action, MENU_BACK);
    HAC_CHECK_EQ_INT(screen_menu_answer(0u, 73u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer_at(on_the_languages()).action, MENU_LANGUAGES);
    HAC_CHECK_EQ_INT(answer_at(in_menu_line(LOOK_LANGUAGE, PANEL_W - 1)).action, MENU_LANGUAGES);
    HAC_CHECK_EQ_INT(answer_at(on_diagnostics()).action, MENU_DIAGNOSTICS);
    HAC_CHECK_EQ_INT(answer_at(in_menu_line(LOOK_ITEM_COUNT, PANEL_W - 1)).action,
                     MENU_DIAGNOSTICS);
    HAC_CHECK_EQ_INT(answer_at(on_a_reading()).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(screen_menu_answer(PANEL_W - 1, PANEL_H - 1).action, MENU_NOTHING);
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

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            if (framebuffer_get_pixel(&g_one, x, y) != gray) {
                return false;
            }
        }
    }
    return true;
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return all(INK_BACKGROUND, x0, y0, x1, y1);
}

// Of the menu's line `line`: where its picture is, before its name.
#define PICTURE_GAP 10
static rect_t before_the_name(unsigned line)
{
    return (rect_t){.x = MENU_MARGIN,
                    .y = (uint16_t)(MENU_FIRST_LINE_Y + line * MENU_LINE_H),
                    .w = SCREEN_MENU_NAME_X - PICTURE_GAP - MENU_MARGIN,
                    .h = MENU_LINE_H - 1};
}

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        screen_menu_render(&g_one, &look, &g_signs, LONGEST_VERSION);
        check(&look);
    }
}

// An option's frame holds what it says, which has some paper on every side.
#define FRAME_PX 2
#define PAPER_PX 5
static void check_what_the_options_say(const look_t *look)
{
    for (unsigned i = 0u; i < LOOK_LANGUAGE; ++i) {
        const look_item_t item = (look_item_t)i;
        for (uint8_t option = 0u; option < look_option_count(item); ++option) {
            const int32_t middle = on_option(item, option).x;
            const int32_t left = middle - SCREEN_MENU_OPTION_W / 2 + FRAME_PX;
            const int32_t right = middle + SCREEN_MENU_OPTION_W / 2 - FRAME_PX;
            const int32_t y = on_option(item, option).y;
            const uint8_t paper = (look->chosen[item] == option) ? INK_PRIMARY : INK_BACKGROUND;
            HAC_CHECK(all(paper, left, y - 20, left + PAPER_PX, y + 20));
            HAC_CHECK(all(paper, right - PAPER_PX, y - 20, right, y + 20));
            HAC_CHECK(!all(paper, left, y - 20, right, y + 20));
            if (item == LOOK_STYLE) {  // its letter and its picture
                const int32_t picture = picture_of(option).x;
                HAC_CHECK(all(paper, picture - PAPER_PX, y - 20, picture, y + 20));
            }
        }
    }
}

static void what_an_option_says_fits_it(void)
{
    in_every_language(check_what_the_options_say);
}

// Each option is black on white in one of two looks at the least.
static void check_its_characters(const look_t *look)
{
    look_t other = *look;
    for (uint8_t option = 0u; option < 2u; ++option) {
        for (unsigned item = 0u; item < LOOK_LANGUAGE; ++item) {
            other.chosen[item] = option;
        }
        screen_menu_render(&g_one, &other, &g_signs, NULL);
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_40, INK_PRIMARY, INK_BACKGROUND));
    }
}

static void no_character_of_it_is_missing(void)
{
    in_every_language(check_its_characters);
}

static void check_the_margins(const look_t *look)
{
    (void)look;
    HAC_CHECK(clear(0, 0, MARGIN_X, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MARGIN_X, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, 0, PANEL_W, MARGIN_Y));
    HAC_CHECK(clear(0, PANEL_H - BOTTOM_MARGIN, PANEL_W, PANEL_H));
    // A line's name ends before its options, and the language's before the angle.
    for (unsigned line = 0u; line < LOOK_ITEM_COUNT; ++line) {
        const int32_t y = MENU_FIRST_LINE_Y + (int32_t)line * MENU_LINE_H;
        HAC_CHECK(clear(SCREEN_MENU_OPTION_X - 20, y, SCREEN_MENU_OPTION_X, y + MENU_LINE_H - 1));
    }
    const int32_t y = MENU_FIRST_LINE_Y + LOOK_LANGUAGE * MENU_LINE_H;
    HAC_CHECK(clear(PANEL_W - 100, y, PANEL_W - 60, y + MENU_LINE_H - 1));
}

static void nothing_is_drawn_in_the_margins(void)
{
    in_every_language(check_the_margins);
}

// Against the English menu in `g_other`: the pictures are what does not change with the words.
static void check_the_pictures(const look_t *look)
{
    (void)look;
    for (unsigned line = 0u; line <= LOOK_ITEM_COUNT; ++line) {
        const rect_t picture = before_the_name(line);
        const int32_t bottom = picture.y + picture.h;
        HAC_CHECK_EQ_INT(pictures_differ(&g_one, picture, &g_other, picture), 0);
        HAC_CHECK(clear(picture.x + picture.w, picture.y, SCREEN_MENU_NAME_X, bottom));
        HAC_CHECK(!clear(SCREEN_MENU_NAME_X, picture.y, SCREEN_MENU_NAME_X + 30, bottom));
    }
}

static void each_line_begins_with_a_picture_of_its_own(void)
{
    const look_t english = look_default();
    screen_menu_render(&g_one, &english, &g_signs, NULL);
    screen_menu_render(&g_other, &english, &g_signs, NULL);
    for (unsigned line = 0u; line <= LOOK_ITEM_COUNT; ++line) {
        const rect_t picture = before_the_name(line);
        HAC_CHECK(!clear(picture.x, picture.y, picture.x + picture.w, picture.y + picture.h));
        for (unsigned other = 0u; other < line; ++other) {
            HAC_CHECK(pictures_differ(&g_one, picture, &g_one, before_the_name(other)) > 50u);
        }
    }
    in_every_language(check_the_pictures);
}

// --- the header, by the owner's drawing (docs/adr/0058-the-menu-and-the-look.md) -----

#define ANGLE_X 32
#define ANGLE_Y 20
#define ANGLE_W 18
#define ANGLE_H 32
#define HEADER_TITLE_X 68
#define HEADER_RULE_Y 70

static bool ink_at(int32_t x, int32_t y)
{
    return framebuffer_get_pixel(&g_one, x, y) != INK_BACKGROUND;
}

// The angle back, the page's name beside it in the menu's own words, and under both the line.
static void check_the_header(const look_t *look)
{
    static const icon_t *const back = &home_icons.back;
    HAC_CHECK_EQ_INT(back->width, ANGLE_W);
    HAC_CHECK_EQ_INT(back->height, ANGLE_H);
    HAC_CHECK(clear(0, 0, ANGLE_X, HEADER_RULE_Y));
    HAC_CHECK(clear(0, 0, HEADER_TITLE_X, ANGLE_Y));
    HAC_CHECK(clear(0, ANGLE_Y + ANGLE_H, HEADER_TITLE_X, HEADER_RULE_Y));
    HAC_CHECK(clear(ANGLE_X + ANGLE_W, 0, HEADER_TITLE_X, HEADER_RULE_Y));
    HAC_CHECK(ink_at(ANGLE_X, ANGLE_Y + ANGLE_H / 2));  // its point

    const char *title = language_of(look)->words[WORD_MENU];
    const font_t *font = &font_roboto_text_40;
    const int32_t end = HEADER_TITLE_X + gfx_measure_text_ink(font, title);
    HAC_CHECK(end < BAR_SIGNS_USB_X);
    HAC_CHECK(clear(end, 0, BAR_SIGNS_USB_X, HEADER_RULE_Y));  // no time, for no reading is here
    HAC_CHECK(!clear(BAR_SIGNS_USB_X, 0, PANEL_W, HEADER_RULE_Y));

    HAC_CHECK(clear(0, HEADER_RULE_Y - 3, PANEL_W, HEADER_RULE_Y));
    HAC_CHECK(
        all(INK_SECONDARY, MENU_MARGIN, HEADER_RULE_Y, PANEL_W - MENU_MARGIN, HEADER_RULE_Y + 3));
    HAC_CHECK(clear(0, HEADER_RULE_Y + 3, PANEL_W, HEADER_RULE_Y + 3 + MENU_BUTTON_Y));
}

static void its_header_leads_back_in_every_language(void)
{
    in_every_language(check_the_header);
}

// What the way to the menu does not change: each sign is where the home screen has it, and the
// same there.
static void the_headers_signs_are_the_home_screens(void)
{
    const air_reading_t r = every_sign_there();
    const look_t look = look_default();
    const time_zone_t zone = time_zone_eu(0);
    static view_model_t home;
    view_model_build(&home, &r, 0u, &zone, &look);
    screen_home_render(&g_other, &home, &look);
    screen_menu_render(&g_one, &look, &g_signs, NULL);
    for (int32_t y = 0; y < HEADER_RULE_Y; ++y) {
        for (int32_t x = BAR_SIGNS_USB_X; x < PANEL_W; ++x) {
            if (framebuffer_get_pixel(&g_one, x, y) != framebuffer_get_pixel(&g_other, x, y)) {
                HAC_CHECK_EQ_INT(x, y);
                return;
            }
        }
    }
}

// --- the version, on the line of the diagnostics -----------------------------------------

#define VERSION_Y (MENU_FIRST_LINE_Y + LOOK_ITEM_COUNT * MENU_LINE_H)
#define DESCRIBED_VERSION "v0.6.0-12-g6a20cee-dirty"  // as git has it between two tags

// Where the version stands, as what of the menu it alone changes: in black.
static rect_t version_place(const look_t *look, const char *version)
{
    screen_menu_render(&g_one, look, &g_signs, version);
    screen_menu_render(&g_other, look, &g_signs, NULL);
    rect_t r = {0};
    HAC_CHECK(framebuffer_diff_dirty_rect(&g_one, &g_other, &r));
    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        for (int32_t x = r.x; x < r.x + r.w; ++x) {
            const uint8_t level = framebuffer_get_pixel(&g_one, x, y);
            HAC_CHECK(level == INK_BACKGROUND || level == INK_PRIMARY);
            HAC_CHECK_EQ_INT(framebuffer_get_pixel(&g_other, x, y), INK_BACKGROUND);
        }
    }
    return r;
}

// Under the language's name, on the same line as its own, and all of it, in every language, as
// git describes a commit; of a longer one its beginning, which stays clear of the angle.
static void check_the_version(const look_t *look)
{
    const int32_t angle = PANEL_W - MENU_MARGIN - home_icons.on.width;
    char whole[LANGUAGE_TEXT_MAX];
    language_fill(whole, sizeof(whole), language_of(look)->words[WORD_FIRMWARE], DESCRIBED_VERSION);
    const rect_t r = version_place(look, DESCRIBED_VERSION);
    const int32_t end = SCREEN_MENU_OPTION_X + gfx_measure_text_ink(&font_roboto_version_30, whole);
    HAC_CHECK(r.y > VERSION_Y && r.y + r.h < VERSION_Y + MENU_LINE_H);
    HAC_CHECK(r.x >= SCREEN_MENU_OPTION_X && r.x < SCREEN_MENU_OPTION_X + 5);
    HAC_CHECK(abs(r.x + r.w - end) <= 1);  // the rectangle ends on an even column
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_version_30, INK_PRIMARY, INK_BACKGROUND));

    const rect_t longest = version_place(look, LONGEST_VERSION);
    HAC_CHECK(longest.x == r.x && longest.w >= r.w);
    HAC_CHECK(longest.x + longest.w <= angle - 20);
}

static void the_firmwares_version_is_on_the_line_of_the_diagnostics(void)
{
    in_every_language(check_the_version);
}

// An angle ends the lines that lead on, the header's turned over; a line of options has none.
static void the_angle_on_is_the_angle_back_turned_over(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look, &g_signs, NULL);
    const int32_t right = PANEL_W - MENU_MARGIN;
    static const unsigned k_lead_on[] = {LOOK_LANGUAGE, LOOK_ITEM_COUNT};
    for (size_t i = 0u; i < 2u; ++i) {
        const int32_t top =
            MENU_FIRST_LINE_Y + (int32_t)k_lead_on[i] * MENU_LINE_H + (MENU_LINE_H - ANGLE_H) / 2;
        for (int32_t y = 0; y < ANGLE_H; ++y) {
            for (int32_t x = 0; x < ANGLE_W; ++x) {
                HAC_CHECK(ink_at(right - 1 - x, top + y) == ink_at(ANGLE_X + x, ANGLE_Y + y));
            }
        }
    }
    for (unsigned line = 0u; line < LOOK_LANGUAGE; ++line) {
        const int32_t y = on_option((look_item_t)line, 0u).y;
        const int32_t options =
            on_option((look_item_t)line, look_option_count((look_item_t)line) - 1u).x +
            SCREEN_MENU_OPTION_W / 2 + 1;
        HAC_CHECK(clear(options, y - 20, PANEL_W, y + 20));
    }
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    const air_reading_t r = every_sign_there();
    view_model_build_signs(&g_signs, &r);
    HAC_RUN(every_option_answers_where_it_is_drawn);
    HAC_RUN(a_styles_picture_is_of_the_chosen_layout);
    HAC_RUN(a_tap_in_the_middle_of_an_option_chooses_it);
    HAC_RUN(the_header_leads_back_and_two_lines_open_other_screens);
    HAC_RUN(the_home_screens_title_ends_before_the_time_and_the_readings);
    HAC_RUN(what_an_option_says_fits_it);
    HAC_RUN(no_character_of_it_is_missing);
    HAC_RUN(nothing_is_drawn_in_the_margins);
    HAC_RUN(each_line_begins_with_a_picture_of_its_own);
    HAC_RUN(its_header_leads_back_in_every_language);
    HAC_RUN(the_headers_signs_are_the_home_screens);
    HAC_RUN(the_firmwares_version_is_on_the_line_of_the_diagnostics);
    HAC_RUN(the_angle_on_is_the_angle_back_turned_over);
    return hac_test_summary();
}
