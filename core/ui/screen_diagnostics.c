// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_diagnostics.h"

#include <stddef.h>

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"

#define TEXT_MAX 48

// What a line is about, its first column, and what is said of it, lighter.
static const font_t *const k_name = &font_roboto_value_30;
static const font_t *const k_said = &font_roboto_diag_30;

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

// What a line says at x; the pen's x after it.
static int32_t draw_said(framebuffer_t *fb, int32_t x, int32_t y, const char *text, bool trouble)
{
    return gfx_draw_text(fb, x, y, k_said, text, tone(fb, trouble));
}

// The first two columns, which every line has: what it is about, and its state.
static void draw_state(framebuffer_t *fb, int32_t y, const char *name, const char *state,
                       bool trouble)
{
    char text[TEXT_MAX];
    gfx_fit_text(text, sizeof(text), k_name, name,
                 SCREEN_DIAG_STATE_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_NAME_X);
    (void)gfx_draw_text(fb, SCREEN_DIAG_NAME_X, y, k_name, text, ink_in(fb, INK_PRIMARY));
    (void)draw_said(fb, SCREEN_DIAG_STATE_X, y, state, trouble);
}

static void draw_failures(framebuffer_t *fb, int32_t y, const char *failures)
{
    char text[TEXT_MAX];
    join(text, sizeof(text), "failures ", failures);
    (void)draw_said(fb, SCREEN_DIAG_DETAIL_X, y, text, !is_zero(failures));
}

static void draw_slots(framebuffer_t *fb, const diag_view_t *v)
{
    size_t line = 0u;
    if (v->slot_count == 0u) {
        (void)gfx_draw_text(fb, SCREEN_DIAG_NAME_X, SCREEN_DIAG_SLOTS_BASELINE, k_name,
                            "no sensor sources", ink_in(fb, INK_PRIMARY));
        line = 1u;
    }
    for (size_t i = 0u; i < v->slot_count && line < SCREEN_DIAG_SOURCE_LINES; ++i, ++line) {
        const diag_slot_view_t *s = &v->slots[i];
        const int32_t y = SCREEN_DIAG_SLOTS_BASELINE + (int32_t)line * SCREEN_DIAG_PITCH;
        char restarts[TEXT_MAX];
        join(restarts, sizeof(restarts), "restarts ", s->restarts);
        draw_state(fb, y, s->name, s->state, s->trouble);
        draw_failures(fb, y, s->failures);
        (void)draw_said(fb, SCREEN_DIAG_LAST_X, y, restarts, !is_zero(s->restarts));
    }
    for (size_t i = 0u; i < v->device_count && line < SCREEN_DIAG_SOURCE_LINES; ++i, ++line) {
        const diag_device_view_t *d = &v->devices[i];
        const int32_t y = SCREEN_DIAG_SLOTS_BASELINE + (int32_t)line * SCREEN_DIAG_PITCH;
        draw_state(fb, y, d->name, d->state, d->trouble);
        draw_failures(fb, y, d->failures);
        (void)draw_said(fb, SCREEN_DIAG_LAST_X, y, d->detail, false);
    }
    draw_rule(fb, SCREEN_DIAG_SLOTS_RULE_Y);
}

static void draw_source(framebuffer_t *fb, int32_t y, const char *source)
{
    if (source[0] == '\0') {
        (void)draw_said(fb, SCREEN_DIAG_LAST_X, y, "-", false);
        return;
    }
    char from[TEXT_MAX];
    char text[TEXT_MAX];
    join(from, sizeof(from), "from ", source);
    gfx_fit_text(text, sizeof(text), k_said, from,
                 (int32_t)fb->width - SCREEN_DIAG_MARGIN - SCREEN_DIAG_LAST_X);
    (void)draw_said(fb, SCREEN_DIAG_LAST_X, y, text, false);
}

static void draw_fields(framebuffer_t *fb, const diag_view_t *v)
{
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        const diag_field_view_t *f = &v->fields[i];
        const int32_t y = SCREEN_DIAG_FIELDS_BASELINE + (int32_t)i * SCREEN_DIAG_PITCH;
        char note[TEXT_MAX];
        gfx_fit_text(note, sizeof(note), k_said, f->note,
                     SCREEN_DIAG_LAST_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_DETAIL_X);
        draw_state(fb, y, f->label, f->status, f->trouble);
        (void)draw_said(fb, SCREEN_DIAG_DETAIL_X, y, note, f->trouble);
        draw_source(fb, y, f->source);
    }
    draw_rule(fb, SCREEN_DIAG_FIELDS_RULE_Y);
}

