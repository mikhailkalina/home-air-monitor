// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/setup_request.c, compiled from where the firmware compiles it: what a
// phone sends, read whatever it is; an empty password, which stands for the one that is kept or for
// none; and what is wrong, told by its field.

#include "setup_request.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "hac_test.h"

static setup_typed_t g_typed;
static setup_settings_t g_kept;
static setup_settings_t g_out;

static void keep(const char *ssid, const char *password, const char *uri, const char *user,
                 const char *broker_password)
{
    memset(&g_kept, 0, sizeof(g_kept));
    if (ssid[0] != '\0') {
        HAC_CHECK(net_settings_make_wifi(&g_kept.wifi, ssid, password) == NULL);
    }
    if (uri[0] != '\0') {
        HAC_CHECK(net_settings_make_mqtt(&g_kept.mqtt, uri, user, broker_password) == NULL);
    }
}

static void keep_usual(void)
{
    keep("Home", "house-password", "mqtt://192.168.1.10", "board", "broker-password");
}

static setup_fault_t send(const char *body)
{
    memset(&g_out, 0xEE, sizeof(g_out));
    setup_request_read(&g_typed, body, strlen(body));
    return setup_request_settle(&g_out, &g_typed, &g_kept);
}

static void check_wifi(const char *ssid, const char *password)
{
    HAC_CHECK(strcmp(g_out.wifi.ssid, ssid) == 0);
    HAC_CHECK(strcmp(g_out.wifi.password, password) == 0);
}

static void check_mqtt(const char *uri, const char *user, const char *password)
{
    HAC_CHECK(strcmp(g_out.mqtt.uri, uri) == 0);
    HAC_CHECK(strcmp(g_out.mqtt.username, user) == 0);
    HAC_CHECK(strcmp(g_out.mqtt.password, password) == 0);
}

static void a_new_board_gets_all_of_it(void)
{
    keep("", "", "", "", "");
    HAC_CHECK_EQ_INT(send("ssid=Home&password=house-password&broker=192.168.1.10&user=board&"
                          "broker_password=broker-password"),
                     SETUP_FAULT_NONE);
    check_wifi("Home", "house-password");
    check_mqtt("mqtt://192.168.1.10", "board", "broker-password");
}

// The page sent back as it came.
static void what_is_left_empty_stays_as_it_was(void)
{
    keep_usual();
    HAC_CHECK_EQ_INT(send("ssid=Home&password=&broker=192.168.1.10&user=board&broker_password="),
                     SETUP_FAULT_NONE);
    HAC_CHECK(memcmp(&g_out, &g_kept, sizeof(g_out)) == 0);
}

static void beside_another_name_an_empty_password_is_none(void)
{
    keep_usual();
    HAC_CHECK_EQ_INT(send("ssid=Cafe&password=&broker=h&user=other&broker_password="),
                     SETUP_FAULT_NONE);
    check_wifi("Cafe", "");
    check_mqtt("mqtt://h", "other", "");
}

// The broker has moved, and knows its user as before.
static void a_brokers_new_address_keeps_its_users_password(void)
{
    keep_usual();
    HAC_CHECK_EQ_INT(send("ssid=Home&broker=192.168.1.11:1884&user=board"), SETUP_FAULT_NONE);
    check_mqtt("mqtt://192.168.1.11:1884", "board", "broker-password");
}

static void no_address_is_no_broker(void)
{
    keep_usual();
    HAC_CHECK_EQ_INT(send("ssid=Home&broker=+&user=board&broker_password=x"), SETUP_FAULT_NONE);
    check_mqtt("", "", "");
}

static void an_address_with_its_scheme_is_one_too(void)
{
    keep("", "", "", "", "");
    HAC_CHECK_EQ_INT(send("ssid=Home&broker=mqtt%3A%2F%2Fbroker.lan%3A1884"), SETUP_FAULT_NONE);
    check_mqtt("mqtt://broker.lan:1884", "", "");
    HAC_CHECK_EQ_INT(send("ssid=Home&broker=mqtts%3A%2F%2Fbroker.lan"), SETUP_FAULT_BROKER);
}

