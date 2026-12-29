// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_diagnostics.h"

#include <stddef.h>

#include "ui/fonts/font_dejavu_sans.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"

#define TEXT_MAX 48

// What is wrong in black, what is well in grey.
static uint8_t tone(const framebuffer_t *fb, bool trouble)
{
    return ink_in(fb, trouble ? INK_PRIMARY : INK_SECONDARY);
}

static void draw_rule(framebuffer_t *fb, int32_t y)
{
    gfx_fill_rect(fb, SCREEN_DIAG_MARGIN, y, (int32_t)fb->width - 2 * SCREEN_DIAG_MARGIN,
                  SCREEN_DIAG_RULE_PX, ink_in(fb, INK_SECONDARY));
}

static void join(char *dst, size_t cap, const char *a, const char *b)
{
    size_t len = 0u;
    for (const char *p = a; *p != '\0' && len + 1u < cap; ++p) {
        dst[len++] = *p;
    }
    for (const char *p = b; *p != '\0' && len + 1u < cap; ++p) {
        dst[len++] = *p;
    }
    dst[len] = '\0';
}

static bool is_zero(const char *count)
{
    return count[0] == '0' && count[1] == '\0';
}

// One line of the sources' section: the name, the state, the failures, and the
// last column's text as it comes -- a source's restarts, a device's detail.
static void draw_source_line(framebuffer_t *fb, size_t line, const char *name, const char *state,
                             bool trouble, const char *failures, const char *last,
                             bool last_trouble)
{
    const font_t *font = &font_dejavu_sans_32;
    const int32_t y = SCREEN_DIAG_SLOTS_BASELINE + (int32_t)line * SCREEN_DIAG_PITCH;
    char text[TEXT_MAX];

    gfx_fit_text(text, sizeof(text), font, name,
                 SCREEN_DIAG_SLOT_STATE_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_SLOT_NAME_X);
    (void)gfx_draw_text(fb, SCREEN_DIAG_SLOT_NAME_X, y, font, text, ink_in(fb, INK_PRIMARY));
    (void)gfx_draw_text(fb, SCREEN_DIAG_SLOT_STATE_X, y, font, state, tone(fb, trouble));
    join(text, sizeof(text), "failures ", failures);
    (void)gfx_draw_text(fb, SCREEN_DIAG_SLOT_FAILURES_X, y, font, text,
                        tone(fb, !is_zero(failures)));
    (void)gfx_draw_text(fb, SCREEN_DIAG_SLOT_RESTARTS_X, y, font, last, tone(fb, last_trouble));
}

static void draw_slots(framebuffer_t *fb, const diag_view_t *v)
{
    const font_t *font = &font_dejavu_sans_32;
    size_t line = 0u;
    if (v->slot_count == 0u) {
        (void)gfx_draw_text(fb, SCREEN_DIAG_SLOT_NAME_X, SCREEN_DIAG_SLOTS_BASELINE, font,
                            "no sensor sources", ink_in(fb, INK_PRIMARY));
        line = 1u;
    }
    for (size_t i = 0u; i < v->slot_count && line < SCREEN_DIAG_SOURCE_LINES; ++i, ++line) {
        const diag_slot_view_t *s = &v->slots[i];
        char restarts[TEXT_MAX];
        join(restarts, sizeof(restarts), "restarts ", s->restarts);
        draw_source_line(fb, line, s->name, s->state, s->trouble, s->failures, restarts,
                         !is_zero(s->restarts));
    }
    for (size_t i = 0u; i < v->device_count && line < SCREEN_DIAG_SOURCE_LINES; ++i, ++line) {
        const diag_device_view_t *d = &v->devices[i];
        draw_source_line(fb, line, d->name, d->state, d->trouble, d->failures, d->detail, false);
    }
    draw_rule(fb, SCREEN_DIAG_SLOTS_RULE_Y);
}

static void draw_fields(framebuffer_t *fb, const diag_view_t *v)
{
    const font_t *font = &font_dejavu_sans_32;
    const int32_t right = (int32_t)fb->width - SCREEN_DIAG_MARGIN;
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        const diag_field_view_t *f = &v->fields[i];
        const int32_t y = SCREEN_DIAG_FIELDS_BASELINE + (int32_t)i * SCREEN_DIAG_PITCH;

        (void)gfx_draw_text(fb, SCREEN_DIAG_FIELD_LABEL_X, y, font, f->label,
                            ink_in(fb, INK_PRIMARY));
        (void)gfx_draw_text(fb, SCREEN_DIAG_FIELD_STATUS_X, y, font, f->status,
                            tone(fb, f->trouble));
        char note[TEXT_MAX];
        gfx_fit_text(note, sizeof(note), font, f->note,
                     SCREEN_DIAG_FIELD_SOURCE_X - SCREEN_DIAG_COLUMN_GAP -
                         SCREEN_DIAG_FIELD_NOTE_X);
        (void)gfx_draw_text(fb, SCREEN_DIAG_FIELD_NOTE_X, y, font, note, tone(fb, f->trouble));

        char from[TEXT_MAX];
        if (f->source[0] == '\0') {
            join(from, sizeof(from), "-", "");
        } else {
            char name[TEXT_MAX];
            const int32_t prefix = gfx_measure_text(font, "from ");
            gfx_fit_text(name, sizeof(name), font, f->source,
                         right - SCREEN_DIAG_FIELD_SOURCE_X - prefix);
            join(from, sizeof(from), "from ", name);
        }
        (void)gfx_draw_text(fb, SCREEN_DIAG_FIELD_SOURCE_X, y, font, from,
                            ink_in(fb, INK_SECONDARY));
    }
    draw_rule(fb, SCREEN_DIAG_FIELDS_RULE_Y);
}

