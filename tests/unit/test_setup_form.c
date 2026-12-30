// SPDX-License-Identifier: Apache-2.0
//
// The page that a phone shows (core/ui/setup_form.h): what is kept and what was typed stands in
// its fields, as text whatever it is; a password never does; what was wrong is said beside its
// field, and once; and in every language either page fits, with the longest names there can be.

#include "ui/setup_form.h"

#include <string.h>

#include "config/look.h"
#include "hac_test.h"
#include "ui/language.h"

#define SSID_MAX 32u
#define BROKER_MAX 259u  // a host's 253 and ":65535"
#define USER_MAX 64u

static char g_page[SETUP_FORM_PAGE_MAX];

static const language_t *in_language(uint8_t language)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = language;
    return language_of(&look);
}

static setup_form_t usual(void)
{
    return (setup_form_t){
        .device = "HomeAir-5CF8", .ssid = "Home", .broker = "192.168.1.10", .user = "board"};
}

static const char *render(const setup_form_t *form)
{
    const size_t len =
        setup_form_render(g_page, sizeof(g_page), form, in_language(LANGUAGE_ENGLISH));
    HAC_CHECK_EQ_U64(len, strlen(g_page));
    return g_page;
}

static unsigned count(const char *page, const char *what)
{
    unsigned n = 0u;
    for (const char *at = strstr(page, what); at != NULL; at = strstr(at + 1, what)) {
        ++n;
    }
    return n;
}

static void what_is_kept_stands_in_its_fields(void)
{
    const setup_form_t form = usual();
    const char *page = render(&form);
    HAC_CHECK(strncmp(page, "<!DOCTYPE html>", 15u) == 0);
    HAC_CHECK(strstr(page, "<h1>HomeAir-5CF8</h1>") != NULL);
    HAC_CHECK(strstr(page, "<form method=\"post\" action=\"/\">") != NULL);
    HAC_CHECK(strstr(page, "name=\"ssid\" maxlength=\"32\" value=\"Home\">") != NULL);
    HAC_CHECK(strstr(page, "name=\"broker\" maxlength=\"259\" value=\"192.168.1.10\">") != NULL);
    HAC_CHECK(strstr(page, "name=\"user\" maxlength=\"64\" value=\"board\">") != NULL);
    HAC_CHECK(strstr(page, "</form></body></html>") != NULL);
    HAC_CHECK_EQ_INT(count(page, "class=\"fault\""), 0);
}

// The form has no way to be given one; that there is one it says, for each of the two by itself.
static void a_password_is_never_there_but_that_it_stays_is_said(void)
{
    setup_form_t form = usual();
    const char *stays = in_language(LANGUAGE_ENGLISH)->words[WORD_FORM_KEEPS_PASSWORD];
    HAC_CHECK_EQ_INT(count(render(&form), stays), 0);
    form.password_kept = true;
    HAC_CHECK_EQ_INT(count(render(&form), stays), 1);
    HAC_CHECK(strstr(g_page, stays) < strstr(g_page, "name=\"broker\""));
    form.broker_password_kept = true;
    HAC_CHECK_EQ_INT(count(render(&form), stays), 2);
    HAC_CHECK(strstr(g_page, "name=\"password\" maxlength=\"64\" value=\"\">") != NULL);
    HAC_CHECK(strstr(g_page, "name=\"broker_password\" maxlength=\"64\" value=\"\">") != NULL);
}

// Somebody else's network may be called whatever they like, and so may be what was typed.
static void a_name_is_text_whatever_it_is(void)
{
    setup_form_t form = usual();
    form.ssid = "\"><script>&'\u00e9";
    form.broker = "<b>";
    const char *page = render(&form);
    HAC_CHECK(strstr(page, "value=\"&quot;&gt;&lt;script&gt;&amp;'\u00e9\">") != NULL);
    HAC_CHECK(strstr(page, "value=\"&lt;b&gt;\">") != NULL);
    HAC_CHECK(strstr(page, "<script") == NULL);
}

