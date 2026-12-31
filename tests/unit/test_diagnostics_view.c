// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen's view model (core/ui/diagnostics_view.h), over plain
// facts -- how they are read out of the modules that know them is
// tests/unit/test_diagnostics_facts.c's: each
// source's state, failures and restarts; each reading's status, accuracy and
// source; the clock and the recorder; the network; the touch controller, the
// RTC and the battery -- and diag_view_equal(), which decides whether the
// screen redraws: for everything it draws, the network's signal and the
// battery's millivolts included, and for nothing it does not -- the readings'
// numbers, a read counted, the held link
// (docs/adr/0038-the-diagnostics-screen-is-a-developers.md and its amendment,
// docs/adr/0034-a-change-of-screen-is-a-full-refresh.md).

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "hac_test.h"
#include "ui/card_view.h"
#include "ui/diagnostics_view.h"

static diag_source_t g_sources[2];
static air_reading_t g_r;

static void setup(void)
{
    g_sources[0] = (diag_source_t){.name = "scd4x", .id = 1u, .state = DIAG_SOURCE_RUNNING};
    g_sources[1] = (diag_source_t){.name = "bme68x", .id = 2u, .state = DIAG_SOURCE_RUNNING};
    air_reading_init(&g_r);
    g_r.air.co2_ppm = measurement_ok(700.0f, 100u, 1u);
    g_r.air.temperature_c = measurement_ok(22.0f, 100u, 2u);
    g_r.air.humidity_rh = measurement_ok(45.0f, 100u, 2u);
    g_r.air.pressure_hpa = measurement_ok(1006.0f, 100u, 2u);
    g_r.air.gas_resistance_ohm = measurement_ok(150000.0f, 100u, 2u);
    g_r.wall_time_ms = 1792148862000u;
}

// The reading and the two sources, nothing else.
static diag_facts_t facts(void)
{
    diag_facts_t f;
    memset(&f, 0, sizeof(f));
    f.reading = &g_r;
    memcpy(f.sources, g_sources, sizeof(g_sources));
    f.source_count = 2u;
    return f;
}

static diag_view_t build(diag_recorder_state_t recorder)
{
    diag_facts_t f = facts();
    f.recorder = recorder;
    diag_view_t v;
    diag_view_build(&v, &f);
    return v;
}

static void every_source_with_its_state_and_counts(void)
{
    setup();
    g_sources[1].state = DIAG_SOURCE_FAILING;
    g_sources[1].failures = 7u;
    g_sources[1].restarts = 2u;
    const diag_view_t v = build(DIAG_RECORDER_ON);
    HAC_CHECK_EQ_INT(v.slot_count, 2);
    HAC_CHECK(strcmp(v.slots[0].name, "scd4x") == 0);
    HAC_CHECK(strcmp(v.slots[0].state, "running") == 0);
    HAC_CHECK(!v.slots[0].trouble);
    HAC_CHECK(strcmp(v.slots[0].failures, "0") == 0);
    HAC_CHECK(strcmp(v.slots[0].restarts, "0") == 0);
    HAC_CHECK(strcmp(v.slots[1].state, "failing") == 0);
    HAC_CHECK(v.slots[1].trouble);
    HAC_CHECK(strcmp(v.slots[1].failures, "7") == 0);
    HAC_CHECK(strcmp(v.slots[1].restarts, "2") == 0);
}

static void each_source_state_its_word_and_what_is_trouble(void)
{
    setup();
    static const struct {
        diag_source_state_t state;
        const char *word;
        bool trouble;
    } k_states[] = {
        {DIAG_SOURCE_STARTING, "starting", false},
        {DIAG_SOURCE_RUNNING, "running", false},
        {DIAG_SOURCE_FAILING, "failing", true},
        {DIAG_SOURCE_RESTARTING, "restarting", true},
    };
    for (size_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        g_sources[0].state = k_states[i].state;
        const diag_view_t v = build(DIAG_RECORDER_NONE);
        hac_test_check(strcmp(v.slots[0].state, k_states[i].word) == 0 &&
                           v.slots[0].trouble == k_states[i].trouble,
                       "a source's word and trouble", k_states[i].word, __LINE__);
    }
}

// A source without a name still has its line, and its readings point at it.
static void a_source_without_a_name_is_a_question_mark(void)
{
    setup();
    g_sources[0].name = NULL;
    const diag_view_t v = build(DIAG_RECORDER_NONE);
    HAC_CHECK(strcmp(v.slots[0].name, "?") == 0);
    HAC_CHECK(strcmp(v.fields[VM_FIELD_CO2].source, "?") == 0);
}

static void counts_stop_at_999_plus(void)
{
    setup();
    g_sources[0].failures = 999u;
    g_sources[1].failures = 1000u;
    g_sources[1].restarts = 4000000000u;
    const diag_view_t v = build(DIAG_RECORDER_NONE);
    HAC_CHECK(strcmp(v.slots[0].failures, "999") == 0);
    HAC_CHECK(strcmp(v.slots[1].failures, "999+") == 0);
    HAC_CHECK(strcmp(v.slots[1].restarts, "999+") == 0);
}