static void letters_come_as_browsers_send_them(void)
{
    keep("", "", "", "", "");
    HAC_CHECK_EQ_INT(send("ssid=%D0%94%D0%BE%D0%BC+2&password=a%26b%3Dc%2Bd%25+%22%3c"),
                     SETUP_FAULT_NONE);
    check_wifi("\xD0\x94\xD0\xBE\xD0\xBC 2", "a&b=c+d% \"<");
    // A sign that begins nothing stands for itself, at the end too.
    HAC_CHECK_EQ_INT(send("ssid=Home&password=100%25%zz%4"), SETUP_FAULT_NONE);
    check_wifi("Home", "100%%zz%4");
    HAC_CHECK_EQ_INT(send("ssid=Home&password=12345678%"), SETUP_FAULT_NONE);
    check_wifi("Home", "12345678%");
    // ... whatever stands behind the end.
    setup_request_read(&g_typed, "ssid=a%41", 8u);
    HAC_CHECK(strcmp(g_typed.ssid, "a%4") == 0);
}

static void a_space_that_a_keyboard_added_is_left_out(void)
{
    keep("", "", "", "", "");
    HAC_CHECK_EQ_INT(send("ssid=+My+Home+&password=+pass+word+&broker=+h+&user=u+&"
                          "broker_password=p+"),
                     SETUP_FAULT_NONE);
    check_wifi("My Home", " pass word ");
    check_mqtt("mqtt://h", "u", "p ");

    // A name that does end with one was given at the console, and stays.
    keep("Home ", "house-password", "", "", "");
    HAC_CHECK_EQ_INT(send("ssid=Home+&password="), SETUP_FAULT_NONE);
    check_wifi("Home ", "house-password");
}

static void what_is_wrong_is_told_by_its_field(void)
{
    static const struct {
        const char *body;
        setup_fault_t fault;
    } k_wrong[] = {
        {"", SETUP_FAULT_NETWORK},
        {"ssid=", SETUP_FAULT_NETWORK},
        {"ssid=+++&password=12345678", SETUP_FAULT_NETWORK},
        {"ssid=123456789012345678901234567890123", SETUP_FAULT_NETWORK},
        {"ssid=Home2&password=1234567", SETUP_FAULT_PASSWORD},
        {"ssid=Home2&password=12345678901234567890123456789012345678901234567890123456789012345",
         SETUP_FAULT_PASSWORD},
        {"ssid=Home&broker=a+b", SETUP_FAULT_BROKER},
        {"ssid=Home&broker=h%3A0", SETUP_FAULT_BROKER},
        {"ssid=Home&broker=h&broker_password=p", SETUP_FAULT_USER},
        {"ssid=Home&broker=h&user="
         "12345678901234567890123456789012345678901234567890123456789012345",
         SETUP_FAULT_USER},
        // The first of several.
        {"ssid=&password=1&broker=a+b", SETUP_FAULT_NETWORK},
    };
    keep_usual();
    for (size_t i = 0u; i < sizeof(k_wrong) / sizeof(k_wrong[0]); ++i) {
        HAC_CHECK_EQ_INT(send(k_wrong[i].body), k_wrong[i].fault);
    }
}

static void what_no_field_is_called_is_passed_over(void)
{
    keep("", "", "", "", "");
    HAC_CHECK_EQ_INT(send("&&x&=y&ssi=no&ssid2=no&ssid=Home&SSID=no&passwords=no&"),
                     SETUP_FAULT_NONE);
    check_wifi("Home", "");
    HAC_CHECK_EQ_INT(send("ssid=first&ssid=Home"), SETUP_FAULT_NONE);
    check_wifi("Home", "");
}

