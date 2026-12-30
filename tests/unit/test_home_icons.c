// SPDX-License-Identifier: Apache-2.0
//
// The icons as they reach the panel (core/ui/icons/home_icons.generated.c): bits, after the
// scaling and the threshold of apps/tools/icon_gen/generate_icons.py, which move an edge by a
// pixel where it falls between two. At 34 pixels that is a third of a stroke: marks of one kind
// came out unlike, a wall thicker than the other, a mark grown together with what is beside it.
//
// The bar's icons and the battery are test_screen_home_layout.c's too.

#include <stddef.h>
#include <stdint.h>

#include "hac_test.h"
#include "pictures.h"
#include "ui/home_icons.h"

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#define SIDES 2u  // a quantity's symbol comes in two

typedef struct {
    int32_t from;
    int32_t to;  // the last one
} run_t;

static void check_runs(const icon_t *icon, bool in_column, int32_t at, const run_t *runs,
                       size_t count, const char *what)
{
    const int32_t length = in_column ? icon->height : icon->width;
    size_t found = 0u;
    for (int32_t i = 0; i < length; ++i) {
        const bool here = in_column ? picture_has(icon, at, i) : picture_has(icon, i, at);
        bool wanted = false;
        for (size_t r = 0u; r < count; ++r) {
            wanted = wanted || (i >= runs[r].from && i <= runs[r].to);
        }
        found += (here == wanted) ? 0u : 1u;
    }
    hac_test_check(found == 0u, "strokes where they are to be, of one thickness", what, __LINE__);
}

static void check_shape(const shape_t *shape, shape_t wanted, const char *what)
{
    hac_test_check(shape->x == wanted.x && shape->y == wanted.y && shape->w == wanted.w &&
                       shape->h == wanted.h && shape->pixels == wanted.pixels,
                   "a shape in its place", what, __LINE__);
}

// --- what is measured ----------------------------------------------------------------

static const icon_t *symbol(quantity_t quantity, size_t side)
{
    return (side == 0u) ? &home_icons.symbol_34[quantity] : &home_icons.symbol_40[quantity];
}

// The tube's walls, the white on either side of the mercury and the mercury: three pixels each.
static void the_thermometers_walls_are_alike(void)
{
    static const run_t k_runs[SIDES][3] = {{{7, 9}, {13, 15}, {19, 21}},
                                           {{10, 12}, {16, 18}, {22, 24}}};
    static const int32_t k_shapes[SIDES] = {4, 5};  // the glass, the mercury and the marks
    shape_t shapes[PICTURE_SHAPES_MAX];
    for (size_t side = 0u; side < SIDES; ++side) {
        const icon_t *thermometer = symbol(QUANTITY_TEMPERATURE, side);
        check_runs(thermometer, false, 15, k_runs[side], 3u, "the thermometer");
        HAC_CHECK_EQ_INT(picture_shapes(thermometer, shapes), k_shapes[side]);
        HAC_CHECK_EQ_INT(picture_holes(thermometer, shapes), 1);
    }
}

// Even but for the light on it, an arc at the lower left that stands free in it and has two ends
// alike: turned over about the slant between them it is the same.
static void the_drop_is_even_and_has_a_light_on_it(void)
{
    for (size_t side = 0u; side < SIDES; ++side) {
        const icon_t *drop = symbol(QUANTITY_HUMIDITY, side);
        shape_t shapes[PICTURE_SHAPES_MAX];
        shape_t hole[PICTURE_SHAPES_MAX];
        HAC_CHECK_EQ_INT(picture_shapes(drop, shapes), 2);
        HAC_CHECK_EQ_INT(picture_holes(drop, hole), 1);
        const shape_t light = shapes[1];
        HAC_CHECK_EQ_INT(picture_uneven_across(drop), 2 * light.pixels);
        HAC_CHECK(light.x + light.w <= drop->width / 2);
        HAC_CHECK_EQ_INT(light.w, light.h);
        for (int32_t y = 0; y < light.h; ++y) {
            for (int32_t x = 0; x < light.w; ++x) {
                HAC_CHECK(picture_has(drop, light.x + x, light.y + y) ==
                          picture_has(drop, light.x + light.w - 1 - y, light.y + light.h - 1 - x));
            }
        }
    }
}

#define GAUGE_MARK_SIDE 4
#define GAUGE_MARK_PIXELS 12