static void every_reading_with_status_accuracy_and_source(void)
{
    setup();
    // The fallback at work: the BME68x down, temperature from the SCD41.
    g_r.air.temperature_c = measurement_ok(22.4f, 100u, 1u);
    g_r.air.humidity_rh = measurement_status(VAL_ERROR, 100u, 2u);
    g_r.air.iaq = measurement_ok(55.0f, 100u, 2u);
    g_r.air.iaq.accuracy = ACC_LOW;
    g_r.air.pressure_hpa = measurement_status(VAL_STALE, 100u, 2u);
    const diag_view_t v = build(DIAG_RECORDER_NONE);

    const diag_field_view_t *f = v.fields;
    HAC_CHECK(strcmp(f[VM_FIELD_CO2].label, "CO2") == 0);
    HAC_CHECK(strcmp(f[VM_FIELD_CO2].status, "ok") == 0);
    HAC_CHECK(strcmp(f[VM_FIELD_CO2].note, "-") == 0);
    HAC_CHECK(strcmp(f[VM_FIELD_CO2].source, "scd4x") == 0);
    HAC_CHECK(strcmp(f[VM_FIELD_TEMPERATURE].source, "scd4x") == 0);
    HAC_CHECK(strcmp(f[VM_FIELD_HUMIDITY].status, "ERR") == 0);
    HAC_CHECK(f[VM_FIELD_HUMIDITY].trouble);
    HAC_CHECK(strcmp(f[VM_FIELD_PRESSURE].status, "stale") == 0);
    HAC_CHECK(!f[VM_FIELD_PRESSURE].trouble);
    HAC_CHECK(strcmp(f[VM_FIELD_IAQ].note, "low") == 0);
    HAC_CHECK(f[VM_FIELD_IAQ].trouble);  // a number its source has not calibrated
    HAC_CHECK(strcmp(f[VM_FIELD_IAQ].label, "IAQ") == 0);

    // Nothing provides it, nor the gas resistance: no source.
    g_r.air.iaq = measurement_unavailable();
    g_r.air.gas_resistance_ohm = measurement_unavailable();
    const diag_view_t w = build(DIAG_RECORDER_NONE);
    HAC_CHECK(strcmp(w.fields[VM_FIELD_IAQ].status, "n/a") == 0);
    HAC_CHECK(strcmp(w.fields[VM_FIELD_IAQ].source, "") == 0);
    // A source id none of them has.
    g_r.air.co2_ppm.source_id = 9u;
    const diag_view_t u = build(DIAG_RECORDER_NONE);
    HAC_CHECK(strcmp(u.fields[VM_FIELD_CO2].source, "") == 0);
}

// Gas resistance has IAQ's line where nothing gives an IAQ, as on the home screen, and never
// while something does, whatever is wrong with it.
static void one_line_for_iaq_or_the_gas(void)
{
    static const value_status_t k_given[] = {VAL_WARMUP, VAL_STALE, VAL_ERROR};
    for (size_t i = 0u; i < sizeof(k_given) / sizeof(k_given[0]); ++i) {
        setup();
        g_r.air.iaq = measurement_status(k_given[i], 100u, 1u);
        g_r.air.gas_resistance_ohm = measurement_ok(153000.0f, 100u, 2u);
        const diag_view_t v = build(DIAG_RECORDER_NONE);
        HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].label, "IAQ") == 0);
        HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].source, "scd4x") == 0);
    }
    setup();
    g_r.air.iaq = measurement_unavailable();
    g_r.air.gas_resistance_ohm = measurement_status(VAL_WARMUP, 100u, 2u);
    diag_facts_t f = facts();
    f.follows[QUANTITY_GAS_RESISTANCE] = (measurement_follow_t){FOLLOW_WAITS, 1u};
    diag_view_t v;
    diag_view_build(&v, &f);
    HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].label, "Gas") == 0);
    HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].status, "warm") == 0);
    HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].note, "waits for scd4x") == 0);
    HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].source, "bme68x") == 0);
}

// Whether the time is known, and who said it, which a clock that is not set has nobody for.
static void the_clock(void)
{
    setup();
    diag_facts_t f = facts();
    f.clock_source = "sntp";
    diag_view_t by_sntp;
    diag_view_build(&by_sntp, &f);
    HAC_CHECK(by_sntp.clock_set);
    HAC_CHECK(strcmp(by_sntp.clock_source, "sntp") == 0);

    f.clock_source = NULL;
    diag_view_t by_nobody;
    diag_view_build(&by_nobody, &f);
    HAC_CHECK(by_nobody.clock_set);
    HAC_CHECK(by_nobody.clock_source == NULL);
    HAC_CHECK(!diag_view_equal(&by_sntp, &by_nobody));

    g_r.wall_time_ms = 0u;
    f.clock_source = "rtc";
    diag_view_t not_set;
    diag_view_build(&not_set, &f);
    HAC_CHECK(!not_set.clock_set);
    HAC_CHECK(not_set.clock_source == NULL);
    HAC_CHECK(!diag_view_equal(&by_nobody, &not_set));
}

// In the accuracy's place, which only IAQ's source fills.
static void how_a_reading_goes_on_between_its_source_s(void)
{
    setup();
    g_r.air.iaq = measurement_ok(55.0f, 100u, 2u);
    g_r.air.iaq.accuracy = ACC_HIGH;
    static const struct {
        measurement_follow_t follow;
        const char *note;
    } k_cases[] = {
        {{FOLLOW_NONE, 0u}, "-"},
        {{FOLLOW_WAITS, 1u}, "waits for scd4x"},
        {{FOLLOW_MEASURED, 1u}, "as measured"},
        {{FOLLOW_MOVED, 1u}, "follows scd4x"},
        {{FOLLOW_MOVED, 9u}, "follows ?"},  // an id none of them has
    };
    diag_facts_t f = facts();
    diag_view_t before;
    memset(&before, 0, sizeof(before));
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        f.follows[QUANTITY_TEMPERATURE] = k_cases[i].follow;
        f.follows[QUANTITY_IAQ] = k_cases[i].follow;
        diag_view_t v;
        diag_view_build(&v, &f);
        const diag_field_view_t *t = &v.fields[VM_FIELD_TEMPERATURE];
        hac_test_check(strcmp(t->note, k_cases[i].note) == 0, t->note, k_cases[i].note, __LINE__);
        HAC_CHECK(!t->trouble);
        HAC_CHECK(strcmp(t->source, "bme68x") == 0);
        HAC_CHECK(strcmp(v.fields[VM_FIELD_HUMIDITY].note, "-") == 0);
        HAC_CHECK(strcmp(v.fields[VM_FIELD_IAQ].note, "high") == 0);  // the accuracy first
        HAC_CHECK(!diag_view_equal(&v, &before));                     // each is another picture
        before = v;
    }
}

