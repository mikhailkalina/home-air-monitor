// SPDX-License-Identifier: Apache-2.0

#include "ui/graph_view.h"

#include <math.h>
#include <string.h>

#include "history/history.h"
#include "text/text_append.h"

#define NO_NUMBER "–"

#define MS_PER_S 1000u
#define MINUTES_PER_HOUR 60u
#define S_PER_DAY 86400u

// --- the periods -----------------------------------------------------------------------

typedef struct {
    // A line down at each multiple of this of the local day; 0 ...
    uint32_t round_min;
    uint32_t step_s;  // ... for one at every so many seconds from the start
} marks_t;

static const marks_t k_marks[GRAPH_PERIOD_COUNT] = {
    [GRAPH_HOUR] = {.round_min = 15u},          [GRAPH_8_HOURS] = {.round_min = 120u},
    [GRAPH_DAY] = {.round_min = 240u},          [GRAPH_WEEK] = {.step_s = S_PER_DAY},
    [GRAPH_MONTH] = {.step_s = 5u * S_PER_DAY},
};
// Every round time is on one of these of UTC too: no zone is off it by less.
#define ROUND_STEP_S (15u * 60u)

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

static void add_time(graph_view_t *g, const history_series_t *series, uint64_t at_s)
{
    graph_mark_t *mark = &g->times[g->time_count++];
    mark->at = (float)(at_s - series->from_s) / (float)(series->to_s - series->from_s);
}

static void build_round_times(graph_view_t *g, const history_series_t *series, uint32_t every_min,
                              const time_zone_t *zone)
{
    const uint64_t first = ((uint64_t)series->from_s + ROUND_STEP_S - 1u) / ROUND_STEP_S;
    for (uint64_t at_s = first * ROUND_STEP_S;
         at_s <= series->to_s && g->time_count < GRAPH_TIMES_MAX; at_s += ROUND_STEP_S) {
        const civil_time_t t = civil_time_local(at_s * MS_PER_S, zone);
        if ((t.hour * MINUTES_PER_HOUR + t.minute) % every_min == 0u) {
            view_model_time_text(g->times[g->time_count].text, VM_TEXT_MAX, &t);
            add_time(g, series, at_s);
        }
    }
}

static void build_dates(graph_view_t *g, const history_series_t *series, uint32_t step_s,
                        const time_zone_t *zone, const language_t *language)
{
    for (uint64_t at_s = series->from_s; at_s <= series->to_s && g->time_count < GRAPH_TIMES_MAX;
         at_s += step_s) {
        const civil_time_t t = civil_time_local(at_s * MS_PER_S, zone);
        view_model_date_text(g->times[g->time_count].text, VM_TEXT_MAX, &t, language);
        add_time(g, series, at_s);
    }
}

static void build_moment(graph_moment_t *m, uint64_t at_s, bool known, const time_zone_t *zone,
                         const language_t *language)
{
    const civil_time_t t = civil_time_local(at_s * MS_PER_S, zone);
    view_model_date_text(m->date, sizeof(m->date), &t, language);
    view_model_time_text(m->time, sizeof(m->time), &t);
    if (!known) {
        view_model_dash_digits(m->date);
        view_model_dash_digits(m->time);
    }
}

void graph_view_range(graph_range_t *range, const graph_stretch_t *stretch, const time_zone_t *zone,
                      const language_t *language)
{
    const bool known = stretch->now_s != 0u;
    const uint32_t period_s = graph_period_s(stretch->period);
    build_moment(&range->from, known ? stretch->to_s - period_s : 0u, known, zone, language);
    build_moment(&range->to, stretch->to_s, known, zone, language);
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
    g->low_at = graph_view_height(g, (float)series->low);
    build_levels(g, &r, scale, language_of(look));
    const marks_t *marks = &k_marks[period];
    if (marks->round_min != 0u) {
        build_round_times(g, series, marks->round_min, zone);
    } else {
        build_dates(g, series, marks->step_s, zone, language_of(look));
    }
}

float graph_view_height(const graph_view_t *g, float in_series)
{
    return in_series * g->per_value + g->at_nought;
}
