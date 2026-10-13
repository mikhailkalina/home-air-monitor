// SPDX-License-Identifier: Apache-2.0
//
// The emulated panel's own behaviour, shared by the windowed and the headless
// display adapters.
//
// The case that matters is the last one: a caller that keeps asking for
// partial refreshes past the budget gets a full refresh anyway, and it is
// recorded as forced. That is the simulator standing in for hardware the
// vendor says would be damaged, so it has to hold whether or not anyone is
// looking at a window.
//
// The timings are measured (epd_emulation.h). Two kinds of check hold them:
// the shape of the model -- partial refreshes cost by rows, not by area -- and
// the size of the lie, against the phase-2c measurements themselves, so an
// edit to the constants that drifts away from the glass fails here rather
// than going unnoticed.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "domain/measurement.h"
#include "epd_emulation.h"
#include "epd_model.h"
#include "hac_test.h"
#include "ui/framebuffer.h"
#include "ui/gfx.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define TEST_BUDGET 4u

static rect_t make_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    rect_t r;

    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    return r;
}

static void a_null_area_means_the_whole_panel(void)
{
    epd_model_t m;
    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    const rect_t all = epd_model_clip(&m, NULL);
    HAC_CHECK_EQ_INT(all.x, 0);
    HAC_CHECK_EQ_INT(all.y, 0);
    HAC_CHECK_EQ_INT(all.w, PANEL_W);
    HAC_CHECK_EQ_INT(all.h, PANEL_H);
}

static void an_oversized_area_is_clipped_and_an_offscreen_one_is_empty(void)
{
    epd_model_t m;
    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    const rect_t over = make_rect(900u, 500u, 400u, 400u);
    const rect_t clipped = epd_model_clip(&m, &over);
    HAC_CHECK_EQ_INT(clipped.w, PANEL_W - 900);
    HAC_CHECK_EQ_INT(clipped.h, PANEL_H - 500);

    const rect_t outside = make_rect(PANEL_W, 0u, 10u, 10u);
    const rect_t empty = epd_model_clip(&m, &outside);
    HAC_CHECK_EQ_INT(empty.w, 0);
    HAC_CHECK_EQ_INT(empty.h, 0);
}

static void a_partial_refresh_costs_by_rows_not_by_area(void)
{
    epd_model_t m;
    epd_flush_t narrow;
    epd_flush_t wide;
    epd_flush_t tall;

    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    // Same rows, four times the area: the same time. 960x228 and 240x228
    // measured 646.8 and 646.6 ms on the panel.
    const rect_t narrow_rect = make_rect(0u, 0u, 240u, 228u);
    const rect_t wide_rect = make_rect(0u, 0u, PANEL_W, 228u);
    epd_model_flush(&m, &narrow_rect, REFRESH_PARTIAL, NULL, NULL, &narrow);
    epd_model_flush(&m, &wide_rect, REFRESH_PARTIAL, NULL, NULL, &wide);
    HAC_CHECK_EQ_U64(narrow.duration_ms, wide.duration_ms);

    // More rows, same width: longer.
    const rect_t tall_rect = make_rect(0u, 0u, 240u, PANEL_H);
    epd_model_flush(&m, &tall_rect, REFRESH_PARTIAL, NULL, NULL, &tall);
    HAC_CHECK(tall.duration_ms > narrow.duration_ms);

    // Fast mono is the same shape at a sixth of the passes: cheaper per row.
    epd_flush_t mono;
    epd_model_flush(&m, &narrow_rect, REFRESH_FAST_MONO, NULL, NULL, &mono);
    HAC_CHECK(mono.duration_ms < narrow.duration_ms);
}

// A full refresh and a clear cover the area asked for, like any other mode
// (docs/adr/0010); NULL is the whole panel, whose clear is the measured one.
static void full_and_clear_cover_the_area_asked_for(void)
{
    epd_model_t m;
    epd_flush_t f;

    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    epd_model_flush(&m, NULL, REFRESH_CLEAR, NULL, NULL, &f);
    HAC_CHECK_EQ_U64(f.duration_ms, EPD_SIM_CLEAR_REFRESH_MS);
    HAC_CHECK_EQ_U64(f.clear_ms, EPD_SIM_CLEAR_REFRESH_MS);
    HAC_CHECK_EQ_INT(f.area_percent, 100);

    const rect_t band = make_rect(0u, 110u, PANEL_W, 76u);
    epd_model_flush(&m, &band, REFRESH_CLEAR, NULL, NULL, &f);
    HAC_CHECK_EQ_INT(f.area.y, 110);
    HAC_CHECK_EQ_INT(f.area.h, 76);
    HAC_CHECK(f.clear_ms < EPD_SIM_CLEAR_REFRESH_MS / 2u);

    epd_model_flush(&m, &band, REFRESH_FULL, NULL, NULL, &f);
    HAC_CHECK_EQ_INT(f.area.h, 76);
    HAC_CHECK_EQ_U64(f.changed_rows, 76u);
    HAC_CHECK(f.duration_ms > f.clear_ms);
    HAC_CHECK(f.duration_ms < 2000u);  // well under the whole panel's 3.3-3.7 s
}