// What becomes of the recordings, and why where the composition knows more than the recorder: a
// card that is an external disk now is not "no card".
static void what_the_card_does(void)
{
    static const struct {
        diag_recorder_state_t recorder;
        card_medium_t card;
        const char *word;
        bool trouble;
    } k_cases[] = {
        {DIAG_RECORDER_ON, CARD_MEDIUM_THERE, "recording", false},
        {DIAG_RECORDER_WAITING, CARD_MEDIUM_THERE, "waiting", false},
        {DIAG_RECORDER_NONE, CARD_MEDIUM_THERE, "off", false},
        {DIAG_RECORDER_WAITING, CARD_MEDIUM_UNKNOWN, "waiting", false},
        {DIAG_RECORDER_NONE, CARD_MEDIUM_NO_OWNER, "off", false},
        {DIAG_RECORDER_NO_MEDIUM, CARD_MEDIUM_NONE, "no card", true},
        {DIAG_RECORDER_NO_MEDIUM, CARD_MEDIUM_LOST, "no card", true},
        {DIAG_RECORDER_FULL, CARD_MEDIUM_THERE, "full", true},
        {DIAG_RECORDER_FAILED, CARD_MEDIUM_THERE, "failed", true},
        {DIAG_RECORDER_NO_MEDIUM, CARD_MEDIUM_UNREADABLE, "no FAT", true},
        {DIAG_RECORDER_NO_MEDIUM, CARD_MEDIUM_EJECTED, "ejected", true},
        {DIAG_RECORDER_NO_MEDIUM, CARD_MEDIUM_LENT, "USB disk", true},
        {DIAG_RECORDER_ON, CARD_MEDIUM_LENT, "USB disk", true},  // before the next row finds out
    };
    setup();
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        diag_facts_t f = facts();
        f.recorder = k_cases[i].recorder;
        f.card.medium = k_cases[i].card;
        diag_view_t v;
        diag_view_build(&v, &f);
        hac_test_check(strcmp(v.card_state, k_cases[i].word) == 0, v.card_state, k_cases[i].word,
                       __LINE__);
        HAC_CHECK_EQ_INT(v.card_trouble, k_cases[i].trouble);
        HAC_CHECK(v.card_size[0] == '\0' && v.card_free[0] == '\0');
    }
}

static diag_view_t build_card(const char *type, uint32_t capacity_mb, bool free_known,
                              uint32_t free_mb)
{
    diag_facts_t f = facts();
    f.recorder = DIAG_RECORDER_ON;
    f.card = (card_facts_t){.medium = CARD_MEDIUM_THERE,
                            .type = type,
                            .capacity_mb = capacity_mb,
                            .space = free_known ? CARD_SPACE_KNOWN : CARD_SPACE_COUNTING,
                            .total_bytes = 4096ull * 1024u * CARD_VIEW_BYTES_PER_MB,
                            .free_bytes = (uint64_t)free_mb * CARD_VIEW_BYTES_PER_MB};
    diag_view_t v;
    diag_view_build(&v, &f);
    return v;
}

// Its type, its size and what is free of it, as a PC counts them.
static void what_card_it_is(void)
{
    static const struct {
        const char *type;
        uint32_t capacity_mb;
        uint32_t free_mb;
        const char *size;
        const char *free;
    } k_cases[] = {
        {"SDHC", 14772u, 14543u, "SDHC 14.4 GB", "14.2 GB free"},  // the board's
        {"SDSC", 968u, 0u, "SDSC 968 MB", "0 MB free"},
        {"SDSC", 1023u, 1024u, "SDSC 1023 MB", "1.0 GB free"},
        {"SDXC", 102399u, 102400u, "SDXC 100 GB", "100 GB free"},
        {"SDXC", 121942u, 60000u, "SDXC 119 GB", "58.6 GB free"},
        // To the nearest whole GB from the MB, not from the tenths: 100.45 GB up to 100.5.
        {"SDXC", 102860u, 102860u, "SDXC 100 GB", "100 GB free"},
        {"SDXC", 102861u, 102861u, "SDXC 100 GB", "100 GB free"},
        {"SDXC", 102900u, 102900u, "SDXC 100 GB", "100 GB free"},
        {"SDXC", 102911u, 102911u, "SDXC 100 GB", "100 GB free"},
        {"SDXC", 102912u, 102912u, "SDXC 101 GB", "101 GB free"},
        {"SDXC", 2097152u, 1047552u, "SDXC 2048 GB", "1023 GB free"},
    };
    setup();
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const diag_view_t v =
            build_card(k_cases[i].type, k_cases[i].capacity_mb, true, k_cases[i].free_mb);
        hac_test_check(strcmp(v.card_size, k_cases[i].size) == 0, v.card_size, k_cases[i].size,
                       __LINE__);
        hac_test_check(strcmp(v.card_free, k_cases[i].free) == 0, v.card_free, k_cases[i].free,
                       __LINE__);
    }
    // Not counted yet: its size alone.
    const diag_view_t counted = build_card("SDHC", 14772u, true, 14543u);
    const diag_view_t not_yet = build_card("SDHC", 14772u, false, 0u);
    HAC_CHECK(strcmp(not_yet.card_size, "SDHC 14.4 GB") == 0);
    HAC_CHECK(not_yet.card_free[0] == '\0');
    HAC_CHECK(!diag_view_equal(&counted, &not_yet));
    // Another card is another picture, a day's recordings of 4 MB are not.
    const diag_view_t another = build_card("SDXC", 14772u, true, 14543u);
    HAC_CHECK(!diag_view_equal(&counted, &another));
    const diag_view_t tomorrow = build_card("SDHC", 14772u, true, 14539u);
    HAC_CHECK(diag_view_equal(&counted, &tomorrow));
}