// The text right-aligned at the margin, as the last column of a line.
static void draw_right(framebuffer_t *fb, int32_t y, const char *text, uint8_t value)
{
    const font_t *font = &font_dejavu_sans_32;
    const int32_t right = (int32_t)fb->width - SCREEN_DIAG_MARGIN;
    (void)gfx_draw_text(fb, right - gfx_measure_text_ink(font, text), y, font, text, value);
}

static void draw_network(framebuffer_t *fb, const diag_view_t *v)
{
    const font_t *font = &font_dejavu_sans_32;
    const int32_t wifi_y = SCREEN_DIAG_NET_BASELINE;
    const int32_t mqtt_y = SCREEN_DIAG_NET_BASELINE + SCREEN_DIAG_PITCH;
    const uint8_t well = ink_in(fb, INK_SECONDARY);

    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_LABEL_X, wifi_y, font, "Wi-Fi",
                        ink_in(fb, INK_PRIMARY));
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_STATE_X, wifi_y, font, v->wifi_state,
                        tone(fb, v->wifi_trouble));
    char name[TEXT_MAX];
    gfx_fit_text(name, sizeof(name), font, v->ssid,
                 SCREEN_DIAG_NET_COUNT_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_NET_DETAIL_X);
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_DETAIL_X, wifi_y, font, name, well);
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_COUNT_X, wifi_y, font, v->rssi, well);
    draw_right(fb, wifi_y, v->address, well);

    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_LABEL_X, mqtt_y, font, "MQTT", ink_in(fb, INK_PRIMARY));
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_STATE_X, mqtt_y, font, v->broker_state,
                        tone(fb, v->broker_trouble));
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_DETAIL_X, mqtt_y, font, v->sent, well);
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_COUNT_X, mqtt_y, font, v->refused,
                        tone(fb, v->refused_trouble));
    draw_right(fb, mqtt_y, v->last, well);
}

// In the network's columns.
static void draw_clock(framebuffer_t *fb, const diag_view_t *v)
{
    const font_t *font = &font_dejavu_sans_32;
    const int32_t y = SCREEN_DIAG_NET_BASELINE + 2 * SCREEN_DIAG_PITCH;
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_LABEL_X, y, font, "Clock", ink_in(fb, INK_PRIMARY));
    (void)gfx_draw_text(fb, SCREEN_DIAG_NET_STATE_X, y, font, v->clock_set ? "set" : "not set",
                        tone(fb, !v->clock_set));
    if (v->clock_source != NULL) {
        char from[TEXT_MAX];
        join(from, sizeof(from), "from ", v->clock_source);
        (void)gfx_draw_text(fb, SCREEN_DIAG_NET_DETAIL_X, y, font, from, ink_in(fb, INK_SECONDARY));
    }
}

// The battery at the left -- its number, then its millivolts -- and the
// recorder at the right.
static void draw_foot(framebuffer_t *fb, const diag_view_t *v)
{
    const font_t *font = &font_dejavu_sans_32;
    const int32_t right = (int32_t)fb->width - SCREEN_DIAG_MARGIN;
    const int32_t end = gfx_draw_text(fb, SCREEN_DIAG_MARGIN, SCREEN_DIAG_FOOT_BASELINE, font,
                                      v->battery, tone(fb, v->battery_trouble));
    if (v->battery_mv[0] != '\0') {
        (void)gfx_draw_text(fb, end + gfx_measure_text(font, " "), SCREEN_DIAG_FOOT_BASELINE, font,
                            v->battery_mv, ink_in(fb, INK_SECONDARY));
    }
    const int32_t x = right - gfx_measure_text_ink(font, v->recorder_text);
    (void)gfx_draw_text(fb, x, SCREEN_DIAG_FOOT_BASELINE, font, v->recorder_text,
                        tone(fb, v->recorder_trouble));
}

// At the other end of the header, in its typeface.
static void draw_version(framebuffer_t *fb, const char *version)
{
    const font_t *font = &font_roboto_version_30;
    const int32_t right = (int32_t)fb->width - SCREEN_DIAG_MARGIN;
    if (version != NULL) {
        (void)gfx_draw_text(fb, right - gfx_measure_text_ink(font, version), MENU_TITLE_BASELINE,
                            font, version, ink_in(fb, INK_PRIMARY));
    }
}

void screen_diagnostics_render(framebuffer_t *fb, const diag_view_t *v, const language_t *language)
{
    menu_draw_page(fb, language->words[WORD_DIAGNOSTICS]);
    draw_version(fb, v->version);
    draw_slots(fb, v);
    draw_fields(fb, v);
    draw_network(fb, v);
    draw_clock(fb, v);
    draw_foot(fb, v);
}