// The model checks the policy's arithmetic: a full refresh of part of the
// panel resets the budget only if it covers every partial refresh since the
// last full one.
static void a_regional_full_refresh_resets_the_budget_only_if_it_covers_the_partials(void)
{
    epd_model_t m;
    epd_flush_t f;
    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    const rect_t headline = make_rect(28u, 132u, 262u, 49u);
    const rect_t grid = make_rect(250u, 330u, 120u, 30u);
    epd_model_flush(&m, &headline, REFRESH_PARTIAL, NULL, NULL, &f);
    epd_model_flush(&m, &grid, REFRESH_PARTIAL, NULL, NULL, &f);
    HAC_CHECK_EQ_U64(m.partials_since_full, 2u);

    // Only the headline: the grid's history is left behind.
    epd_model_flush(&m, &headline, REFRESH_FULL, NULL, NULL, &f);
    HAC_CHECK(f.left_history);
    HAC_CHECK_EQ_U64(m.partials_since_full, 2u);
    HAC_CHECK_EQ_U64(m.uncovered_full_count, 1u);

    // The union of both: every pixel with history is refreshed.
    const rect_t both = rect_union(&headline, &grid);
    epd_model_flush(&m, &both, REFRESH_FULL, NULL, NULL, &f);
    HAC_CHECK(!f.left_history);
    HAC_CHECK_EQ_U64(m.partials_since_full, 0u);
}

// --- rows the drive touches ------------------------------------------------

// One GRAY4 panel and one glass, both white.
static uint8_t s_pixels[(PANEL_W / 2u) * PANEL_H];
static uint8_t s_glass[PANEL_W * PANEL_H];