static void equal_ignores_what_the_screen_does_not_draw(void)
{
    setup();
    const diag_view_t a = build(DIAG_RECORDER_ON);
    // A new reading, its time, the wall clock moving: none of it drawn, the
    // same picture.
    g_r.air.co2_ppm = measurement_ok(735.0f, 5100u, 1u);
    g_r.wall_time_ms += 5000u;
    const diag_view_t b = build(DIAG_RECORDER_ON);
    HAC_CHECK(diag_view_equal(&a, &b));

    // A failure is not.
    g_sources[0].failures = 1u;
    const diag_view_t c = build(DIAG_RECORDER_ON);
    HAC_CHECK(!diag_view_equal(&a, &c));
    // Nor a status, an accuracy, the recorder.
    setup();
    g_r.air.iaq = measurement_ok(55.0f, 100u, 2u);
    g_r.air.iaq.accuracy = ACC_MEDIUM;
    const diag_view_t d = build(DIAG_RECORDER_ON);
    g_r.air.iaq.accuracy = ACC_HIGH;
    const diag_view_t e = build(DIAG_RECORDER_ON);
    HAC_CHECK(!diag_view_equal(&d, &e));
    HAC_CHECK(!diag_view_equal(&d, &(diag_view_t){0}));
    const diag_view_t g = build(DIAG_RECORDER_FULL);
    HAC_CHECK(!diag_view_equal(&e, &g));
}

static void without_sources_there_are_no_lines_for_them(void)
{
    setup();
    const diag_facts_t f = {.reading = &g_r};
    diag_view_t v;
    diag_view_build(&v, &f);
    HAC_CHECK_EQ_INT(v.slot_count, 0);
    HAC_CHECK(strcmp(v.fields[VM_FIELD_CO2].source, "") == 0);
}

// --- the network -------------------------------------------------------------------

#define NOW_MS 100000000u  // the monotonic time the reading's wall time was read at

static const time_zone_t k_vilnius_utc2 = {120, 0, {0u, 0u, 0u, 0}, {0u, 0u, 0u, 0}};

// A session working: the simulator's network, 412 messages, the last 30 s ago.
static diag_network_t online(void)
{
    diag_network_t n;
    memset(&n, 0, sizeof(n));
    n.present = true;
    n.has_net = true;
    n.net = NET_UP;
    n.rssi_dbm = -61;
    strcpy(n.net_info.ssid, "sim-ap");
    n.net_info.ipv4[0] = 192u;
    n.net_info.ipv4[1] = 0u;
    n.net_info.ipv4[2] = 2u;
    n.net_info.ipv4[3] = 10u;
    n.session = true;
    n.state_messages = 412u;
    n.published = true;
    n.last_published_ms = NOW_MS - 30000u;
    return n;
}

static diag_view_t build_net(const diag_network_t *n, link_status_t held)
{
    g_r.link = held;
    diag_facts_t f = facts();
    f.recorder = DIAG_RECORDER_ON;
    f.network = *n;
    f.now_ms = NOW_MS;
    f.zone = &k_vilnius_utc2;
    diag_view_t v;
    diag_view_build(&v, &f);
    return v;
}

static void a_working_session_and_its_network(void)
{
    setup();
    const diag_network_t n = online();
    const diag_view_t v = build_net(&n, LINK_ONLINE);
    HAC_CHECK(v.network_present);
    HAC_CHECK(strcmp(v.wifi_state, "up") == 0 && !v.wifi_trouble);
    HAC_CHECK(strcmp(v.ssid, "sim-ap") == 0);
    HAC_CHECK(strcmp(v.rssi, "-61 dBm") == 0);
    HAC_CHECK(strcmp(v.address, "192.0.2.10") == 0);
    HAC_CHECK(strcmp(v.broker_state, "online") == 0 && !v.broker_trouble);
    HAC_CHECK(strcmp(v.sent, "sent 412") == 0);
    HAC_CHECK(strcmp(v.refused, "refused 0") == 0 && !v.refused_trouble);
    // 2026-10-16T11:07:12Z, at UTC+2.
    HAC_CHECK(strcmp(v.last, "last 13:07") == 0);
}

static void the_network_in_trouble(void)
{
    setup();
    diag_network_t n = online();
    n.net = NET_CONNECTING;
    n.rssi_dbm = PORT_NET_RSSI_NONE;
    memset(n.net_info.ipv4, 0, sizeof(n.net_info.ipv4));
    n.session = false;
    n.refusals = 3u;
    n.last_published_ms = NOW_MS - 14u * 3600000u;  // late the evening before
    diag_view_t v = build_net(&n, LINK_NO_WIFI);
    HAC_CHECK(strcmp(v.wifi_state, "joining") == 0 && v.wifi_trouble);
    HAC_CHECK(strcmp(v.ssid, "sim-ap") == 0);  // the name asked for, also while not up
    HAC_CHECK(v.rssi[0] == '\0' && v.address[0] == '\0');
    HAC_CHECK(strcmp(v.broker_state, "offline") == 0 && v.broker_trouble);
    HAC_CHECK(strcmp(v.refused, "refused 3") == 0 && v.refused_trouble);
    HAC_CHECK(strcmp(v.last, "last 15.10 23:07") == 0);

    n.net = NET_FAILED;
    v = build_net(&n, LINK_NO_WIFI);
    HAC_CHECK(strcmp(v.wifi_state, "failed") == 0);
    n.net = NET_DOWN;
    v = build_net(&n, LINK_NO_WIFI);
    HAC_CHECK(strcmp(v.wifi_state, "off") == 0);
    n.refusals = 5000u;
    v = build_net(&n, LINK_NO_WIFI);
    HAC_CHECK(strcmp(v.refused, "refused 999+") == 0);
}

