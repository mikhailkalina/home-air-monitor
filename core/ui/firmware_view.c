// SPDX-License-Identifier: Apache-2.0

#include "ui/firmware_view.h"

#include <stddef.h>
#include <string.h>

#include "text/text_append.h"

void firmware_view_build(firmware_view_t *v, const firmware_facts_t *facts,
                         const language_t *language)
{
    memset(v, 0, sizeof(*v));
    v->installed = (facts->version != NULL) ? facts->version : "";
    v->offered = facts->offer != NULL;
    if (v->offered) {
        v->newer = facts->offer->version;
        v->hints[0] = language->words[WORD_UPDATE_TAKES];
        v->hints[1] = language->words[WORD_UPDATE_KEEPS];
        language_fill(v->summary, sizeof(v->summary), language->words[WORD_VERSION_AVAILABLE],
                      v->newer);
        return;
    }
    const bool none = facts->news == FIRMWARE_NEWS_NONE;
    v->newer = language->words[none ? WORD_NO_NEW_VERSION : WORD_NOT_KNOWN_YET];
    v->hints[0] = language->words[WORD_VERSIONS_COME];
    v->hints[1] = "";
    (void)text_append_str(v->summary, sizeof(v->summary), 0u, v->installed);
}
