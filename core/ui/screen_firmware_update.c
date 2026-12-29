// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_firmware_update.h"

#include "text/text_append.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/gfx.h"
#include "ui/ink.h"

// Layout in pixels, centred in the same landscape frame as the other screens.
#define UPDATE_MARGIN 80
#define UPDATE_TITLE_Y 100
#define UPDATE_STAGE_Y 190
#define UPDATE_PERCENT_Y 295
#define UPDATE_BAR_Y 330
#define UPDATE_BAR_HEIGHT 38
#define UPDATE_BAR_INSET 4
#define UPDATE_BYTES_Y 410
#define UPDATE_HINT_Y 480
#define UPDATE_NUMBER_BYTES 4u  // "100"
#define BYTES_PER_KIB 1024u

uint8_t firmware_update_percent(const firmware_update_progress_t *progress)
{
    if (progress->total_bytes == 0u) {
        return 0u;
    }
    if (progress->written_bytes >= progress->total_bytes) {
        return 100u;
    }
    // Avoid overflowing even when a caller reports arbitrary uint64_t sizes.
    // The threshold is ceil(total * percent / 100), split before multiplying.
    for (uint8_t percent = 99u; percent > 0u; --percent) {
        const uint64_t threshold = (progress->total_bytes / 100u) * percent +
                                   ((progress->total_bytes % 100u) * percent + 99u) / 100u;
        if (progress->written_bytes >= threshold) {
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
} stage_t;

static const stage_t k_stages[] = {
    [FIRMWARE_UPDATE_CHECKING] = {"1 / 4  ", WORD_CHECKING_IMAGE},
    [FIRMWARE_UPDATE_WRITING] = {"2 / 4  ", WORD_WRITING_FIRMWARE},
    [FIRMWARE_UPDATE_VERIFYING] = {"3 / 4  ", WORD_VERIFYING_IMAGE},
    [FIRMWARE_UPDATE_FINALIZING] = {"4 / 4  ", WORD_PREPARING_RESTART},
    [FIRMWARE_UPDATE_RESTARTING] = {"", WORD_RESTARTING},
    [FIRMWARE_UPDATE_FAILED] = {"", WORD_UPDATE_FAILED},
    [FIRMWARE_UPDATE_REFUSED] = {"", WORD_IMAGE_REJECTED},
};

void screen_firmware_update_render(framebuffer_t *fb, const firmware_update_progress_t *progress,
                                   const language_t *language)
{
    const char *const *words = language->words;
    const uint8_t background = ink_in(fb, INK_BACKGROUND);
    const uint8_t primary = ink_in(fb, INK_PRIMARY);
    framebuffer_clear(fb, background);
    gfx_draw_text_centred(fb, UPDATE_TITLE_Y, &font_dejavu_sans_48, words[WORD_FIRMWARE_UPDATE],
                          primary);

    char text[LANGUAGE_TEXT_MAX];
    const stage_t *stage = &k_stages[progress->stage];
    size_t len = text_append_str(text, sizeof(text), 0u, stage->step);
    (void)text_append_str(text, sizeof(text), len, words[stage->word]);
    gfx_draw_text_centred(fb, UPDATE_STAGE_Y, &font_dejavu_sans_32, text, primary);

    char percent[UPDATE_NUMBER_BYTES];
    (void)text_append_u64(percent, sizeof(percent), 0u, firmware_update_percent(progress), 0u);
    language_fill(text, sizeof(text), words[WORD_WRITTEN], percent);
    gfx_draw_text_centred(fb, UPDATE_PERCENT_Y, &font_dejavu_sans_48, text, primary);

    const int32_t width = (int32_t)fb->width - 2 * UPDATE_MARGIN;
    gfx_rect(fb, UPDATE_MARGIN, UPDATE_BAR_Y, width, UPDATE_BAR_HEIGHT, primary);
    const int32_t fill = (width - 2 * UPDATE_BAR_INSET) * firmware_update_percent(progress) / 100;
    gfx_fill_rect(fb, UPDATE_MARGIN + UPDATE_BAR_INSET, UPDATE_BAR_Y + UPDATE_BAR_INSET, fill,
                  UPDATE_BAR_HEIGHT - 2 * UPDATE_BAR_INSET, primary);

    if (progress->total_bytes > 0u) {
        len = text_append_u64(text, sizeof(text), 0u, progress->written_bytes / BYTES_PER_KIB, 0u);
        len = text_append_str(text, sizeof(text), len, " / ");
        len = text_append_u64(text, sizeof(text), len, progress->total_bytes / BYTES_PER_KIB, 0u);
        (void)text_append_str(text, sizeof(text), len, " KiB");
        gfx_draw_text_centred(fb, UPDATE_BYTES_Y, &font_dejavu_sans_32, text, primary);
    }
    const word_t hint = firmware_update_active(progress) ? WORD_KEEP_POWER_ON : WORD_TAP_TO_RETURN;
    gfx_draw_text_centred(fb, UPDATE_HINT_Y, &font_dejavu_sans_32, words[hint], primary);
}