static void the_last_message_without_a_time_to_give(void)
{
    setup();
    diag_network_t n = online();
    n.published = false;
    diag_view_t v = build_net(&n, LINK_ONLINE);
    HAC_CHECK(strcmp(v.last, "last -") == 0);  // none yet

    n = online();
    g_r.wall_time_ms = 0u;  // the clock not set
    v = build_net(&n, LINK_ONLINE);
    HAC_CHECK(strcmp(v.last, "last --:--") == 0);

    setup();
    n.last_published_ms = NOW_MS + 1u;  // the monotonic clock restarted
    v = build_net(&n, LINK_ONLINE);
    HAC_CHECK(strcmp(v.last, "last --:--") == 0);
}

static void messages_sent_in_thousands_past_four_digits(void)
{
    setup();
    static const struct {
        uint32_t n;
        const char *text;
    } cases[] = {
        {0u, "sent 0"},
        {9999u, "sent 9999"},
        {10000u, "sent 10k"},
        {123456u, "sent 123k"},
        {999999u, "sent 999k"},
        {1000000u, "sent 999k+"},
        {UINT32_MAX, "sent 999k+"},
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        diag_network_t n = online();
        n.state_messages = cases[i].n;
        const diag_view_t v = build_net(&n, LINK_ONLINE);
        hac_test_check(strcmp(v.sent, cases[i].text) == 0, cases[i].text, __FILE__, __LINE__);
    }
}

static void a_name_that_is_not_text_is_shown_with_question_marks(void)
{
    setup();
    diag_network_t n = online();
    strcpy(n.net_info.ssid, "caf\xc3\xa9\x01net");  // UTF-8 and a control octet
    diag_view_t v = build_net(&n, LINK_ONLINE);
    HAC_CHECK(strcmp(v.ssid, "caf???net") == 0);
    memset(n.net_info.ssid, 'W', PORT_NET_SSID_MAX);  // the longest name there can be
    n.net_info.ssid[PORT_NET_SSID_MAX] = '\0';
    v = build_net(&n, LINK_ONLINE);
    HAC_CHECK_EQ_U64(strlen(v.ssid), PORT_NET_SSID_MAX);
}

static void without_telemetry_both_say_off(void)
{
    setup();
    const diag_network_t none = {.present = false};
    diag_view_t v = build_net(&none, LINK_OFF);
    HAC_CHECK(!v.network_present);
    HAC_CHECK(strcmp(v.wifi_state, "off") == 0 && !v.wifi_trouble);
    HAC_CHECK(strcmp(v.broker_state, "off") == 0 && !v.broker_trouble);
    HAC_CHECK(v.ssid[0] == '\0' && v.sent[0] == '\0' && v.refused[0] == '\0' && v.last[0] == '\0');

    // A reporter with no network port: the link taken as up.
    diag_network_t n = online();
    n.has_net = false;
    v = build_net(&n, LINK_ONLINE);
    HAC_CHECK(strcmp(v.wifi_state, "-") == 0 && !v.wifi_trouble);
    HAC_CHECK(v.ssid[0] == '\0' && v.rssi[0] == '\0' && v.address[0] == '\0');
}

// The network redraws as it changes (ADR 0038 and its amendment): the signal,
// an outage's start and end, the messages sent and the last. The held link
// does not: the screen does not draw it (ADR 0034).
static void the_network_redraws_live_signal_and_all(void)
{
    setup();
    const diag_network_t n = online();
    const diag_view_t a = build_net(&n, LINK_ONLINE);

    // The signal moved by a dB: redraw.
    diag_network_t m = online();
    m.rssi_dbm = (int8_t)(n.rssi_dbm - 1);
    const diag_view_t b = build_net(&m, LINK_ONLINE);
    HAC_CHECK(strcmp(a.rssi, b.rssi) != 0);
    HAC_CHECK(!diag_view_equal(&a, &b));
    // The bar's link changing alone: nothing to redraw.
    const diag_view_t c = build_net(&m, LINK_NO_WIFI);
    HAC_CHECK(diag_view_equal(&b, &c));
    // A message sent: redraw -- its count and, a minute on, its time.
    m = online();
    m.state_messages = 413u;
    const diag_view_t b2 = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&a, &b2));
    m = online();
    m.last_published_ms = NOW_MS - 90000u;  // a minute before the 13:07 one
    const diag_view_t b3 = build_net(&m, LINK_ONLINE);
    HAC_CHECK(strcmp(b3.last, "last 13:06") == 0);
    HAC_CHECK(!diag_view_equal(&a, &b3));

    // The Wi-Fi gone, the session with it: redraw.
    m = online();
    m.net = NET_CONNECTING;
    m.rssi_dbm = PORT_NET_RSSI_NONE;
    memset(m.net_info.ipv4, 0, sizeof(m.net_info.ipv4));
    m.session = false;
    const diag_view_t d = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&a, &d));
    // The Wi-Fi back, the session not yet: redraw; then the session: redraw.
    m = online();
    m.session = false;
    const diag_view_t f = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&d, &f));
    HAC_CHECK(!diag_view_equal(&f, &a));

    // Back with another address: redraw.
    m = online();
    m.net_info.ipv4[3] = 109u;
    const diag_view_t g = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&a, &g));
    // A refusal: redraw.
    m = online();
    m.refusals = 1u;
    const diag_view_t h = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&a, &h));
    // The radio that will not start: redraw.
    m = online();
    m.net = NET_FAILED;
    m.rssi_dbm = PORT_NET_RSSI_NONE;
    memset(m.net_info.ipv4, 0, sizeof(m.net_info.ipv4));
    m.session = false;
    const diag_view_t i = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&d, &i));

    // So does the network's name, and telemetry coming or going.
    m = online();
    strcpy(m.net_info.ssid, "other-ap");
    const diag_view_t j = build_net(&m, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&a, &j));
    const diag_network_t none = {.present = false};
    const diag_view_t k = build_net(&none, LINK_ONLINE);
    HAC_CHECK(!diag_view_equal(&a, &k));
}

// --- the devices beside the sensors, and the battery (docs/adr/0041) ----------------

static diag_view_t build_devices(diag_touch_t touch, diag_rtc_t rtc)
{
    diag_facts_t f = facts();
    f.touch = touch;
    f.rtc = rtc;
    diag_view_t v;
    diag_view_build(&v, &f);
    return v;
}