// Its rim, three marks and the needle with its hub, none of which touches another.
static void the_gauges_parts_stand_apart(void)
{
    for (size_t side = 0u; side < SIDES; ++side) {
        shape_t shapes[PICTURE_SHAPES_MAX];
        int32_t marks = 0;
        const int32_t count = picture_shapes(symbol(QUANTITY_PRESSURE, side), shapes);
        HAC_CHECK_EQ_INT(count, 5);
        for (int32_t i = 0; i < count; ++i) {
            marks += shapes[i].w == GAUGE_MARK_SIDE && shapes[i].h == GAUGE_MARK_SIDE &&
                     shapes[i].pixels == GAUGE_MARK_PIXELS;
        }
        HAC_CHECK_EQ_INT(marks, 3);
    }
}

// Two gusts and a straight one between them.
static void the_wind_is_of_one_thickness(void)
{
    static const run_t k_runs[SIDES][3] = {{{11, 13}, {17, 19}, {23, 25}},
                                           {{11, 13}, {18, 20}, {25, 27}}};
    shape_t shapes[PICTURE_SHAPES_MAX];
    for (size_t side = 0u; side < SIDES; ++side) {
        const icon_t *wind = symbol(QUANTITY_CO2, side);
        check_runs(wind, true, 11, k_runs[side], 3u, "the wind");
        HAC_CHECK_EQ_INT(picture_shapes(wind, shapes), 3);
        HAC_CHECK_EQ_INT(picture_holes(wind, shapes), 0);  // its curls are open
    }
}

// One line all around, and within it one white that the vein does not cut in two.
static void the_leaf_is_whole(void)
{
    shape_t shapes[PICTURE_SHAPES_MAX];
    for (size_t side = 0u; side < SIDES; ++side) {
        const icon_t *leaf = symbol(QUANTITY_IAQ, side);
        HAC_CHECK_EQ_INT(picture_shapes(leaf, shapes), 1);
        HAC_CHECK_EQ_INT(picture_holes(leaf, shapes), 1);
    }
}

// Three atoms alike, two above and one below, and what is between the three.
static void the_molecules_atoms_are_alike(void)
{
    static const int32_t k_pixels[SIDES] = {32, 52};
    for (size_t side = 0u; side < SIDES; ++side) {
        const icon_t *molecule = symbol(QUANTITY_GAS_RESISTANCE, side);
        shape_t holes[PICTURE_SHAPES_MAX];
        HAC_CHECK_EQ_INT(picture_holes(molecule, holes), 4);
        HAC_CHECK_EQ_INT(holes[0].pixels, k_pixels[side]);
        HAC_CHECK(picture_boxes_alike(molecule, &holes[0], &holes[1]));
        HAC_CHECK(picture_boxes_alike(molecule, &holes[0], &holes[3]));
        HAC_CHECK_EQ_INT(picture_uneven_across(molecule), 0);
    }
}

// --- the marks and what stands for a number ------------------------------------------

// One ring around five faces, and open eyes in one place.
static void the_faces_are_one_face(void)
{
    static const shape_t k_ring = {0, 0, 32, 32, 272};
    static const shape_t k_eyes[] = {{8, 11, 4, 4, 12}, {20, 11, 4, 4, 12}};
    static const char *const k_names[AIR_LEVEL_COUNT] = {[AIR_LEVEL_EXCELLENT] = "excellent",
                                                         [AIR_LEVEL_GOOD] = "good",
                                                         [AIR_LEVEL_FAIR] = "fair",
                                                         [AIR_LEVEL_POOR] = "poor",
                                                         [AIR_LEVEL_VERY_POOR] = "very poor"};
    for (unsigned level = AIR_LEVEL_EXCELLENT; level < AIR_LEVEL_COUNT; ++level) {
        const icon_t *face = &home_icons.face_32[level];
        shape_t shapes[PICTURE_SHAPES_MAX];
        HAC_CHECK_EQ_INT(picture_uneven_across(face), 0);
        HAC_CHECK_EQ_INT(picture_shapes(face, shapes), 4);  // the ring, two eyes, a mouth
        check_shape(&shapes[0], k_ring, k_names[level]);
        if (level != AIR_LEVEL_EXCELLENT) {  // the best one's are shut
            check_shape(&shapes[1], k_eyes[0], k_names[level]);
            check_shape(&shapes[2], k_eyes[1], k_names[level]);
        }
    }
}

