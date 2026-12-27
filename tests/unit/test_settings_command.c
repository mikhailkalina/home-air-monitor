// SPDX-License-Identifier: Apache-2.0
//
// The console's `settings` command (apps/firmware_esp32/main/settings_command.c), compiled
// from where the firmware compiles it.

#include "settings_command.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hac_test.h"

static settings_t g_s;
static setting_t g_which;  // the one changed last

// `settings`, and up to two words after it.
static settings_command_t type(const char *what, const char *value)
{
    char *argv[3];
    int argc = 0;
    argv[argc++] = (char *)(uintptr_t)"settings";
    if (what != NULL) {
        argv[argc++] = (char *)(uintptr_t)what;
    }
    if (value != NULL) {
        argv[argc++] = (char *)(uintptr_t)value;
    }
    return settings_command(argc, argv, &g_s, &g_which);
}

static void alone_it_shows_and_changes_nothing(void)
{
    g_s = settings_default();
    HAC_CHECK_EQ_INT(type(NULL, NULL), SETTINGS_COMMAND_SHOW);
    HAC_CHECK_EQ_INT(g_s.interval_s, SETTINGS_INTERVAL_DEFAULT_S);
    HAC_CHECK(g_s.dynamic);
}

static void each_setting_is_changed_alone(void)
{
    g_s = settings_default();
    HAC_CHECK_EQ_INT(type("interval", "60"), SETTINGS_COMMAND_CHANGED);
    HAC_CHECK_EQ_INT(g_which, SETTING_INTERVAL);
    HAC_CHECK_EQ_INT(g_s.interval_s, 60);
    HAC_CHECK(g_s.dynamic);
    HAC_CHECK_EQ_INT(type("dynamic", "off"), SETTINGS_COMMAND_CHANGED);
    HAC_CHECK_EQ_INT(g_which, SETTING_DYNAMIC);
    HAC_CHECK(!g_s.dynamic);
    HAC_CHECK_EQ_INT(type("interval", "600"), SETTINGS_COMMAND_CHANGED);
    HAC_CHECK_EQ_INT(g_s.interval_s, 600);
    HAC_CHECK(!g_s.dynamic);
    HAC_CHECK_EQ_INT(type("dynamic", "on"), SETTINGS_COMMAND_CHANGED);
    HAC_CHECK(g_s.dynamic);
    HAC_CHECK_EQ_INT(g_s.interval_s, 600);
}

static void anything_else_is_refused_and_changes_nothing(void)
{
    static const char *const wrong[][2] = {
        {"interval", "59"},   {"interval", "601"},        {"interval", ""},   {"interval", "5m"},
        {"interval", "-300"}, {"interval", "4294967356"},  // 2^32 + 60
        {"interval", "3/0"},  {"interval", "on"},         {"interval", NULL}, {"dynamic", "yes"},
        {"dynamic", "300"},   {"dynamic", NULL},          {"300", NULL},      {"intervals", "300"},
    };
    g_s = settings_default();
    for (size_t i = 0u; i < sizeof(wrong) / sizeof(wrong[0]); ++i) {
        HAC_CHECK_EQ_INT(type(wrong[i][0], wrong[i][1]), SETTINGS_COMMAND_REFUSED);
        HAC_CHECK_EQ_INT(g_s.interval_s, SETTINGS_INTERVAL_DEFAULT_S);
        HAC_CHECK(g_s.dynamic);
    }
    char *const too_many[] = {(char *)(uintptr_t)"settings", (char *)(uintptr_t)"dynamic",
                              (char *)(uintptr_t)"off", (char *)(uintptr_t)"now"};
    HAC_CHECK_EQ_INT(settings_command(4, too_many, &g_s, &g_which), SETTINGS_COMMAND_REFUSED);
    HAC_CHECK(g_s.dynamic);
}

int main(void)
{
    HAC_RUN(alone_it_shows_and_changes_nothing);
    HAC_RUN(each_setting_is_changed_alone);
    HAC_RUN(anything_else_is_refused_and_changes_nothing);
    return hac_test_summary();
}