static diag_rtc_t rtc_drifting(float ppm)
{
    const diag_rtc_t rtc = {.state = DIAG_DEVICE_RUNNING, .drift_known = true, .drift_ppm = ppm};
    return rtc;
}

static void the_touch_controller_and_the_rtc_beside_the_sources(void)
{
    setup();
    const diag_touch_t touch = {.state = DIAG_DEVICE_RUNNING, .failures = 0u, .address = 0x5Du};
    const diag_view_t v = build_devices(touch, rtc_drifting(-20.8f));
    HAC_CHECK_EQ_INT(v.slot_count, 2);
    HAC_CHECK_EQ_INT(v.device_count, 2);
    HAC_CHECK(strcmp(v.devices[0].name, "touch") == 0);
    HAC_CHECK(strcmp(v.devices[0].state, "running") == 0);
    HAC_CHECK(!v.devices[0].trouble);
    HAC_CHECK(strcmp(v.devices[0].failures, "0") == 0);
    HAC_CHECK(strcmp(v.devices[0].detail, "at 0x5D") == 0);
    HAC_CHECK(strcmp(v.devices[1].name, "rtc") == 0);
    HAC_CHECK(strcmp(v.devices[1].state, "running") == 0);
    HAC_CHECK(strcmp(v.devices[1].detail, "drift -20.8 ppm") == 0);

    // The latch's other address; failures counted as the sources' are.
    const diag_touch_t moved = {.state = DIAG_DEVICE_RUNNING, .failures = 1200u, .address = 0x14u};
    const diag_view_t w = build_devices(moved, rtc_drifting(-20.8f));
    HAC_CHECK(strcmp(w.devices[0].detail, "at 0x14") == 0);
    HAC_CHECK(strcmp(w.devices[0].failures, "999+") == 0);
}

static void each_device_state_its_word_and_what_is_trouble(void)
{
    setup();
    static const struct {
        diag_device_state_t state;
        const char *word;
        bool trouble;
    } k_states[] = {
        {DIAG_DEVICE_STARTING, "starting", false}, {DIAG_DEVICE_RUNNING, "running", false},
        {DIAG_DEVICE_ASLEEP, "asleep", false},     {DIAG_DEVICE_MISSING, "missing", true},
        {DIAG_DEVICE_NO_TIME, "no time", true},
    };
    for (size_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        const diag_touch_t touch = {.state = k_states[i].state};
        const diag_rtc_t rtc = {.state = k_states[i].state};
        const diag_view_t v = build_devices(touch, rtc);
        HAC_CHECK_EQ_INT(v.device_count, 2);
        for (size_t d = 0u; d < 2u; ++d) {
            hac_test_check(strcmp(v.devices[d].state, k_states[i].word) == 0 &&
                               v.devices[d].trouble == k_states[i].trouble,
                           "a device's word and trouble", k_states[i].word, __LINE__);
        }
    }
    HAC_CHECK(diag_view_device_state(DIAG_DEVICE_NONE) == NULL);
}

static void a_device_the_build_does_not_have_has_no_line(void)
{
    setup();
    const diag_touch_t none = {.state = DIAG_DEVICE_NONE};
    const diag_rtc_t no_rtc = {.state = DIAG_DEVICE_NONE};
    HAC_CHECK_EQ_INT(build_devices(none, no_rtc).device_count, 0);
    // The RTC alone takes the first line after the sources.
    const diag_view_t v = build_devices(none, rtc_drifting(1.0f));
    HAC_CHECK_EQ_INT(v.device_count, 1);
    HAC_CHECK(strcmp(v.devices[0].name, "rtc") == 0);
    // An address not known, a drift not measured: nothing, and "drift -".
    const diag_touch_t unaddressed = {.state = DIAG_DEVICE_STARTING};
    const diag_rtc_t unmeasured = {.state = DIAG_DEVICE_RUNNING};
    const diag_view_t w = build_devices(unaddressed, unmeasured);
    HAC_CHECK(w.devices[0].detail[0] == '\0');
    HAC_CHECK(strcmp(w.devices[1].detail, "drift -") == 0);
}

static void the_drift_in_tenths_then_whole_ppm_never_wider(void)
{
    setup();
    static const struct {
        float ppm;
        const char *text;
    } k_drifts[] = {
        {-20.85f, "drift -20.9 ppm"}, {3.14f, "drift 3.1 ppm"},     {-0.02f, "drift 0.0 ppm"},
        {0.0f, "drift 0.0 ppm"},      {99.94f, "drift 99.9 ppm"},   {-99.94f, "drift -99.9 ppm"},
        {99.96f, "drift 100 ppm"},    {-150.4f, "drift -150 ppm"},  {-0.4f, "drift -0.4 ppm"},
        {5000.0f, "drift 999 ppm"},   {-5000.0f, "drift -999 ppm"},
    };
    const diag_touch_t none = {.state = DIAG_DEVICE_NONE};
    for (size_t i = 0u; i < sizeof(k_drifts) / sizeof(k_drifts[0]); ++i) {
        const diag_view_t v = build_devices(none, rtc_drifting(k_drifts[i].ppm));
        hac_test_check(strcmp(v.devices[0].detail, k_drifts[i].text) == 0, "the drift's text",
                       k_drifts[i].text, __LINE__);
    }
    const diag_view_t nan = build_devices(none, rtc_drifting(NAN));
    HAC_CHECK(strcmp(nan.devices[0].detail, "drift -") == 0);
}

static diag_view_t build_battery(measurement_f32_t percent, measurement_f32_t mv)
{
    g_r.battery_percent = percent;
    g_r.battery_mv = mv;
    return build(DIAG_RECORDER_ON);
}