// As long as they come, and longer: cut, and refused for it.
static void the_longest_body_there_is_can_be_read(void)
{
    static const char *const k_names[] = {
        "ssid=", "&password=", "&broker=", "&user=", "&broker_password="};
    static char body[SETUP_REQUEST_BODY_MAX + 1u];
    size_t len = 0u;
    for (size_t field = 0u; field < 5u; ++field) {
        const size_t name_len = strlen(k_names[field]);
        memcpy(body + len, k_names[field], name_len);
        len += name_len;
        for (size_t i = 0u; i < SETUP_REQUEST_TEXT_MAX; ++i) {
            memcpy(body + len, "%41", 3u);
            len += 3u;
        }
    }
    HAC_CHECK(len <= SETUP_REQUEST_BODY_MAX);
    setup_request_read(&g_typed, body, len);
    HAC_CHECK_EQ_U64(strlen(g_typed.ssid), SETUP_REQUEST_TEXT_MAX);
    HAC_CHECK_EQ_U64(strlen(g_typed.broker_password), SETUP_REQUEST_TEXT_MAX);
    keep("", "", "", "", "");
    HAC_CHECK_EQ_INT(setup_request_settle(&g_out, &g_typed, &g_kept), SETUP_FAULT_NETWORK);

    static char too_much[SETUP_REQUEST_TEXT_MAX + 20u] = "broker=";
    memset(too_much + 7u, 'a', sizeof(too_much) - 7u);
    setup_request_read(&g_typed, too_much, sizeof(too_much));
    HAC_CHECK_EQ_U64(strlen(g_typed.broker), SETUP_REQUEST_TEXT_MAX);
    HAC_CHECK(g_typed.user[0] == '\0');
}

static void the_page_shows_what_is_kept_but_no_password(void)
{
    keep_usual();
    setup_request_show(&g_typed, &g_kept);
    setup_form_t form = setup_request_form("HomeAir-5CF8", &g_typed, &g_kept, SETUP_FAULT_NONE);
    HAC_CHECK(strcmp(form.device, "HomeAir-5CF8") == 0);
    HAC_CHECK(strcmp(form.ssid, "Home") == 0);
    HAC_CHECK(strcmp(form.broker, "192.168.1.10") == 0);
    HAC_CHECK(strcmp(form.user, "board") == 0);
    HAC_CHECK(form.password_kept && form.broker_password_kept);
    HAC_CHECK(g_typed.password[0] == '\0' && g_typed.broker_password[0] == '\0');

    // What was typed instead of it, with what is wrong.
    HAC_CHECK_EQ_INT(send("ssid=Other&password=short&broker=h"), SETUP_FAULT_PASSWORD);
    form = setup_request_form("HomeAir-5CF8", &g_typed, &g_kept, SETUP_FAULT_PASSWORD);
    HAC_CHECK(strcmp(form.ssid, "Other") == 0 && strcmp(form.broker, "h") == 0);
    HAC_CHECK(form.user[0] == '\0');
    HAC_CHECK_EQ_INT(form.fault, SETUP_FAULT_PASSWORD);

    keep("Cafe", "", "mqtt://h", "", "");
    setup_request_show(&g_typed, &g_kept);
    form = setup_request_form("HomeAir-5CF8", &g_typed, &g_kept, SETUP_FAULT_NONE);
    HAC_CHECK(!form.password_kept && !form.broker_password_kept);
}

int main(void)
{
    HAC_RUN(a_new_board_gets_all_of_it);
    HAC_RUN(what_is_left_empty_stays_as_it_was);
    HAC_RUN(beside_another_name_an_empty_password_is_none);
    HAC_RUN(a_brokers_new_address_keeps_its_users_password);
    HAC_RUN(no_address_is_no_broker);
    HAC_RUN(an_address_with_its_scheme_is_one_too);
    HAC_RUN(letters_come_as_browsers_send_them);
    HAC_RUN(a_space_that_a_keyboard_added_is_left_out);
    HAC_RUN(what_is_wrong_is_told_by_its_field);
    HAC_RUN(what_no_field_is_called_is_passed_over);
    HAC_RUN(the_longest_body_there_is_can_be_read);
    HAC_RUN(the_page_shows_what_is_kept_but_no_password);
    return hac_test_summary();
}