// The hands stand free within the clock; of the question its hook and its point, each within the
// disc.
static void the_marks_parts_stand_apart(void)
{
    const icon_t *const marks[] = {home_icons.mark_28, home_icons.mark_34};
    shape_t shapes[PICTURE_SHAPES_MAX];
    for (size_t side = 0u; side < COUNT_OF(marks); ++side) {
        HAC_CHECK_EQ_INT(picture_shapes(&marks[side][VM_MARK_STALE], shapes), 2);
        HAC_CHECK_EQ_INT(picture_holes(&marks[side][VM_MARK_STALE], shapes), 1);
        HAC_CHECK_EQ_INT(picture_shapes(&marks[side][VM_MARK_LOW_ACCURACY], shapes), 1);
        HAC_CHECK_EQ_INT(picture_holes(&marks[side][VM_MARK_LOW_ACCURACY], shapes), 2);
    }
}

static void the_dot_is_round(void)
{
    HAC_CHECK_EQ_INT(picture_uneven_across(&home_icons.dot), 0);
    HAC_CHECK_EQ_INT(picture_uneven_down(&home_icons.dot), 0);
}

static const icon_t *const k_states[] = {home_icons.state_60, home_icons.state_72,
                                         home_icons.state_110, home_icons.state_130};

// Its glass is one line, open at the neck, with sand above and below.
static void an_hourglass_is_even(void)
{
    static const int32_t k_side_walls[] = {4, 5, 7, 8};
    for (size_t i = 0u; i < COUNT_OF(k_states); ++i) {
        const icon_t *hourglass = &k_states[i][VAL_WARMUP];
        shape_t shapes[PICTURE_SHAPES_MAX];
        HAC_CHECK_EQ_INT(picture_uneven_across(hourglass), 0);
        HAC_CHECK_EQ_INT(picture_shapes(hourglass, shapes), 2);
        HAC_CHECK_EQ_INT(picture_holes(hourglass, shapes), 1);
        // Halfway from the lid to where the walls turn in.
        const int32_t y = hourglass->height / 6;
        int32_t x = 0;
        while (x < hourglass->width && !picture_has(hourglass, x, y)) {
            ++x;
        }
        int32_t wall = 0;
        while (x + wall < hourglass->width && picture_has(hourglass, x + wall, y)) {
            ++wall;
        }
        HAC_CHECK_EQ_INT(wall, k_side_walls[i]);
    }
}

static void a_cross_is_even(void)
{
    for (size_t i = 0u; i < COUNT_OF(k_states); ++i) {
        const icon_t *cross = &k_states[i][VAL_ERROR];
        HAC_CHECK_EQ_INT(picture_uneven_across(cross), 0);
        HAC_CHECK_EQ_INT(picture_uneven_down(cross), 0);
    }
}

// In the middle of its field, which stands where a number's digits do.
static void a_dash_is_in_the_middle(void)
{
    static const run_t k_rows[] = {{27, 32}, {32, 39}, {49, 60}, {58, 71}};
    for (size_t i = 0u; i < COUNT_OF(k_states); ++i) {
        const icon_t *dash = &k_states[i][VAL_UNAVAILABLE];
        check_runs(dash, true, dash->width / 2, &k_rows[i], 1u, "the dash");
        HAC_CHECK_EQ_INT(picture_uneven_across(dash), 0);
        HAC_CHECK_EQ_INT(picture_uneven_down(dash), 0);
    }
}

// --- the bar and the menu ------------------------------------------------------------

// What springs from under the finger: a pair of rays above, a pair at the sides.
static void touchs_rays_are_alike(void)
{
    static const shape_t k_rays[] = {
        {9, 0, 11, 9, 51}, {38, 0, 11, 9, 51}, {0, 12, 14, 5, 62}, {44, 12, 14, 5, 62}};
    static const size_t k_among_the_shapes[] = {0u, 1u, 3u, 4u};  // the hand is the third
    shape_t shapes[PICTURE_SHAPES_MAX];
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.touch[TOUCH_WORKS], shapes), 5);
    for (size_t i = 0u; i < COUNT_OF(k_rays); ++i) {
        check_shape(&shapes[k_among_the_shapes[i]], k_rays[i], "a ray");
    }
}

// None touches the cloud, and a dot is a dot whichever of the three it is.
static void what_a_cloud_says_stands_free_in_it(void)
{
    static const shape_t k_stem = {26, 11, 6, 15, 90};
    static const shape_t k_point = {26, 30, 6, 6, 36};
    static const shape_t k_dots[] = {{14, 25, 6, 6, 32}, {26, 25, 6, 6, 32}, {38, 25, 6, 6, 32}};
    shape_t shapes[PICTURE_SHAPES_MAX];
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.broker[VM_BROKER_FAILED], shapes), 3);
    check_shape(&shapes[1], k_stem, "the stem of the !");
    check_shape(&shapes[2], k_point, "the point of the !");
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.broker[VM_BROKER_BEHIND], shapes), 4);
    for (size_t i = 0u; i < COUNT_OF(k_dots); ++i) {
        check_shape(&shapes[1u + i], k_dots[i], "one of the three dots");
    }
}

