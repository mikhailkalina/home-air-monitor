// SPDX-License-Identifier: Apache-2.0
//
// The history's screen (core/ui/screen_history.h) at the panel's real 960x540, byte-compared
// against tests/golden/screen_history*.bin: an hour, a day with the device off for some of it, a
// week with a peak each evening, a month of weather, an evening that is past, and one with nothing
// in it.
// The readings are made up.

#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "history/history_series.h"
#include "ui/graph_view.h"
#include "ui/screen_history.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
#define NOW_S 1798554000u  // 2026-12-29T14:20:00Z
#define MINUTE_S 60u
#define BATTERY_S 300u
#define HOUR_S 3600u
#define DAY_S 86400u

static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];
static history_series_t g_series;

// There and back within `period_s`, from 0 to `height`.
static int32_t wave(uint32_t at_s, uint32_t period_s, int32_t height)
{
    const int32_t half = (int32_t)(period_s / 2u);
    const int32_t in = (int32_t)(at_s % period_s);
    return height * ((in < half) ? in : 2 * half - in) / half;
}

static void begin(graph_period_t period)
{
    history_series_begin(&g_series, NOW_S - graph_period_s(period), NOW_S, SCREEN_HISTORY_COLUMNS);
}

static void render_of(const look_t *look, quantity_t quantity, const graph_stretch_t *stretch,
                      const char *name)
{
    const time_zone_t vilnius = time_zone_eu(120);
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    screen_history_render(&fb, look, quantity, stretch, &g_series, &vilnius);
    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

// Up to now, with more records before it than are in it.
static void render(const look_t *look, quantity_t quantity, graph_period_t period, const char *name)
{
    const graph_stretch_t stretch = {period, NOW_S, NOW_S, NOW_S - 45u * DAY_S};
    render_of(look, quantity, &stretch, name);
}

static void an_hour_of_co2(void)
{
    const look_t look = look_default();
    begin(GRAPH_HOUR);
    for (uint32_t at = NOW_S - HOUR_S; at <= NOW_S; at += MINUTE_S) {
        const uint32_t since = at - (NOW_S - HOUR_S);
        const int32_t rise = (int32_t)(since * 9u / MINUTE_S);
        const int32_t aired = (since > 45u * MINUTE_S) ? 28 * (int32_t)(since / MINUTE_S - 45u) : 0;
        const int32_t ppm = 640 + rise - aired + wave(at, 7u * MINUTE_S, 24);
        history_series_add(&g_series, at, (int16_t)ppm);
    }
    render(&look, QUANTITY_CO2, GRAPH_HOUR, "screen_history_hour");
}

static void a_day_with_a_gap_in_another_unit_and_language(void)
{
    look_t look = look_default();
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    begin(GRAPH_DAY);
    for (uint32_t at = NOW_S - DAY_S; at <= NOW_S; at += BATTERY_S) {
        const uint32_t since = at - (NOW_S - DAY_S);
        if (since < 9u * HOUR_S || since > 11u * HOUR_S) {
            const int32_t centi = 2050 + wave(at, DAY_S, 260) + wave(at, 50u * MINUTE_S, 25);
            history_series_add(&g_series, at, (int16_t)centi);
        }
    }
    render(&look, QUANTITY_TEMPERATURE, GRAPH_DAY, "screen_history_day_german");
}

static void a_week_with_its_evenings(void)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_RUSSIAN;
    begin(GRAPH_WEEK);
    for (uint32_t at = NOW_S - 7u * DAY_S; at <= NOW_S; at += BATTERY_S) {
        const uint32_t in_the_day = at % DAY_S;
        const int32_t evening = (in_the_day > 17u * HOUR_S && in_the_day < 21u * HOUR_S)
                                    ? wave(in_the_day - 17u * HOUR_S, 4u * HOUR_S, 1100)
                                    : 0;
        const int32_t tenths = 350 + wave(at, 3u * HOUR_S, 180) + evening;
        history_series_add(&g_series, at, (int16_t)tenths);
    }
    render(&look, QUANTITY_IAQ, GRAPH_WEEK, "screen_history_week_russian");
}

static void a_month_of_weather(void)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_LITHUANIAN;
    begin(GRAPH_MONTH);
    for (uint32_t at = NOW_S - 30u * DAY_S; at <= NOW_S; at += BATTERY_S) {
        const int32_t tenths = 9820 + wave(at, 9u * DAY_S, 260) + wave(at, 25u * HOUR_S, 45);
        history_series_add(&g_series, at, (int16_t)tenths);
    }
    render(&look, QUANTITY_PRESSURE, GRAPH_MONTH, "screen_history_month_lithuanian");
}

// Two steps back from now, over a midnight, and there is more before it.
static void an_evening_that_is_past(void)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_RUSSIAN;
    const uint32_t to_s = NOW_S - 16u * HOUR_S;
    history_series_begin(&g_series, to_s - 8u * HOUR_S, to_s, SCREEN_HISTORY_COLUMNS);
    for (uint32_t at = to_s - 8u * HOUR_S; at <= to_s; at += MINUTE_S) {
        const int32_t centi = 2280 + wave(at, 6u * HOUR_S, 130) + wave(at, 40u * MINUTE_S, 12);
        history_series_add(&g_series, at, (int16_t)centi);
    }
    const graph_stretch_t past = {GRAPH_8_HOURS, to_s, NOW_S, NOW_S - 45u * DAY_S};
    render_of(&look, QUANTITY_TEMPERATURE, &past, "screen_history_past_russian");
}

static void nothing_yet(void)
{
    const look_t look = look_default();
    begin(GRAPH_8_HOURS);
    const graph_stretch_t stretch = {GRAPH_8_HOURS, NOW_S, NOW_S, 0u};
    render_of(&look, QUANTITY_HUMIDITY, &stretch, "screen_history_empty");
}

int main(void)
{
    HAC_RUN(an_hour_of_co2);
    HAC_RUN(a_day_with_a_gap_in_another_unit_and_language);
    HAC_RUN(a_week_with_its_evenings);
    HAC_RUN(a_month_of_weather);
    HAC_RUN(an_evening_that_is_past);
    HAC_RUN(nothing_yet);
    return hac_test_summary();
}
