// SPDX-License-Identifier: Apache-2.0
//
// core/ui/languages.c: that no language lacks anything, and that what each has can be put on
// the screens. That it fits there is test_home_layouts.c's, test_screen_menu.c's and
// test_screen_texts.c's; whether it is well said, a native speaker's.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "hac_test.h"
#include "text/utf8.h"
#include "ui/language.h"
#include "ui/view_model.h"

// "3 / 4  " before a stage of an update (ui/screen_firmware_update.c), the longest that is put
// before a word; a date and a time are the longest put into one.
#define STEP_BYTES 7u

static const char *g_name;  // of the language that is looked at, for a failure

static void check(bool ok, const char *what, int line)
{
    hac_test_check(ok, what, g_name, line);
}

static void in_every_language(void (*look_at)(const language_t *language))
{
    for (unsigned i = 0u; i < LANGUAGE_COUNT; ++i) {
        g_name = look_option_name(LOOK_LANGUAGE, (uint8_t)i);
        look_at(&languages[i]);
    }
}

static unsigned count_of(const char *text, const char *what)
{
    unsigned n = 0u;
    for (const char *p = strstr(text, what); p != NULL; p = strstr(p + 1, what)) {
        n++;
    }
    return n;
}

static bool is_utf8(const char *text)
{
    const char *p = text;
    for (uint32_t c = utf8_next(&p); c != 0u; c = utf8_next(&p)) {
        if (c == UTF8_REPLACEMENT) {
            return false;
        }
    }
    return true;
}

// Whether a number or a time goes into it.
static bool is_filled(word_t word)
{
    static const word_t k_filled[] = {
        WORD_WRITTEN,    WORD_FETCHED,    WORD_NO_MEASUREMENTS_SINCE,
        WORD_FREE_SPACE, WORD_USED_SPACE, WORD_TOTAL_SPACE,
        WORD_CHECKED_AT, WORD_CHECKED_ON, WORD_VERSION_AVAILABLE,
    };
    for (size_t i = 0u; i < sizeof(k_filled) / sizeof(k_filled[0]); ++i) {
        if (k_filled[i] == word) {
            return true;
        }
    }
    return false;
}

static void check_every_word(const language_t *language)
{
    check(language->name != NULL && language->name[0] != '\0', "its own name", __LINE__);
    for (unsigned i = 0u; i < WORD_COUNT; ++i) {
        const char *word = language->words[i];
        if (word == NULL || word[0] == '\0') {
            check(false, "a word for each", __LINE__);
            continue;
        }
        check(is_utf8(word), word, __LINE__);
        check(word[0] != ' ' && word[strlen(word) - 1u] != ' ', word, __LINE__);
        const bool filled = is_filled((word_t)i);
        check(count_of(word, "{}") == (filled ? 1u : 0u), word, __LINE__);
        const size_t more = filled ? VM_UPDATED_TEXT_MAX : STEP_BYTES;
        check(strlen(word) + more < LANGUAGE_TEXT_MAX, word, __LINE__);
    }
}

static void no_language_lacks_a_word(void)
{
    in_every_language(check_every_word);
}

static void check_the_airs_words(const language_t *language)
{
    // A reading that changes its band changes its word.
    for (unsigned i = WORD_EXCELLENT; i <= WORD_VERY_POOR; ++i) {
        for (unsigned j = WORD_EXCELLENT; j < i; ++j) {
            check(strcmp(language->words[i], language->words[j]) != 0, "a word for each band",
                  __LINE__);
        }
    }
    const char *worst = language->words[WORD_VERY_POOR];
    check(strstr(worst, language->words[WORD_POOR]) != NULL, "the same word, louder", __LINE__);
    check(worst[strlen(worst) - 1u] == '!', "with its mark", __LINE__);
    check(strchr(worst, ' ') == NULL, "and no space before it", __LINE__);
}

static void the_airs_words_are_five(void)
{
    in_every_language(check_the_airs_words);
}

// Whether `holds` names `first`, as the page calls it, and `more` things after it.
static void check_what_a_page_holds(const language_t *language, word_t holds, word_t first,
                                    unsigned more)
{
    const char *said = language->words[holds];
    const size_t length = strlen(language->words[first]);
    check(strncmp(said, language->words[first], length) == 0, said, __LINE__);
    check(said[length] == ',' && count_of(said, ", ") == more, said, __LINE__);
}

