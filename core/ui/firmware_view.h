// SPDX-License-Identifier: Apache-2.0
//
// What the firmware's page (ui/screen_firmware.h) and its tile in the menu say, as text and nothing
// that still needs a decision (docs/adr/0067-firmware-over-the-network.md): which version runs, and
// whether there is a newer one to install.

#ifndef HAC_CORE_UI_FIRMWARE_VIEW_H
#define HAC_CORE_UI_FIRMWARE_VIEW_H

#include <stdbool.h>

#include "domain/firmware.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *version;            // that runs, as git has it; may be NULL
    firmware_news_t news;           // of a newer one
    const firmware_offer_t *offer;  // that one; NULL but for FIRMWARE_NEWS_OFFER
} firmware_facts_t;

// Its strings are the language's and those of the facts, but for the menu's.
typedef struct {
    const char *installed;
    const char *newer;                // a version, or that there is none
    bool offered;                     // there is one, and a button for it
    const char *hints[2];             // "" for none
    char summary[LANGUAGE_TEXT_MAX];  // the menu's: "v0.6.2 available", or the version that runs
} firmware_view_t;

void firmware_view_build(firmware_view_t *v, const firmware_facts_t *facts,
                         const language_t *language);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_FIRMWARE_VIEW_H
