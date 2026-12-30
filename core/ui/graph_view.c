// SPDX-License-Identifier: Apache-2.0

#include "ui/graph_view.h"

#include <math.h>
#include <string.h>

#include "history/history.h"
#include "text/text_append.h"

#define NO_NUMBER "–"
#define TO " – "

#define MS_PER_S 1000u
#define MINUTES_PER_HOUR 60u
#define MINUTES_PER_DAY 1440u

// --- the periods -----------------------------------------------------------------------

typedef struct {
    uint32_t mark_min;  // a line down at each multiple of this of the local day
    bool round_days;    // ... but only on the days of round_day()
} marks_t;

static const marks_t k_marks[GRAPH_PERIOD_COUNT] = {
    [GRAPH_HOUR] = {15u, false},
    [GRAPH_8_HOURS] = {120u, false},
    [GRAPH_DAY] = {240u, false},
    [GRAPH_WEEK] = {MINUTES_PER_DAY, false},
    [GRAPH_MONTH] = {MINUTES_PER_DAY, true},
};
// Every mark is on one of these of UTC too: no zone is off it by less.
#define TIME_STEP_S (15u * 60u)

// The first, the 5th, the 10th and so on to the 25th: no two of them are nearer than four days, the
// end of February included.
static bool round_day(uint32_t day)
{
    return day == 1u || (day % 5u == 0u && day < 30u);
}

// --- up and down -----------------------------------------------------------------------

#define STEPS_MAX 5u
#define ROOM_AROUND 0.06f  // CHOICE: of what is shown, over the highest value and under the lowest

// CHOICES, in the units that are shown: how much a graph spans at the least, and how far apart its
// lines may be, the first of them that needs no more than GRAPH_LEVELS_MAX; past the last, twice
// that and twice again.
typedef struct {
    float least_span;
    float steps[STEPS_MAX];  // 0 after the last
} scale_t;

static const scale_t k_temperature_scales[TEMPERATURE_UNIT_COUNT] = {
    [TEMPERATURE_CELSIUS] = {2.0f, {0.5f, 1.0f, 2.0f, 5.0f}},
    [TEMPERATURE_FAHRENHEIT] = {3.6f, {1.0f, 2.0f, 5.0f, 10.0f}},
};
static const scale_t k_pressure_scales[PRESSURE_UNIT_COUNT] = {
    [PRESSURE_HPA] = {4.0f, {1.0f, 2.0f, 5.0f, 10.0f, 20.0f}},
    [PRESSURE_MMHG] = {3.0f, {1.0f, 2.0f, 5.0f, 10.0f, 20.0f}},
    [PRESSURE_INHG] = {0.12f, {0.05f, 0.1f, 0.25f, 0.5f}},
    [PRESSURE_KPA] = {0.4f, {0.1f, 0.2f, 0.5f, 1.0f, 2.0f}},
};
static const scale_t k_humidity_scale = {8.0f, {2.0f, 5.0f, 10.0f, 20.0f}};
static const scale_t k_co2_scale = {200.0f, {50.0f, 100.0f, 200.0f, 400.0f, 1000.0f}};
static const scale_t k_iaq_scale = {40.0f, {10.0f, 20.0f, 50.0f, 100.0f}};

static const scale_t *scale_of(quantity_t quantity, const look_t *look)
{
    switch (quantity) {
        case QUANTITY_TEMPERATURE:
            return &k_temperature_scales[look->chosen[LOOK_TEMPERATURE]];
        case QUANTITY_PRESSURE:
            return &k_pressure_scales[look->chosen[LOOK_PRESSURE]];
        case QUANTITY_HUMIDITY:
            return &k_humidity_scale;
        case QUANTITY_CO2:
            return &k_co2_scale;
        case QUANTITY_IAQ:
        case QUANTITY_VOC_INDEX:  // these two have no history
        case QUANTITY_GAS_RESISTANCE:
        case QUANTITY_COUNT:
        default:
            return &k_iaq_scale;
    }
}

typedef struct {
    float bottom;
    float top;
} range_t;

static range_t range_around(float low, float high, quantity_t quantity, const scale_t *scale)
{
    const float missing = fmaxf(scale->least_span - (high - low), 0.0f);
    const float span = high - low + missing;
    range_t r = {low - missing / 2.0f - span * ROOM_AROUND,
                 high + missing / 2.0f + span * ROOM_AROUND};
    if (r.bottom < 0.0f && quantity != QUANTITY_TEMPERATURE) {  // nothing else goes under it
        r.top -= r.bottom;
        r.bottom = 0.0f;
    }
    return r;
}

static uint32_t lines_within(const range_t *r, float step)
{
    const float lines = floorf(r->top / step) - ceilf(r->bottom / step) + 1.0f;
    return (lines > 0.0f) ? (uint32_t)lines : 0u;
}

