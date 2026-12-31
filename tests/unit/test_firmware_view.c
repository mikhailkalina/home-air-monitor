// SPDX-License-Identifier: Apache-2.0
//
// What the firmware's page and its line in the menu say (core/ui/firmware_view.h): the version that
// runs, whatever git made of it, and of a newer one that there is one, that there is none, or that
// nobody has said yet.

#include "ui/firmware_view.h"

#include <stddef.h>
#include <string.h>

#include "config/look.h"
#include "domain/firmware.h"
#include "hac_test.h"
#include "ui/language.h"

static const language_t *in(language_id_t language)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = (uint8_t)language;
    return language_of(&look);
}

static void check_text(const char *is, const char *should_be)
{
    hac_test_check(strcmp(is, should_be) == 0, should_be, is, __LINE__);
}

static const firmware_offer_t k_offer = {.version = "v0.6.2", .bytes = 1748336u};

static void an_offer_is_shown_with_what_it_brings_about(void)
{
    const firmware_facts_t f = {
        .version = "v0.6.1", .news = FIRMWARE_NEWS_OFFER, .offer = &k_offer};
    firmware_view_t v;
    firmware_view_build(&v, &f, in(LANGUAGE_ENGLISH));
    check_text(v.installed, "v0.6.1");
    check_text(v.newer, "v0.6.2");
    HAC_CHECK(v.offered);
    check_text(v.hints[0], "Takes about a minute, then the device restarts.");
    check_text(v.hints[1], "Settings, graphs and recordings stay.");
    check_text(v.summary, "v0.6.2 available");
    firmware_view_build(&v, &f, in(LANGUAGE_RUSSIAN));
    check_text(v.summary, "Доступна v0.6.2");
}

static void without_one_the_menu_says_what_runs(void)
{
    static const struct {
        firmware_news_t news;
        const char *newer;
    } k_cases[] = {{FIRMWARE_NEWS_NONE, "None yet"}, {FIRMWARE_NEWS_UNKNOWN, "Not known yet"}};
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const firmware_facts_t f = {.version = "v0.6.1-2-g47154f0-dirty", .news = k_cases[i].news};
        firmware_view_t v;
        firmware_view_build(&v, &f, in(LANGUAGE_ENGLISH));
        check_text(v.installed, "v0.6.1-2-g47154f0-dirty");
        check_text(v.newer, k_cases[i].newer);
        HAC_CHECK(!v.offered);
        check_text(v.hints[0], "New versions come over Wi-Fi or from the SD card.");
        check_text(v.hints[1], "");
        check_text(v.summary, "v0.6.1-2-g47154f0-dirty");
    }
}

static void a_version_that_nobody_gave_is_empty(void)
{
    const firmware_facts_t f = {.version = NULL};
    firmware_view_t v;
    firmware_view_build(&v, &f, in(LANGUAGE_ENGLISH));
    check_text(v.installed, "");
    check_text(v.summary, "");
}

int main(void)
{
    HAC_RUN(an_offer_is_shown_with_what_it_brings_about);
    HAC_RUN(without_one_the_menu_says_what_runs);
    HAC_RUN(a_version_that_nobody_gave_is_empty);
    return hac_test_summary();
}
