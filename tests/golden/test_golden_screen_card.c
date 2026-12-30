// SPDX-License-Identifier: Apache-2.0
//
// The card's page (core/ui/screen_card.h) at the panel's real 960x540, byte-compared against
// tests/golden/screen_card_*.bin: one that is written to, one with little room left, one whose
// room is being counted, none, one that was ejected, lent to a PC, and the question that comes
// before an ejection; in English, and three of them in other languages.

#include <stdint.h>

#include "config/look.h"
#include "domain/card.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/card_view.h"
#include "ui/language.h"
#include "ui/screen_card.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
#define NOW_MS 90000000u
#define WALL_MS 1792148862000u  // 2026-10-16T11:07:42Z, read at NOW_MS

static const time_zone_t k_vilnius_summer = {180, 0, {0u, 0u, 0u, 0}, {0u, 0u, 0u, 0}};

static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

static void check(framebuffer_t *fb, const char *name)
{
    HAC_CHECK(golden_check_framebuffer(fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static framebuffer_t a_frame(void)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    return fb;
}

static void render(card_status_t status, const card_facts_t *facts, language_id_t language,
                   const char *name)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = (uint8_t)language;
    const card_view_time_t time = {.now_ms = NOW_MS, .wall_ms = WALL_MS, .zone = &k_vilnius_summer};
    card_view_t v;
    card_view_build(&v, status, facts, &time, language_of(&look));
    framebuffer_t fb = a_frame();
    screen_card_render(&fb, &look, &v);
    check(&fb, name);
}

static card_facts_t with_free(uint64_t free_mb)
{
    return (card_facts_t){.medium = CARD_MEDIUM_THERE,
                          .type = "SDHC",
                          .capacity_mb = 14772u,
                          .space = CARD_SPACE_KNOWN,
                          .total_bytes = 14740ull * CARD_VIEW_BYTES_PER_MB,
                          .free_bytes = free_mb * CARD_VIEW_BYTES_PER_MB,
                          .checked = true,
                          .checked_ms = NOW_MS - 20000u};
}

static void a_card_that_is_there(void)
{
    card_facts_t f = with_free(9830u);
    render(CARD_RECORDING, &f, LANGUAGE_ENGLISH, "screen_card_recording");
    render(CARD_RECORDING, &f, LANGUAGE_RUSSIAN, "screen_card_recording_russian");
    f.space = CARD_SPACE_COUNTING;
    render(CARD_RECORDING, &f, LANGUAGE_ENGLISH, "screen_card_counting");
    f = with_free(96u);
    render(CARD_LOW, &f, LANGUAGE_GERMAN, "screen_card_low_german");
}

static void one_that_is_not(void)
{
    const card_facts_t none = {
        .medium = CARD_MEDIUM_NONE, .checked = true, .checked_ms = NOW_MS - 20u * 3600000u};
    render(CARD_ABSENT, &none, LANGUAGE_ENGLISH, "screen_card_absent");
    const card_facts_t ejected = {.medium = CARD_MEDIUM_EJECTED};
    render(CARD_EJECTED, &ejected, LANGUAGE_ENGLISH, "screen_card_ejected");
    const card_facts_t lent = {.medium = CARD_MEDIUM_LENT};
    render(CARD_LENT, &lent, LANGUAGE_UKRAINIAN, "screen_card_lent_ukrainian");
}

static void the_question(void)
{
    const look_t look = look_default();
    framebuffer_t fb = a_frame();
    screen_card_eject_render(&fb, &look);
    check(&fb, "screen_card_eject");
}

int main(void)
{
    HAC_RUN(a_card_that_is_there);
    HAC_RUN(one_that_is_not);
    HAC_RUN(the_question);
    return hac_test_summary();
}
