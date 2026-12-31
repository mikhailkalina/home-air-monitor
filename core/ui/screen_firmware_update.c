// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_firmware_update.h"

#include "text/text_append.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"

// Layout in pixels, centred in the same landscape frame as the other screens.
#define UPDATE_MARGIN 80
#define UPDATE_TITLE_Y 100
#define UPDATE_STAGE_Y 190
#define UPDATE_PERCENT_Y 295
#define UPDATE_BAR_Y 330
#define UPDATE_BAR_HEIGHT 38
#define UPDATE_BAR_RADIUS 10
#define UPDATE_BAR_LINE 2
#define UPDATE_BAR_INSET 5  // of what is filled: the line, and 3 of white
#define UPDATE_FILL_RADIUS 5
#define UPDATE_BYTES_Y 410
#define UPDATE_HINT_Y 480
#define UPDATE_NUMBER_BYTES 4u  // "100"
#define BYTES_PER_KIB 1024u

uint8_t firmware_update_percent(const firmware_update_progress_t *progress)
{
    if (progress->total_bytes == 0u) {
        return 0u;
    }
    if (progress->done_bytes >= progress->total_bytes) {
        return 100u;
    }
    // Avoid overflowing even when a caller reports arbitrary uint64_t sizes.
    // The threshold is ceil(total * percent / 100), split before multiplying.
    for (uint8_t percent = 99u; percent > 0u; --percent) {
        const uint64_t threshold = (progress->total_bytes / 100u) * percent +
                                   ((progress->total_bytes % 100u) * percent + 99u) / 100u;
        if (progress->done_bytes >= threshold) {
            return percent;
        }
    }
    return 0u;
}

bool firmware_update_active(const firmware_update_progress_t *progress)
{
    return progress->stage != FIRMWARE_UPDATE_FAILED && progress->stage != FIRMWARE_UPDATE_REFUSED;
}

typedef struct {
    const char *step;  // before the word; "" for none
    word_t word;
    word_t done;  // what the percentage is of
} stage_t;

static const stage_t k_stages[] = {
    [FIRMWARE_UPDATE_CHECKING] = {"1 / 4  ", WORD_CHECKING_IMAGE, WORD_WRITTEN},
    [FIRMWARE_UPDATE_FETCHING] = {"1 / 4  ", WORD_FETCHING_FIRMWARE, WORD_FETCHED},
    [FIRMWARE_UPDATE_WRITING] = {"2 / 4  ", WORD_WRITING_FIRMWARE, WORD_WRITTEN},
    [FIRMWARE_UPDATE_VERIFYING] = {"3 / 4  ", WORD_VERIFYING_IMAGE, WORD_WRITTEN},
    [FIRMWARE_UPDATE_FINALIZING] = {"4 / 4  ", WORD_PREPARING_RESTART, WORD_WRITTEN},
    [FIRMWARE_UPDATE_RESTARTING] = {"", WORD_RESTARTING, WORD_WRITTEN},
    [FIRMWARE_UPDATE_FAILED] = {"", WORD_UPDATE_FAILED, WORD_WRITTEN},
    [FIRMWARE_UPDATE_REFUSED] = {"", WORD_IMAGE_REJECTED, WORD_WRITTEN},
};

// While an update runs, how far it is is what one looks for, and once it has stopped, why.
typedef struct {
    const font_t *stage;
    const font_t *done;
} fonts_t;

static const fonts_t k_running = {&font_roboto_value_30, &font_roboto_written_56};
static const fonts_t k_stopped = {&font_roboto_text_40, &font_roboto_value_30};

static void draw_bar(framebuffer_t *fb, int32_t percent, uint8_t ink, uint8_t background)
{
    const rect_t bar = {UPDATE_MARGIN, UPDATE_BAR_Y, (uint16_t)(fb->width - 2 * UPDATE_MARGIN),
                        UPDATE_BAR_HEIGHT};
    gfx_round_box(fb, &bar, UPDATE_BAR_RADIUS, UPDATE_BAR_LINE, ink, background);
    gfx_fill_round_rect(fb, bar.x + UPDATE_BAR_INSET, bar.y + UPDATE_BAR_INSET,
                        (bar.w - 2 * UPDATE_BAR_INSET) * percent / 100,
                        bar.h - 2 * UPDATE_BAR_INSET, UPDATE_FILL_RADIUS, ink);
}

void screen_firmware_update_render(framebuffer_t *fb, const firmware_update_progress_t *progress,
                                   const language_t *language)
{
    const char *const *words = language->words;
    const uint8_t background = ink_in(fb, INK_BACKGROUND);
    const uint8_t primary = ink_in(fb, INK_PRIMARY);
    const fonts_t *fonts = firmware_update_active(progress) ? &k_running : &k_stopped;
    framebuffer_clear(fb, background);
    gfx_draw_text_centred(fb, UPDATE_TITLE_Y, &font_roboto_text_40, words[WORD_FIRMWARE_UPDATE],
                          primary);

    char text[LANGUAGE_TEXT_MAX];
    const stage_t *stage = &k_stages[progress->stage];
    size_t len = text_append_str(text, sizeof(text), 0u, stage->step);
    (void)text_append_str(text, sizeof(text), len, words[stage->word]);
    gfx_draw_text_centred(fb, UPDATE_STAGE_Y, fonts->stage, text, primary);

    char percent[UPDATE_NUMBER_BYTES];
    (void)text_append_u64(percent, sizeof(percent), 0u, firmware_update_percent(progress), 0u);
    language_fill(text, sizeof(text), words[stage->done], percent);
    gfx_draw_text_centred(fb, UPDATE_PERCENT_Y, fonts->done, text, primary);

    draw_bar(fb, firmware_update_percent(progress), primary, background);

    if (progress->total_bytes > 0u) {
        len = text_append_u64(text, sizeof(text), 0u, progress->done_bytes / BYTES_PER_KIB, 0u);
        len = text_append_str(text, sizeof(text), len, " / ");
        len = text_append_u64(text, sizeof(text), len, progress->total_bytes / BYTES_PER_KIB, 0u);
        (void)text_append_str(text, sizeof(text), len, " KiB");
        gfx_draw_text_centred(fb, UPDATE_BYTES_Y, &font_roboto_value_30, text, primary);
    }
    const word_t hint = firmware_update_active(progress) ? WORD_KEEP_POWER_ON : WORD_TAP_TO_RETURN;
    gfx_draw_text_centred(fb, UPDATE_HINT_Y, &font_roboto_value_30, words[hint], primary);
}