// The menu says in a few words what is behind a line of it, and calls the first line of the pages
// "Screen" and "Sensors" as these do; what is behind a history begins with the graph.
static void check_what_the_pages_hold(const language_t *language)
{
    check_what_a_page_holds(language, WORD_SCREEN_HOLDS, WORD_LAYOUT, 1u);
    check_what_a_page_holds(language, WORD_SENSORS_HOLD, WORD_HISTORY, 1u);
    check(count_of(language->words[WORD_HISTORY_HOLDS], ", ") == 3u, "a graph and three numbers",
          __LINE__);
    check(count_of(language->words[WORD_DIAGNOSTICS_HOLDS], ", ") == 2u, "three things", __LINE__);
}

static void the_pages_are_described_in_a_few_words(void)
{
    in_every_language(check_what_the_pages_hold);
}

// Five buttons side by side, and three numbers.
static void check_the_historys_words(const language_t *language)
{
    static const word_t k_words[] = {WORD_HOUR,  WORD_8_HOURS, WORD_DAY,  WORD_WEEK,
                                     WORD_MONTH, WORD_MIN,     WORD_MEAN, WORD_MAX};
    for (size_t i = 0u; i < sizeof(k_words) / sizeof(k_words[0]); ++i) {
        for (size_t j = 0u; j < i; ++j) {
            check(strcmp(language->words[k_words[i]], language->words[k_words[j]]) != 0,
                  language->words[k_words[i]], __LINE__);
        }
    }
    check(language->words[WORD_HOUR][0] == '1' && language->words[WORD_DAY][0] == '1', "one",
          __LINE__);
    check(language->words[WORD_8_HOURS][0] == '8', "eight", __LINE__);
}

static void the_periods_and_the_numbers_are_told_apart(void)
{
    in_every_language(check_the_historys_words);
}

static void check_numbers_and_dates(const language_t *language)
{
    check(language->decimal_sign == '.' || language->decimal_sign == ',', "a decimal sign",
          __LINE__);
    const char *date = language->date;
    check(count_of(date, "DD") == 1u && count_of(date, "MM") == 1u, "a day and a month", __LINE__);
    check(strspn(date, "DM./-") == strlen(date), "and what the time's font has", __LINE__);
    check(strlen(date) + sizeof(" 00:00") <= VM_UPDATED_TEXT_MAX, "room for it", __LINE__);
}

static void numbers_and_dates_can_be_written(void)
{
    in_every_language(check_numbers_and_dates);
}

static void every_language_has_a_name_of_its_own(void)
{
    for (unsigned i = 0u; i < LANGUAGE_COUNT; ++i) {
        for (unsigned j = 0u; j < i; ++j) {
            HAC_CHECK(strcmp(languages[i].name, languages[j].name) != 0);
        }
    }
}

static void the_chosen_one_is_spoken(void)
{
    look_t look = look_default();
    HAC_CHECK(language_of(&look) == &languages[LANGUAGE_ENGLISH]);
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_UKRAINIAN;
    HAC_CHECK(language_of(&look) == &languages[LANGUAGE_UKRAINIAN]);
}

static void a_word_is_filled_wherever_its_place_is(void)
{
    char text[16];
    language_fill(text, sizeof(text), "{}% written", "50");
    HAC_CHECK(strcmp(text, "50% written") == 0);
    language_fill(text, sizeof(text), "Записано {}%", "7");  // cut short, terminated
    HAC_CHECK_EQ_INT((int)strlen(text), 15);
    language_fill(text, sizeof(text), "seit {}", "28.12.");
    HAC_CHECK(strcmp(text, "seit 28.12.") == 0);
    language_fill(text, sizeof(text), "no place", "50");
    HAC_CHECK(strcmp(text, "no place") == 0);
    language_fill(text, sizeof(text), "", "50");
    HAC_CHECK(strcmp(text, "") == 0);
}

int main(void)
{
    HAC_RUN(no_language_lacks_a_word);
    HAC_RUN(the_airs_words_are_five);
    HAC_RUN(the_pages_are_described_in_a_few_words);
    HAC_RUN(the_periods_and_the_numbers_are_told_apart);
    HAC_RUN(numbers_and_dates_can_be_written);
    HAC_RUN(every_language_has_a_name_of_its_own);
    HAC_RUN(the_chosen_one_is_spoken);
    HAC_RUN(a_word_is_filled_wherever_its_place_is);
    return hac_test_summary();
}