// An arrow bent back against the clock: one line, open at both ends and at its head, whose two
// strokes meet at the lower left and leave the corner between them white.
static void the_arrow_before_the_time_is_open(void)
{
    const icon_t *arrow = &home_icons.updated;
    HAC_CHECK_EQ_INT(arrow->width, 30);
    HAC_CHECK_EQ_INT(arrow->height, 28);
    shape_t shapes[PICTURE_SHAPES_MAX];
    HAC_CHECK_EQ_INT(picture_shapes(arrow, shapes), 1);
    HAC_CHECK_EQ_INT(picture_holes(arrow, shapes), 0);
    HAC_CHECK(picture_has(arrow, 2, 5) && picture_has(arrow, 9, 12));  // its two strokes
    HAC_CHECK(!picture_has(arrow, 6, 2) && !picture_has(arrow, 7, 17));
}

// What is said of the card stands under its contacts and within its line, but for a failure, which
// crosses it out from the sign's top to its foot; and each status can be told from any other.
static void what_a_card_says_stands_free_in_it(void)
{
    static const struct {
        card_status_t card;
        int32_t parts;  // beside the card's own line, or alone over it in a grey
    } k_marks[] = {{CARD_RECORDING, 1}, {CARD_LENT, 2}, {CARD_LOW, 2}};
    shape_t shapes[PICTURE_SHAPES_MAX];
    const int32_t card = picture_shapes(&home_icons.card, shapes);
    for (size_t i = 0u; i < COUNT_OF(k_marks); ++i) {
        const icon_t *now = &home_icons.card_now[k_marks[i].card];
        HAC_CHECK_EQ_INT(picture_shapes(now, shapes), card + k_marks[i].parts);
    }
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.card_now[CARD_SEARCHING], shapes), 3);
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.card_now[CARD_EJECTED], shapes), 2);
    HAC_CHECK_EQ_INT(home_icons.card_now[CARD_ABSENT].width, 0);
    static const card_status_t k_failures[] = {CARD_UNAVAILABLE, CARD_LOST, CARD_UNREADABLE,
                                               CARD_FAILED};
    for (size_t i = 0u; i < COUNT_OF(k_failures); ++i) {
        const icon_t *across = &home_icons.card_now[k_failures[i]];
        HAC_CHECK_EQ_INT(picture_shapes(across, shapes), 1);
        HAC_CHECK(shapes[0].h == across->height && shapes[0].w < across->width);
    }
}

static void the_menus_pictures_are_even(void)
{
    static const shape_t k_paints[] = {
        {17, 6, 5, 5, 21}, {9, 8, 5, 5, 21}, {24, 12, 5, 5, 21}, {6, 16, 5, 5, 21}};
    shape_t shapes[PICTURE_SHAPES_MAX];
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.style, shapes), 5);
    for (size_t i = 0u; i < COUNT_OF(k_paints); ++i) {
        check_shape(&shapes[1u + i], k_paints[i], "a paint of the palette");
    }
    HAC_CHECK_EQ_INT(picture_uneven_across(&home_icons.firmware), 0);
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.firmware, shapes), 2);  // the arrow and its tray
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.diagnostics, shapes), 1);
}

int main(void)
{
    HAC_RUN(the_thermometers_walls_are_alike);
    HAC_RUN(the_drop_is_even_and_has_a_light_on_it);
    HAC_RUN(the_gauges_parts_stand_apart);
    HAC_RUN(the_wind_is_of_one_thickness);
    HAC_RUN(the_leaf_is_whole);
    HAC_RUN(the_molecules_atoms_are_alike);
    HAC_RUN(the_faces_are_one_face);
    HAC_RUN(the_marks_parts_stand_apart);
    HAC_RUN(the_dot_is_round);
    HAC_RUN(an_hourglass_is_even);
    HAC_RUN(a_cross_is_even);
    HAC_RUN(a_dash_is_in_the_middle);
    HAC_RUN(touchs_rays_are_alike);
    HAC_RUN(what_a_cloud_says_stands_free_in_it);
    HAC_RUN(the_arrow_before_the_time_is_open);
    HAC_RUN(what_a_card_says_stands_free_in_it);
    HAC_RUN(the_menus_pictures_are_even);
    return hac_test_summary();
}