// The gauge's four states (core/app/battery_gauge.h, battery_gauge_fill()).
static void the_battery_in_each_of_the_gauges_states(void)
{
    setup();
    diag_view_t v =
        build_battery(measurement_ok(74.0f, 100u, 3u), measurement_ok(3976.0f, 100u, 3u));
    HAC_CHECK(strcmp(v.battery, "74 %") == 0);
    HAC_CHECK(strcmp(v.battery_mv, "3976 mV") == 0);
    HAC_CHECK(!v.battery_trouble);
    // Not a cell: the voltage is real, the percentage is not.
    v = build_battery(measurement_status(VAL_UNAVAILABLE, 100u, 3u),
                      measurement_ok(4612.0f, 100u, 3u));
    HAC_CHECK(strcmp(v.battery, "n/a") == 0);
    HAC_CHECK(strcmp(v.battery_mv, "4612 mV") == 0);
    HAC_CHECK(!v.battery_trouble);
    // No sample yet -- and the simulator, which has no gauge.
    v = build_battery(measurement_status(VAL_UNAVAILABLE, 0u, 0u),
                      measurement_status(VAL_UNAVAILABLE, 0u, 0u));
    HAC_CHECK(strcmp(v.battery, "n/a") == 0);
    HAC_CHECK(v.battery_mv[0] == '\0');
    // Silent: no burst for minutes.
    v = build_battery(measurement_status(VAL_ERROR, 100u, 3u),
                      measurement_status(VAL_ERROR, 100u, 3u));
    HAC_CHECK(strcmp(v.battery, "ERR") == 0);
    HAC_CHECK(v.battery_mv[0] == '\0');
    HAC_CHECK(v.battery_trouble);
}

// Where the power comes from; on USB without the percentage, which would be the charger's, and with
// its millivolts. The source changing changes the picture (docs/adr/0043).
static void the_power_and_where_it_comes_from(void)
{
    setup();
    const measurement_f32_t percent = measurement_ok(100.0f, 100u, 3u);
    const measurement_f32_t mv = measurement_ok(4224.0f, 100u, 3u);
    g_r.power_source = POWER_SOURCE_USB;
    const diag_view_t usb = build_battery(percent, mv);
    HAC_CHECK(strcmp(usb.power, "USB") == 0);
    HAC_CHECK(usb.battery[0] == '\0');
    HAC_CHECK(strcmp(usb.battery_mv, "4224 mV") == 0);
    HAC_CHECK(!usb.battery_trouble);
    const diag_view_t silent = build_battery(measurement_status(VAL_ERROR, 100u, 3u),
                                             measurement_status(VAL_ERROR, 100u, 3u));
    HAC_CHECK(strcmp(silent.power, "USB") == 0);
    HAC_CHECK(!silent.battery_trouble);
    g_r.power_source = POWER_SOURCE_BATTERY;
    const diag_view_t cell = build_battery(percent, mv);
    HAC_CHECK(strcmp(cell.power, "battery") == 0);
    HAC_CHECK(strcmp(cell.battery, "100 %") == 0);
    HAC_CHECK(!diag_view_equal(&usb, &cell));
    g_r.power_source = POWER_SOURCE_UNKNOWN;
    const diag_view_t unknown = build_battery(percent, mv);
    HAC_CHECK(strcmp(unknown.power, "-") == 0);
    HAC_CHECK(strcmp(unknown.battery, "100 %") == 0);
    HAC_CHECK(!diag_view_equal(&unknown, &cell));
}

static bool same_as(const diag_view_t *a, diag_touch_t touch, diag_rtc_t rtc)
{
    const diag_view_t b = build_devices(touch, rtc);
    return diag_view_equal(a, &b);
}

// Everything of the devices and the battery redraws: the millivolts, the
// number, the gauge's state, the devices' lines.
static void what_of_the_devices_and_the_battery_redraws(void)
{
    setup();
    const diag_touch_t touch = {.state = DIAG_DEVICE_RUNNING, .address = 0x5Du};
    const diag_rtc_t rtc = rtc_drifting(-20.8f);
    g_r.battery_percent = measurement_ok(74.0f, 100u, 3u);
    g_r.battery_mv = measurement_ok(3976.0f, 100u, 3u);
    const diag_view_t a = build_devices(touch, rtc);

    // A new burst's median a millivolt lower, the percentage unchanged: redraw.
    g_r.battery_mv = measurement_ok(3975.0f, 112u, 3u);
    HAC_CHECK(!same_as(&a, touch, rtc));
    // The voltage gone, the number kept: redraw.
    g_r.battery_mv = measurement_status(VAL_ERROR, 112u, 3u);
    HAC_CHECK(!same_as(&a, touch, rtc));
    // The same millivolts measured again later: nothing to redraw.
    g_r.battery_mv = measurement_ok(3976.0f, 124u, 3u);
    HAC_CHECK(same_as(&a, touch, rtc));
    g_r.battery_percent = measurement_ok(72.0f, 112u, 3u);
    HAC_CHECK(!same_as(&a, touch, rtc));
    g_r.battery_percent = measurement_status(VAL_ERROR, 112u, 3u);
    HAC_CHECK(!same_as(&a, touch, rtc));

    g_r.battery_percent = measurement_ok(74.0f, 100u, 3u);
    HAC_CHECK(!same_as(&a, touch, rtc_drifting(-20.6f)));
    const diag_touch_t moved = {.state = DIAG_DEVICE_RUNNING, .address = 0x14u};
    HAC_CHECK(!same_as(&a, moved, rtc));
    const diag_touch_t failed = {.state = DIAG_DEVICE_RUNNING, .failures = 1u, .address = 0x5Du};
    HAC_CHECK(!same_as(&a, failed, rtc));
    const diag_touch_t asleep = {.state = DIAG_DEVICE_ASLEEP, .address = 0x5Du};
    HAC_CHECK(!same_as(&a, asleep, rtc));
    const diag_rtc_t gone = {.state = DIAG_DEVICE_NONE};
    HAC_CHECK(!same_as(&a, touch, gone));
    HAC_CHECK(same_as(&a, touch, rtc));
}