static void what_was_wrong_is_said_beside_its_field(void)
{
    static const struct {
        setup_fault_t fault;
        word_t word;
        const char *after;  // the field it follows, and the one it is before
        const char *before;
    } k_faults[] = {
        {SETUP_FAULT_NETWORK, WORD_FAULT_NETWORK, "name=\"ssid\"", "name=\"password\""},
        {SETUP_FAULT_PASSWORD, WORD_FAULT_PASSWORD, "name=\"password\"", "name=\"broker\""},
        {SETUP_FAULT_BROKER, WORD_FAULT_BROKER, "name=\"broker\"", "name=\"user\""},
        {SETUP_FAULT_USER, WORD_FAULT_USER, "name=\"user\"", "name=\"broker_password\""},
        {SETUP_FAULT_NOT_KEPT, WORD_FAULT_NOT_KEPT, "<h1>", "name=\"ssid\""},
    };
    _Static_assert(sizeof(k_faults) / sizeof(k_faults[0]) == SETUP_FAULT_COUNT - 1,
                   "all but SETUP_FAULT_NONE");
    for (size_t i = 0u; i < sizeof(k_faults) / sizeof(k_faults[0]); ++i) {
        setup_form_t form = usual();
        form.fault = k_faults[i].fault;
        const char *page = render(&form);
        const char *said = strstr(page, "<p class=\"fault\">");
        HAC_CHECK_EQ_INT(count(page, "class=\"fault\""), 1);
        HAC_CHECK(said != NULL && said > strstr(page, k_faults[i].after) &&
                  said < strstr(page, k_faults[i].before));
        const char *word = in_language(LANGUAGE_ENGLISH)->words[k_faults[i].word];
        HAC_CHECK(said != NULL && strncmp(said + 17, word, strlen(word)) == 0);
    }
}

static const char *all_quotes(char *dst, size_t len)  // what is the longest once it is escaped
{
    memset(dst, '"', len);
    dst[len] = '\0';
    return dst;
}

static void the_longest_page_fits_in_every_language(void)
{
    static char ssid[SSID_MAX + 1u];
    static char broker[BROKER_MAX + 1u];
    static char user[USER_MAX + 1u];
    size_t longest = 0u;
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        for (int fault = 0; fault < SETUP_FAULT_COUNT; ++fault) {
            const setup_form_t form = {.device = "HomeAir-5CF8",
                                       .ssid = all_quotes(ssid, SSID_MAX),
                                       .broker = all_quotes(broker, BROKER_MAX),
                                       .user = all_quotes(user, USER_MAX),
                                       .password_kept = true,
                                       .broker_password_kept = true,
                                       .fault = (setup_fault_t)fault};
            const size_t len =
                setup_form_render(g_page, sizeof(g_page), &form, in_language(language));
            HAC_CHECK(len < sizeof(g_page));
            HAC_CHECK(strcmp(g_page + len - 7u, "</html>") == 0);
            longest = (len > longest) ? len : longest;
        }
        const size_t len =
            setup_form_render_kept(g_page, sizeof(g_page), "HomeAir-5CF8", in_language(language));
        HAC_CHECK(len < sizeof(g_page));
        HAC_CHECK(strstr(g_page, in_language(language)->words[WORD_FORM_KEPT]) != NULL);
        HAC_CHECK(strstr(g_page, "<form") == NULL);
    }
    HAC_CHECK(longest > sizeof(g_page) / 2u);  // no more room than it is worth
}

static void a_page_that_does_not_fit_says_so(void)
{
    char small[100];
    const setup_form_t form = usual();
    HAC_CHECK_EQ_U64(setup_form_render(small, sizeof(small), &form, in_language(LANGUAGE_ENGLISH)),
                     sizeof(small));
}

int main(void)
{
    HAC_RUN(what_is_kept_stands_in_its_fields);
    HAC_RUN(a_password_is_never_there_but_that_it_stays_is_said);
    HAC_RUN(a_name_is_text_whatever_it_is);
    HAC_RUN(what_was_wrong_is_said_beside_its_field);
    HAC_RUN(the_longest_page_fits_in_every_language);
    HAC_RUN(a_page_that_does_not_fit_says_so);
    return hac_test_summary();
}