static framebuffer_t white_frame(void)
{
    framebuffer_t fb;
    framebuffer_init(&fb, s_pixels, sizeof(s_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_clear(&fb, EPD_MODEL_GRAY4_WHITE);
    memset(s_glass, EPD_MODEL_GRAY4_WHITE, sizeof(s_glass));
    return fb;
}

// What the product's partial refreshes look like: two separate bands changing
// inside one bounding rectangle, with untouched rows between them. EPDiy skips
// the untouched rows, and so must the model -- on the panel, the product's
// 824 x 228 rectangle takes ~400 ms, not the 646 its height would say.
static void a_partial_refresh_counts_only_the_rows_that_changed(void)
{
    framebuffer_t fb = white_frame();
    gfx_fill_rect(&fb, 0, 10, 100, 10, 0u);   // rows 10-19
    gfx_fill_rect(&fb, 0, 200, 100, 10, 0u);  // rows 200-209

    epd_model_t m;
    epd_flush_t f;
    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    const rect_t r = make_rect(0u, 0u, 824u, 228u);
    epd_model_flush(&m, &r, REFRESH_PARTIAL, &fb, s_glass, &f);
    HAC_CHECK_EQ_U64(f.changed_rows, 20u);
    // EPDiy also writes the first two rows of each unchanged run: rows 0-1,
    // 20-21 and 210-211 here.
    HAC_CHECK_EQ_U64(f.written_rows, 26u);

    epd_flush_t every_row;
    epd_model_flush(&m, &r, REFRESH_PARTIAL, NULL, NULL, &every_row);
    HAC_CHECK_EQ_U64(every_row.changed_rows, 228u);
    HAC_CHECK(f.duration_ms < every_row.duration_ms);

    // A change outside the rectangle is not this flush's business: EPDiy
    // computes the difference over the rectangle, finds none and draws nothing.
    const rect_t below = make_rect(0u, 300u, 824u, 100u);
    epd_model_flush(&m, &below, REFRESH_PARTIAL, &fb, s_glass, &f);
    HAC_CHECK_EQ_U64(f.changed_rows, 0u);
    HAC_CHECK_EQ_U64(f.written_rows, 0u);
    HAC_CHECK(f.duration_ms < 25u);  // the difference pass over 100 rows only
}

// A full refresh is the clear plus GC16 over the rows that are not white; a
// white frame needs no GC16 pass at all.
static void a_full_refresh_costs_the_clear_plus_its_non_white_rows(void)
{
    framebuffer_t fb = white_frame();

    epd_model_t m;
    epd_flush_t f;
    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    epd_model_flush(&m, NULL, REFRESH_FULL, &fb, s_glass, &f);
    HAC_CHECK_EQ_U64(f.changed_rows, 0u);
    // The clear, and the whole panel's difference pass that finds nothing.
    HAC_CHECK(f.duration_ms >= EPD_SIM_CLEAR_REFRESH_MS);
    HAC_CHECK(f.duration_ms <= EPD_SIM_CLEAR_REFRESH_MS + 110u);

    // The glass plays no part: after the clear, what counts is "not white".
    gfx_fill_rect(&fb, 0, 100, 10, 30, 7u);
    memset(s_glass, 0u, sizeof(s_glass));
    epd_model_flush(&m, NULL, REFRESH_FULL, &fb, s_glass, &f);
    HAC_CHECK_EQ_U64(f.changed_rows, 30u);
    HAC_CHECK(f.duration_ms > EPD_SIM_CLEAR_REFRESH_MS + 110u);
}

// --- how far the model is from the glass -----------------------------------
//
// Means measured by apps/firmware_esp32/main/epd_calibration.c on 2026-10-13
// (docs/adr/0008-panel-timing.md): ten samples per case for the timing
// shapes, and the ghosting probe's own partial refreshes of the CO2 headline,
// whose rectangles are the product's. The model is held to 1 % on all of them.
typedef struct {
    refresh_mode_t mode;
    uint16_t w;
    uint16_t h;
    uint32_t measured_us;
} measured_case_t;

static const measured_case_t k_measured[] = {
    {REFRESH_PARTIAL, 960u, 540u, 1206117u},  {REFRESH_PARTIAL, 960u, 228u, 646803u},
    {REFRESH_PARTIAL, 240u, 228u, 646623u},   {REFRESH_PARTIAL, 240u, 60u, 345018u},
    {REFRESH_PARTIAL, 866u, 76u, 376080u},  // headline + level banner
    {REFRESH_PARTIAL, 458u, 55u, 338438u},  // headline, digit count changing
    {REFRESH_PARTIAL, 438u, 49u, 327600u},  // headline, the common case
    {REFRESH_FAST_MONO, 960u, 540u, 442912u}, {REFRESH_FAST_MONO, 240u, 228u, 211183u},
    {REFRESH_FAST_MONO, 240u, 60u, 86435u},   {REFRESH_CLEAR, 960u, 540u, 2455869u},
};

#define MODEL_TOLERANCE_PERCENT 1u

static bool within_percent(uint32_t model_ms, uint32_t measured_us, uint32_t percent)
{
    const uint64_t model_us = (uint64_t)model_ms * 1000u;
    const uint64_t diff =
        (model_us > measured_us) ? model_us - measured_us : (uint64_t)measured_us - model_us;
    return diff * 100u <= (uint64_t)measured_us * percent;
}

static void the_model_is_within_one_percent_of_every_measured_case(void)
{
    epd_model_t m;
    epd_model_init(&m, PANEL_W, PANEL_H, 1000u);  // budget out of the way

    for (size_t i = 0u; i < sizeof(k_measured) / sizeof(k_measured[0]); ++i) {
        const measured_case_t *c = &k_measured[i];
        const rect_t r = make_rect(0u, 0u, c->w, c->h);

        epd_flush_t f;
        epd_model_flush(&m, &r, c->mode, NULL, NULL, &f);
        HAC_CHECK(within_percent(f.duration_ms, c->measured_us, MODEL_TOLERANCE_PERCENT));
    }
}

// Full refreshes depend on content, so they are checked against content: a
// solid frame (every row non-white, as the measured black fill and grey ramp
// were), and screen_home rendered from the very reading the calibration run
// rendered (apps/firmware_esp32/main/epd_calibration.c, render_home() with
// CO2 600 ppm, 22 C, 45 %).
static void a_full_refresh_matches_the_panel_for_solid_content_and_screen_home(void)
{
    const uint32_t solid_fill_us = 3660569u;
    const uint32_t screen_home_us = 3324863u;
    const uint64_t now_ms = 1000u;

    epd_model_t m;
    epd_flush_t f;
    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    epd_model_flush(&m, NULL, REFRESH_FULL, NULL, NULL, &f);
    HAC_CHECK(within_percent(f.duration_ms, solid_fill_us, MODEL_TOLERANCE_PERCENT));

    framebuffer_t fb = white_frame();
    air_reading_t reading;
    air_reading_init(&reading);
    reading.co2_ppm = measurement_ok(600.0f, now_ms, 1u);
    reading.temperature_c = measurement_ok(22.0f, now_ms, 2u);
    reading.humidity_rh = measurement_ok(45.0f, now_ms, 2u);
    static view_model_t vm;
    view_model_build(&vm, &reading, now_ms);
    screen_home_render(&fb, &vm);

    epd_model_flush(&m, NULL, REFRESH_FULL, &fb, s_glass, &f);
    HAC_CHECK(within_percent(f.duration_ms, screen_home_us, MODEL_TOLERANCE_PERCENT));
    printf("screen_home full refresh: %u non-white rows, %u written, %u ms (panel: %u us)\n",
           f.changed_rows, f.written_rows, f.duration_ms, screen_home_us);
}

static void partial_refreshes_are_counted_and_a_full_one_resets_the_count(void)
{
    epd_model_t m;
    epd_flush_t f;

    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    for (uint32_t i = 1u; i <= TEST_BUDGET; ++i) {
        epd_model_flush(&m, NULL, REFRESH_PARTIAL, NULL, NULL, &f);
        HAC_CHECK_EQ_INT(f.performed, REFRESH_PARTIAL);
        HAC_CHECK(!f.forced_full);
        HAC_CHECK_EQ_U64(f.partials_since_full, i);
    }

    epd_model_flush(&m, NULL, REFRESH_FULL, NULL, NULL, &f);
    HAC_CHECK_EQ_U64(f.partials_since_full, 0u);
    HAC_CHECK(!f.forced_full);
    HAC_CHECK_EQ_U64(m.forced_full_count, 0u);
}

static void the_panel_forces_a_full_refresh_when_the_budget_is_spent(void)
{
    epd_model_t m;
    epd_flush_t f;

    epd_model_init(&m, PANEL_W, PANEL_H, TEST_BUDGET);

    for (uint32_t i = 0u; i < TEST_BUDGET; ++i) {
        epd_model_flush(&m, NULL, REFRESH_PARTIAL, NULL, NULL, &f);
    }

    // One partial refresh too many. The panel does not comply: it refreshes
    // fully and says so, which is the simulator refusing to model damage it
    // would not survive.
    epd_model_flush(&m, NULL, REFRESH_PARTIAL, NULL, NULL, &f);
    HAC_CHECK_EQ_INT(f.requested, REFRESH_PARTIAL);
    HAC_CHECK_EQ_INT(f.performed, REFRESH_FULL);
    HAC_CHECK(f.forced_full);
    HAC_CHECK_EQ_INT(f.area.h, PANEL_H);
    HAC_CHECK_EQ_U64(f.partials_since_full, 0u);
    HAC_CHECK_EQ_U64(m.forced_full_count, 1u);
}

static void a_panel_with_no_partial_mode_refreshes_fully_every_time(void)
{
    epd_model_t m;
    epd_flush_t f;

    epd_model_init(&m, PANEL_W, PANEL_H, /*max_partial_refreshes_before_full=*/0u);

    epd_model_flush(&m, NULL, REFRESH_PARTIAL, NULL, NULL, &f);
    HAC_CHECK_EQ_INT(f.performed, REFRESH_FULL);
    HAC_CHECK(f.forced_full);

    epd_model_flush(&m, NULL, REFRESH_FAST_MONO, NULL, NULL, &f);
    HAC_CHECK_EQ_INT(f.performed, REFRESH_FULL);
    HAC_CHECK(f.forced_full);
}

int main(void)
{
    HAC_RUN(a_null_area_means_the_whole_panel);
    HAC_RUN(an_oversized_area_is_clipped_and_an_offscreen_one_is_empty);
    HAC_RUN(a_partial_refresh_costs_by_rows_not_by_area);
    HAC_RUN(full_and_clear_cover_the_area_asked_for);
    HAC_RUN(a_regional_full_refresh_resets_the_budget_only_if_it_covers_the_partials);
    HAC_RUN(a_partial_refresh_counts_only_the_rows_that_changed);
    HAC_RUN(a_full_refresh_costs_the_clear_plus_its_non_white_rows);
    HAC_RUN(the_model_is_within_one_percent_of_every_measured_case);
    HAC_RUN(a_full_refresh_matches_the_panel_for_solid_content_and_screen_home);
    HAC_RUN(partial_refreshes_are_counted_and_a_full_one_resets_the_count);
    HAC_RUN(the_panel_forces_a_full_refresh_when_the_budget_is_spent);
    HAC_RUN(a_panel_with_no_partial_mode_refreshes_fully_every_time);
    return hac_test_summary();
}