// The network's name and its signal, one after the other in one column: the name gives way.
static void draw_wifi(framebuffer_t *fb, int32_t y, const diag_view_t *v)
{
    const int32_t latest =
        SCREEN_DIAG_LAST_X - SCREEN_DIAG_COLUMN_GAP - gfx_measure_text_ink(k_said, v->rssi);
    char name[TEXT_MAX];
    gfx_fit_text(name, sizeof(name), k_said, v->ssid,
                 latest - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_DETAIL_X);
    draw_state(fb, y, "Wi-Fi", v->wifi_state, v->wifi_trouble);
    // The name fits by its ink, and spaces at its end, which have none, take the pen further.
    const int32_t after =
        draw_said(fb, SCREEN_DIAG_DETAIL_X, y, name, false) + SCREEN_DIAG_COLUMN_GAP;
    (void)draw_said(fb, (after < latest) ? after : latest, y, v->rssi, false);
    (void)draw_said(fb, SCREEN_DIAG_LAST_X, y, v->address, false);
}

// The messages sent and the refused, one after the other in one column. Only a million of the one
// beside a thousand of the other runs over, and the last message's time then moves on for them.
static void draw_mqtt(framebuffer_t *fb, int32_t y, const diag_view_t *v)
{
    draw_state(fb, y, "MQTT", v->broker_state, v->broker_trouble);
    int32_t end = draw_said(fb, SCREEN_DIAG_DETAIL_X, y, v->sent, false);
    end = draw_said(fb, end + SCREEN_DIAG_COLUMN_GAP, y, v->refused, v->refused_trouble) +
          SCREEN_DIAG_COLUMN_GAP;
    (void)draw_said(fb, (end > SCREEN_DIAG_LAST_X) ? end : SCREEN_DIAG_LAST_X, y, v->last, false);
}

static void draw_card(framebuffer_t *fb, int32_t y, const diag_view_t *v)
{
    draw_state(fb, y, "SD card", v->card_state, v->card_trouble);
    (void)draw_said(fb, SCREEN_DIAG_DETAIL_X, y, v->card_size, false);
    (void)draw_said(fb, SCREEN_DIAG_LAST_X, y, v->card_free, false);
}

// The clock, in the last column of the power's line. The simulator's word for its source is wider
// than that column, and begins as far left of it as it must.
static void draw_clock(framebuffer_t *fb, int32_t y, const diag_view_t *v)
{
    char text[TEXT_MAX];
    if (v->clock_source != NULL) {
        join(text, sizeof(text), "clock from ", v->clock_source);
    } else {
        join(text, sizeof(text), "clock ", v->clock_set ? "set" : "not set");
    }
    const int32_t latest =
        (int32_t)fb->width - SCREEN_DIAG_MARGIN - gfx_measure_text_ink(k_said, text);
    (void)draw_said(fb, (latest < SCREEN_DIAG_LAST_X) ? latest : SCREEN_DIAG_LAST_X, y, text,
                    !v->clock_set);
}

static void draw_power(framebuffer_t *fb, int32_t y, const diag_view_t *v)
{
    draw_state(fb, y, "Power", v->power, false);
    int32_t x = SCREEN_DIAG_DETAIL_X;
    if (v->battery[0] != '\0') {
        x = draw_said(fb, x, y, v->battery, v->battery_trouble) + SCREEN_DIAG_COLUMN_GAP;
    }
    (void)draw_said(fb, x, y, v->battery_mv, false);
    draw_clock(fb, y, v);
}

menu_answer_t screen_diagnostics_answer(const language_t *language, uint16_t x, uint16_t y)
{
    const menu_header_t header = menu_header_of(language, WORD_DIAGNOSTICS);
    return menu_header_answer(&header, x, y);
}

void screen_diagnostics_render(framebuffer_t *fb, const diag_view_t *v, const language_t *language)
{
    const menu_header_t header = menu_header_of(language, WORD_DIAGNOSTICS);
    menu_draw_page(fb, &header);
    draw_slots(fb, v);
    draw_fields(fb, v);
    draw_wifi(fb, SCREEN_DIAG_WIFI_BASELINE, v);
    draw_mqtt(fb, SCREEN_DIAG_MQTT_BASELINE, v);
    draw_card(fb, SCREEN_DIAG_CARD_BASELINE, v);
    draw_power(fb, SCREEN_DIAG_POWER_BASELINE, v);
}