// --- all of it in a word ---------------------------------------------------------------------

static diag_health_t health(void)
{
    const diag_facts_t f = facts();
    return diag_health(&f);
}

static void before_every_sensor_has_started_nobody_knows(void)
{
    setup();
    HAC_CHECK(health().known && health().troubles == 0u);
    g_sources[1].state = DIAG_SOURCE_STARTING;
    HAC_CHECK(!health().known);
    diag_facts_t f = facts();
    f.source_count = 0u;
    HAC_CHECK(!diag_health(&f).known);
}

// Each part of the device counts once, however much of it is wrong, and what its sensors measure
// not beside the sensor that fails.
static void each_part_that_fails_is_a_trouble(void)
{
    setup();
    g_sources[1].state = DIAG_SOURCE_FAILING;
    HAC_CHECK_EQ_INT(health().troubles, 1);
    g_sources[0].state = DIAG_SOURCE_RESTARTING;
    HAC_CHECK_EQ_INT(health().troubles, 2);
    g_r.air.co2_ppm.status = VAL_ERROR;
    HAC_CHECK_EQ_INT(health().troubles, 2);
    HAC_CHECK(health().known);

    setup();
    g_r.air.co2_ppm.status = VAL_ERROR;
    g_r.air.iaq.status = VAL_ERROR;
    HAC_CHECK_EQ_INT(health().troubles, 1);

    setup();
    diag_facts_t f = facts();
    f.touch.state = DIAG_DEVICE_MISSING;
    HAC_CHECK_EQ_INT(diag_health(&f).troubles, 1);
    f.rtc.state = DIAG_DEVICE_NO_TIME;
    HAC_CHECK_EQ_INT(diag_health(&f).troubles, 2);
    g_r.battery_percent.status = VAL_ERROR;
    g_r.link = LINK_NO_BROKER;
    g_r.card = CARD_FULL;
    HAC_CHECK_EQ_INT(diag_health(&f).troubles, 5);
}

static void only_what_does_not_do_its_work_is_a_trouble(void)
{
    static const link_status_t k_links[] = {LINK_NO_WIFI, LINK_NO_BROKER, LINK_FAILED};
    static const card_status_t k_cards[] = {CARD_UNAVAILABLE, CARD_LOST, CARD_UNREADABLE, CARD_FULL,
                                            CARD_FAILED};
    setup();
    unsigned links = 0u;
    for (int link = LINK_OFF; link <= LINK_FAILED; ++link) {
        g_r.link = (link_status_t)link;
        links += health().troubles;
    }
    HAC_CHECK_EQ_INT(links, 3);
    for (size_t i = 0u; i < 3u; ++i) {
        g_r.link = k_links[i];
        HAC_CHECK_EQ_INT(health().troubles, 1);
    }
    setup();
    unsigned cards = 0u;
    for (int card = 0; card < CARD_STATUS_COUNT; ++card) {
        g_r.card = (card_status_t)card;
        cards += health().troubles;
    }
    HAC_CHECK_EQ_INT(cards, 5);
    for (size_t i = 0u; i < 5u; ++i) {
        g_r.card = k_cards[i];
        HAC_CHECK_EQ_INT(health().troubles, 1);
    }
    // What failed once and works again, a sensor asleep, a number that is not calibrated yet, one
    // that is old, a clock that nobody has set.
    setup();
    g_sources[0].failures = 9u;
    g_sources[0].restarts = 2u;
    g_r.air.co2_ppm.status = VAL_STALE;
    g_r.air.iaq = measurement_ok(60.0f, 100u, 2u);
    g_r.air.iaq.accuracy = ACC_UNRELIABLE;
    g_r.wall_time_ms = 0u;
    diag_facts_t f = facts();
    f.touch.state = DIAG_DEVICE_ASLEEP;
    f.rtc.state = DIAG_DEVICE_STARTING;
    HAC_CHECK(diag_health(&f).known && diag_health(&f).troubles == 0u);
}

int main(void)
{
    HAC_RUN(every_source_with_its_state_and_counts);
    HAC_RUN(each_source_state_its_word_and_what_is_trouble);
    HAC_RUN(a_source_without_a_name_is_a_question_mark);
    HAC_RUN(counts_stop_at_999_plus);
    HAC_RUN(every_reading_with_status_accuracy_and_source);
    HAC_RUN(how_a_reading_goes_on_between_its_source_s);
    HAC_RUN(one_line_for_iaq_or_the_gas);
    HAC_RUN(the_clock);
    HAC_RUN(what_the_card_does);
    HAC_RUN(what_card_it_is);
    HAC_RUN(equal_ignores_what_the_screen_does_not_draw);
    HAC_RUN(without_sources_there_are_no_lines_for_them);
    HAC_RUN(a_working_session_and_its_network);
    HAC_RUN(the_network_in_trouble);
    HAC_RUN(the_last_message_without_a_time_to_give);
    HAC_RUN(messages_sent_in_thousands_past_four_digits);
    HAC_RUN(a_name_that_is_not_text_is_shown_with_question_marks);
    HAC_RUN(without_telemetry_both_say_off);
    HAC_RUN(the_network_redraws_live_signal_and_all);
    HAC_RUN(the_touch_controller_and_the_rtc_beside_the_sources);
    HAC_RUN(each_device_state_its_word_and_what_is_trouble);
    HAC_RUN(a_device_the_build_does_not_have_has_no_line);
    HAC_RUN(the_drift_in_tenths_then_whole_ppm_never_wider);
    HAC_RUN(the_battery_in_each_of_the_gauges_states);
    HAC_RUN(the_power_and_where_it_comes_from);
    HAC_RUN(what_of_the_devices_and_the_battery_redraws);
    HAC_RUN(before_every_sensor_has_started_nobody_knows);
    HAC_RUN(each_part_that_fails_is_a_trouble);
    HAC_RUN(only_what_does_not_do_its_work_is_a_trouble);
    return hac_test_summary();
}
