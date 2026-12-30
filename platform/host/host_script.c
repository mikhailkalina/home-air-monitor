// SPDX-License-Identifier: Apache-2.0

#include "host_script.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MS_PER_S 1000.0

#define ITEM_MAX 48u

// "<seconds>:down or <seconds>:up"
#define FORMS_MAX 192u

static bool refuse_item(const host_script_words_t *words, const char *item, size_t len, char *err,
                        size_t err_cap)
{
    char forms[FORMS_MAX] = "";
    size_t used = 0u;
    for (size_t i = 0u; i < words->word_count && used < sizeof(forms); ++i) {
        used += (size_t)snprintf(forms + used, sizeof(forms) - used, "%s<seconds>:%s",
                                 (i > 0u) ? " or " : "", words->words[i]);
    }
    snprintf(err, err_cap, "a change is %s, not \"%.*s\"", forms, (int)len, item);
    return false;
}

// One "<t_s>:<word>" of `len` characters.
static bool parse_item(const char *p, size_t len, const host_script_words_t *words,
                       host_script_event_t *out, char *err, size_t err_cap)
{
    char item[ITEM_MAX];
    if (len == 0u || len >= sizeof(item)) {
        return refuse_item(words, p, len, err, err_cap);
    }
    memcpy(item, p, len);
    item[len] = '\0';

    char *rest = NULL;
    const double t_s = strtod(item, &rest);
    if (rest == item || *rest != ':' || !isfinite(t_s) || t_s < 0.0) {
        return refuse_item(words, p, len, err, err_cap);
    }
    for (size_t i = 0u; i < words->word_count; ++i) {
        if (strcmp(rest + 1, words->words[i]) == 0) {
            *out = (host_script_event_t){.at_ms = (uint64_t)llround(t_s * MS_PER_S), .word = i};
            return true;
        }
    }
    return refuse_item(words, p, len, err, err_cap);
}

hal_status_t host_script_parse(const char *text, const host_script_words_t *words,
                               host_script_event_t *events, size_t room, size_t *count, char *err,
                               size_t err_cap)
{
    // Straight into the free tail, and counted in only once the whole text is good.
    size_t n = *count;
    const char *p = text;
    while (*p != '\0') {
        const size_t len = strcspn(p, ";");
        if (n >= room) {
            snprintf(err, err_cap, "at most %u changes", (unsigned)room);
            return HAL_ERR_INVALID_ARG;
        }
        if (!parse_item(p, len, words, &events[n], err, err_cap)) {
            return HAL_ERR_INVALID_ARG;
        }
        if (n > 0u && events[n].at_ms < events[n - 1u].at_ms) {
            snprintf(err, err_cap, "the changes must come in time order");
            return HAL_ERR_INVALID_ARG;
        }
        ++n;
        p += len + ((p[len] == ';') ? 1u : 0u);
    }
    if (n == *count) {
        snprintf(err, err_cap, "no changes in \"%s\"", text);
        return HAL_ERR_INVALID_ARG;
    }
    *count = n;
    return HAL_OK;
}