static float step_for(const range_t *r, const scale_t *scale)
{
    float step = 0.0f;
    for (size_t i = 0u; i < STEPS_MAX && scale->steps[i] > 0.0f; ++i) {
        step = scale->steps[i];
        if (lines_within(r, step) <= GRAPH_LEVELS_MAX) {
            return step;
        }
    }
    while (lines_within(r, step) > GRAPH_LEVELS_MAX) {
        step *= 2.0f;
    }
    return step;
}

// As many as tell two lines apart: "0.5" and "0.25", but "2".
static unsigned decimals_of(float step)
{
    unsigned decimals = 0u;
    while (decimals < 2u && fabsf(step - roundf(step)) > 0.001f) {
        step *= 10.0f;
        ++decimals;
    }
    return decimals;
}

static void build_levels(graph_view_t *g, const range_t *r, const scale_t *scale,
                         const language_t *language)
{
    const float step = step_for(r, scale);
    const float first = ceilf(r->bottom / step);
    const uint32_t count = lines_within(r, step);
    for (uint32_t i = 0u; i < count && i < GRAPH_LEVELS_MAX; ++i) {
        const float value = (first + (float)i) * step;
        graph_mark_t *mark = &g->levels[g->level_count++];
        mark->at = (value - r->bottom) / (r->top - r->bottom);
        view_model_number_text(mark->text, sizeof(mark->text), value, decimals_of(step), language);
    }
}

// --- from left to right ------------------------------------------------------------------

static void build_times(graph_view_t *g, const history_series_t *series, graph_period_t period,
                        const time_zone_t *zone, const language_t *language)
{
    const uint32_t every_min = k_marks[period].mark_min;
    const uint64_t first_s = ((uint64_t)series->from_s + TIME_STEP_S - 1u) / TIME_STEP_S;
    for (uint64_t at_s = first_s * TIME_STEP_S;
         at_s <= series->to_s && g->time_count < GRAPH_TIMES_MAX; at_s += TIME_STEP_S) {
        const civil_time_t t = civil_time_local(at_s * MS_PER_S, zone);
        if ((t.hour * MINUTES_PER_HOUR + t.minute) % every_min != 0u ||
            (k_marks[period].round_days && !round_day(t.day))) {
            continue;
        }
        graph_mark_t *mark = &g->times[g->time_count++];
        mark->at = (float)(at_s - series->from_s) / (float)(series->to_s - series->from_s);
        if (every_min == MINUTES_PER_DAY) {
            view_model_date_text(mark->text, sizeof(mark->text), &t, language);
        } else {
            view_model_time_text(mark->text, sizeof(mark->text), &t);
        }
    }
}

// --- all of it ----------------------------------------------------------------------------

static void no_number(char *dst)
{
    (void)text_append_str(dst, VM_TEXT_MAX, 0u, NO_NUMBER);
}

void graph_view_build(graph_view_t *g, const history_series_t *series, quantity_t quantity,
                      graph_period_t period, const time_zone_t *zone, const look_t *look)
{
    memset(g, 0, sizeof(*g));
    g->any = series != NULL && series->count > 0u;
    if (!g->any) {
        no_number(g->low);
        no_number(g->mean);
        no_number(g->high);
        return;
    }
    const float low = history_value(quantity, (float)series->low);
    const float mean = history_value(quantity, history_series_mean(series));
    const float high = history_value(quantity, (float)series->high);
    view_model_value_text(g->low, sizeof(g->low), quantity, low, look);
    view_model_value_text(g->mean, sizeof(g->mean), quantity, mean, look);
    view_model_value_text(g->high, sizeof(g->high), quantity, high, look);

    const vm_quantity_t shown = view_model_describe(quantity, look);
    const scale_t *scale = scale_of(quantity, look);
    const range_t r = range_around(low * shown.scale + shown.offset,
                                   high * shown.scale + shown.offset, quantity, scale);
    g->per_value = history_value(quantity, 1.0f) * shown.scale / (r.top - r.bottom);
    g->at_nought = (shown.offset - r.bottom) / (r.top - r.bottom);
    build_levels(g, &r, scale, language_of(look));
    build_times(g, series, period, zone, language_of(look));
}

void graph_view_when(char *dst, size_t cap, const graph_stretch_t *stretch, const time_zone_t *zone,
                     const language_t *language)
{
    const uint64_t to_ms = (uint64_t)stretch->to_s * MS_PER_S;
    const uint64_t from_ms = to_ms - (uint64_t)graph_period_s(stretch->period) * MS_PER_S;
    const civil_time_t from = civil_time_local(from_ms, zone);
    const civil_time_t to = civil_time_local(to_ms, zone);
    char end[VM_TEXT_MAX];
    if (stretch->period < GRAPH_DAY) {
        view_model_local_date_time_text(dst, cap, from_ms, zone, language);
        view_model_time_text(end, sizeof(end), &to);
    } else {
        view_model_date_text(dst, cap, &from, language);
        view_model_date_text(end, sizeof(end), &to, language);
    }
    const size_t len = text_append_str(dst, cap, strlen(dst), TO);
    (void)text_append_str(dst, cap, len, end);
}

float graph_view_height(const graph_view_t *g, float in_series)
{
    return in_series * g->per_value + g->at_nought;
}
