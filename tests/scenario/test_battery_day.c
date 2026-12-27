// SPDX-License-Identifier: Apache-2.0
//
// What a day on a battery does and costs (docs/adr/0052-the-battery-policy.md), over the
// board's own sensor drivers and with every sleep a deep one (tests/support/battery_rig.h):
// how often the device wakes, measures and reports in still air, which changes of a room
// it notices and how soon, and what it does when the supply, the network or the cell goes.
//
// The charge is the energy model's (platform/host/energy_model.h), an ESTIMATE: held to
// bounds, so that a change of the policy that costs days shows.

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "battery_rig.h"
#include "domain/measurement.h"
#include "energy_model.h"
#include "hac_test.h"

#define SECOND_MS 1000u
#define MINUTE_MS 60000u
#define HOUR_MS 3600000u
#define DAY_MS 86400000u
#define INTERVAL_MS 300000u
#define WAKES_A_DAY (DAY_MS / INTERVAL_MS)

// Requirement P8 of docs/phase-5-plan.md: six weeks.
#define DAYS_ASKED_FOR 42.0

static const settings_t REGULAR = {.interval_s = 300u, .dynamic = false};
static const settings_t WITH_LOOKS = {.interval_s = 300u, .dynamic = true};

static battery_rig_day_t g_day;

static void begin(battery_rig_room_fn room, settings_t settings)
{
    const battery_rig_config_t cfg = {.settings = settings, .room = room, .reports = true};
    battery_rig_begin(&cfg, &g_day);
}

static double report(const char *what)
{
    const energy_use_t *u = &g_day.meter.use;
    const double ma = energy_model_average_ma(u);
    printf("  %s: %u wakes, %u + %u measurements, %u looks, %u reports (%u failed), %zu "
           "redraws; %.2f mA: %.0f days\n",
           what, u->wakes, u->co2_measurements, u->air_measurements, u->looks, u->reports,
           g_day.failed_reports, g_day.redraw_count, ma, energy_model_days(ma));
    return energy_model_days(ma);
}

// When CO2 was first shown within `ppm` of `value`, from `from_ms` on.
static uint64_t first_near(float value, float ppm, uint64_t from_ms)
{
    for (size_t i = 0u; i < g_day.reading_count; ++i) {
        const measurement_f32_t *co2 = &g_day.readings[i].reading.air.co2_ppm;
        const float off = co2->value - value;
        if (g_day.readings[i].at_ms >= from_ms && co2->status == VAL_OK && off <= ppm &&
            off >= -ppm) {
            return g_day.readings[i].at_ms;
        }
    }
    return UINT64_MAX;
}

static uint32_t full_redraws(void)
{
    uint32_t n = 0u;
    for (size_t i = 0u; i < g_day.redraw_count; ++i) {
        n += (g_day.redraws[i].action == UPDATE_FULL) ? 1u : 0u;
    }
    return n;
}

// --- still air ------------------------------------------------------------------------

static battery_rig_air_t still_air(uint64_t at_ms)
{
    (void)at_ms;
    return (battery_rig_air_t){.co2_ppm = 620.0f, .temperature_c = 21.5f, .humidity_rh = 45.0f};
}

static void still_air_is_a_wake_in_five_minutes_and_a_report_an_hour(void)
{
    begin(still_air, REGULAR);
    battery_rig_run_until(DAY_MS);
    const double days = report("a day of still air");
    HAC_CHECK(g_day.meter.use.wakes >= WAKES_A_DAY - 1u);
    HAC_CHECK(g_day.meter.use.wakes <= WAKES_A_DAY + 2u);  // and the warm-up's end
    HAC_CHECK(g_day.meter.use.co2_measurements <= WAKES_A_DAY + 2u);
    HAC_CHECK_EQ_INT(g_day.meter.use.air_measurements, WAKES_A_DAY);
    HAC_CHECK_EQ_INT(g_day.meter.use.looks, 0);
    // The first, one when the SCD41 is warm, one an hour.
    HAC_CHECK(g_day.meter.use.reports >= 23u);
    HAC_CHECK(g_day.meter.use.reports <= 26u);
    HAC_CHECK_EQ_INT(g_day.failed_reports, 0);
    HAC_CHECK_EQ_INT(g_day.wills, 0);
    HAC_CHECK_EQ_INT(strcmp(battery_rig_kept_status(), "online"), 0);
    // The first frame full, and not one after it.
    HAC_CHECK_EQ_INT(full_redraws(), 1);
    HAC_CHECK(g_day.redraw_count <= 4u);
    HAC_CHECK(days > DAYS_ASKED_FOR);
    battery_rig_end();
}

static void the_discovery_goes_out_once_a_day(void)
{
    begin(still_air, REGULAR);
    battery_rig_run_until(DAY_MS - HOUR_MS);
    const uint32_t first = g_day.discovery;
    HAC_CHECK(first > 0u);
    battery_rig_run_until(2u * DAY_MS - 2u * HOUR_MS);
    HAC_CHECK_EQ_INT(g_day.discovery, 2u * first);
    battery_rig_end();
}

static void looks_are_two_wakes_more_an_interval(void)
{
    begin(still_air, WITH_LOOKS);
    battery_rig_run_until(DAY_MS);
    const double days = report("... with looks");
    HAC_CHECK(g_day.meter.use.looks >= 2u * WAKES_A_DAY - 6u);
    HAC_CHECK(g_day.meter.use.looks <= 2u * WAKES_A_DAY);
    HAC_CHECK(g_day.meter.use.wakes >= 3u * WAKES_A_DAY - 6u);
    HAC_CHECK(g_day.meter.use.wakes <= 3u * WAKES_A_DAY + 2u);
    HAC_CHECK(g_day.meter.use.co2_measurements <= WAKES_A_DAY + 2u);
    HAC_CHECK_EQ_INT(g_day.looks_that_found, 0);
    HAC_CHECK(days > DAYS_ASKED_FOR);
    battery_rig_end();
}

// Every ten minutes the board still wakes for the BME680 every five.
static void a_longer_interval_is_the_scd41s_alone(void)
{
    begin(still_air, (settings_t){.interval_s = 600u, .dynamic = false});
    battery_rig_run_until(DAY_MS);
    (void)report("... every ten minutes");
    HAC_CHECK(g_day.meter.use.co2_measurements <= WAKES_A_DAY / 2u + 3u);
    HAC_CHECK_EQ_INT(g_day.meter.use.air_measurements, WAKES_A_DAY);
    HAC_CHECK(g_day.meter.use.wakes <= WAKES_A_DAY + 6u);
    battery_rig_end();
}

// --- the settings from Home Assistant ----------------------------------------------------

// Asked for between two reports: taken at the next, an hour later at the most, and only once.
static void a_setting_asked_for_is_taken_at_the_next_report(void)
{
    begin(still_air, REGULAR);
    battery_rig_run_until(4u * HOUR_MS);
    HAC_CHECK(battery_rig_asleep());
    battery_rig_ask(SETTING_INTERVAL, "600");
    battery_rig_run_until(4u * HOUR_MS + 1u);
    HAC_CHECK_EQ_INT(strcmp(battery_rig_kept_command(SETTING_INTERVAL), "600"), 0);
    const uint32_t states = g_day.states;
    const uint32_t reports = g_day.meter.use.reports;
    battery_rig_run_until(5u * HOUR_MS + 5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_day.meter.use.reports, reports + 1u);
    HAC_CHECK_EQ_INT(g_day.states, states + 2u);  // the report's and the answer
    HAC_CHECK(strstr(battery_rig_kept_state(), "\"interval\":600,") != NULL);
    HAC_CHECK_EQ_INT(strcmp(battery_rig_kept_command(SETTING_INTERVAL), ""), 0);

    const uint32_t measured = g_day.meter.use.co2_measurements;
    battery_rig_run_until(11u * HOUR_MS + 5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_day.meter.use.co2_measurements, measured + 36u);  // six an hour
    HAC_CHECK_EQ_INT(g_day.states, states + 2u + 6u);
    HAC_CHECK_EQ_INT(g_day.failed_reports, 0);
    HAC_CHECK_EQ_INT(g_day.wills, 0);
    battery_rig_end();
}

// --- a room that changes ----------------------------------------------------------------

#define ENTERED_MS (6u * HOUR_MS + 20u * SECOND_MS)
#define LEFT_MS (ENTERED_MS + 30u * MINUTE_MS)
#define BREATH_PPM 400.0f

// Somebody comes in for half an hour: CO2 up by 400 ppm within two minutes, and with it
// warmth and moisture.
static battery_rig_air_t somebody_comes_in(uint64_t at_ms)
{
    battery_rig_air_t air = still_air(at_ms);
    if (at_ms < ENTERED_MS || at_ms >= LEFT_MS) {
        return air;
    }
    const uint64_t since_ms = at_ms - ENTERED_MS;
    const float share =
        (since_ms < 2u * MINUTE_MS) ? (float)since_ms / (float)(2u * MINUTE_MS) : 1.0f;
    air.co2_ppm += share * BREATH_PPM;
    air.temperature_c += share * 0.4f;
    air.humidity_rh += share * 2.0f;
    return air;
}

// The same without the warmth: nothing that a look could see.
static battery_rig_air_t co2_alone_rises(uint64_t at_ms)
{
    battery_rig_air_t air = still_air(at_ms);
    air.co2_ppm = somebody_comes_in(at_ms).co2_ppm;
    return air;
}

static uint64_t seen_after(battery_rig_room_fn room, settings_t settings, const char *what)
{
    begin(room, settings);
    battery_rig_run_until(LEFT_MS + HOUR_MS);
    const uint64_t seen_ms =
        first_near(still_air(0u).co2_ppm + BREATH_PPM, 100.0f, ENTERED_MS) - ENTERED_MS;
    printf("  %s: seen %llu s after, %u extra measurements\n", what,
           (unsigned long long)(seen_ms / SECOND_MS), g_day.extra_measurements);
    battery_rig_end();
    return seen_ms;
}

static void a_look_finds_who_comes_in(void)
{
    const uint64_t without = seen_after(somebody_comes_in, REGULAR, "without looks");
    HAC_CHECK(without > 3u * MINUTE_MS);
    HAC_CHECK(without <= INTERVAL_MS + 10u * SECOND_MS);
    const uint64_t with = seen_after(somebody_comes_in, WITH_LOOKS, "with looks");
    HAC_CHECK(with <= 3u * MINUTE_MS);
    HAC_CHECK(g_day.looks_that_found >= 1u);
}

static void co2_that_rises_alone_waits_for_the_next_measurement(void)
{
    const uint64_t with = seen_after(co2_alone_rises, WITH_LOOKS, "CO2 alone");
    HAC_CHECK(with > 3u * MINUTE_MS);
    HAC_CHECK(with <= INTERVAL_MS + 10u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_day.looks_that_found, 0);
    // Seen, it is followed: a minute later, and again, until two hold still.
    HAC_CHECK(g_day.extra_measurements >= 4u);
    HAC_CHECK(g_day.extra_measurements <= 8u);
}

#define AIRED_MS (6u * HOUR_MS + 30u * SECOND_MS)
#define AIRED_FOR_MS (4u * MINUTE_MS)

// A window opened for four minutes and shut: three degrees and seven percent.
static battery_rig_air_t a_window_is_opened(uint64_t at_ms)
{
    battery_rig_air_t air = still_air(at_ms);
    if (at_ms > AIRED_MS) {
        const uint64_t since_ms = at_ms - AIRED_MS;
        const float share =
            (since_ms < AIRED_FOR_MS) ? (float)since_ms / (float)AIRED_FOR_MS : 1.0f;
        air.temperature_c -= share * 3.0f;
        air.humidity_rh -= share * 7.0f;
    }
    return air;
}

// What a number that stands at the room's is off by: the BME680 model's humidity comes back
// 0.8 % high through Bosch's compensation.
#define SHOWN_RIGHT_C 0.1f
#define SHOWN_RIGHT_RH 1.0f

// How far the numbers shown were from the room, from `from_ms` to `to_ms`, at worst.
static battery_rig_air_t worst_error(battery_rig_room_fn room, uint64_t from_ms, uint64_t to_ms)
{
    battery_rig_air_t worst = {0};
    size_t i = 0u;
    for (uint64_t at_ms = from_ms; at_ms <= to_ms; at_ms += SECOND_MS) {
        while (i + 1u < g_day.reading_count && g_day.readings[i + 1u].at_ms <= at_ms) {
            ++i;
        }
        const air_sample_t *shown = &g_day.readings[i].reading.air;
        const battery_rig_air_t air = room(at_ms);
        worst.temperature_c =
            fmaxf(worst.temperature_c, fabsf(shown->temperature_c.value - air.temperature_c));
        worst.humidity_rh =
            fmaxf(worst.humidity_rh, fabsf(shown->humidity_rh.value - air.humidity_rh));
    }
    return worst;
}

// Temperature and humidity move with the SCD41's extra measurements, though a single shot
// reads four degrees colder than the BME680 whose level they keep (docs/adr/0049).
static void an_airing_is_shown_before_the_next_regular_measurement(void)
{
    begin(a_window_is_opened, WITH_LOOKS);
    battery_rig_run_until(7u * HOUR_MS);
    const battery_rig_air_t before = worst_error(a_window_is_opened, HOUR_MS, AIRED_MS);
    const battery_rig_air_t during =
        worst_error(a_window_is_opened, AIRED_MS, AIRED_MS + INTERVAL_MS);
    const battery_rig_air_t after =
        worst_error(a_window_is_opened, AIRED_MS + INTERVAL_MS + 2u * MINUTE_MS, 7u * HOUR_MS);
    printf("  a window opened: off by %.2f C and %.1f %% at worst in its first five minutes\n",
           (double)during.temperature_c, (double)during.humidity_rh);
    HAC_CHECK(before.temperature_c < SHOWN_RIGHT_C && before.humidity_rh < SHOWN_RIGHT_RH);
    HAC_CHECK(during.temperature_c < 2.0f);  // 3 when it stood until the next one
    HAC_CHECK(after.temperature_c < SHOWN_RIGHT_C && after.humidity_rh < SHOWN_RIGHT_RH);
    battery_rig_end();
}

// The scenario files' day: the quiet one, with CO2 that goes up and down every eight
// minutes. What moves costs, and is bounded.
static void a_day_of_meetings_is_bounded(void)
{
    begin(NULL, WITH_LOOKS);
    battery_rig_run_until(DAY_MS);
    (void)report("a day of meetings");
    HAC_CHECK(g_day.meter.use.co2_measurements <= DAY_MS / MINUTE_MS + 2u);
    HAC_CHECK(g_day.meter.use.reports <= DAY_MS / (4u * MINUTE_MS) + 1u);
    HAC_CHECK(full_redraws() <= g_day.redraw_count / 10u + 1u);
    battery_rig_end();
}

// --- the supply ---------------------------------------------------------------------------

static void usb_wakes_it_and_a_battery_puts_it_back(void)
{
    begin(still_air, REGULAR);
    const uint64_t plugged_ms = 2u * HOUR_MS + 2u * MINUTE_MS;
    battery_rig_run_until(plugged_ms);
    HAC_CHECK(battery_rig_asleep());
    HAC_CHECK(strstr(battery_rig_kept_state(), "\"co2\":620") != NULL);
    const uint32_t wakes = g_day.meter.use.wakes;
    const uint32_t states = g_day.states;
    const uint32_t discovery = g_day.discovery;

    battery_rig_set_supply(POWER_SOURCE_USB, 4220u);
    battery_rig_run_until(plugged_ms + HOUR_MS);
    HAC_CHECK(!battery_rig_asleep());
    HAC_CHECK_EQ_INT(battery_rig_mode(), POWER_MODE_USB);
    HAC_CHECK_EQ_INT(g_day.meter.use.wakes, wakes);  // this one is not the cell's to pay
    // A session kept, its heartbeat a minute, and Home Assistant told of it.
    HAC_CHECK(g_day.states - states >= 58u);
    HAC_CHECK_EQ_INT(g_day.discovery, 2u * discovery);

    battery_rig_set_supply(POWER_SOURCE_BATTERY, BATTERY_RIG_CELL_MV);
    const uint32_t reports = g_day.meter.use.reports;
    battery_rig_run_until(plugged_ms + 2u * HOUR_MS + 8u * MINUTE_MS);
    HAC_CHECK(battery_rig_asleep());
    HAC_CHECK_EQ_INT(g_day.discovery, 3u * discovery);
    HAC_CHECK(g_day.meter.use.reports > reports);
    HAC_CHECK_EQ_INT(g_day.wills, 0);
    HAC_CHECK_EQ_INT(g_day.failures, 0);

    // The SCD41 went from its shots to its periodic measurement and back, four degrees each
    // time, and the numbers shown did not go with it.
    const battery_rig_air_t worst = worst_error(still_air, MINUTE_MS, battery_rig_now_ms());
    HAC_CHECK(worst.temperature_c < SHOWN_RIGHT_C);
    HAC_CHECK(worst.humidity_rh < SHOWN_RIGHT_RH);
    battery_rig_end();
}

static void a_low_cell_reports_an_hour_and_looks_no_more(void)
{
    begin(somebody_comes_in, WITH_LOOKS);
    battery_rig_set_supply(POWER_SOURCE_BATTERY, POWER_POLICY_LOW_MV);
    battery_rig_run_until(LEFT_MS + HOUR_MS);
    HAC_CHECK_EQ_INT(battery_rig_mode(), POWER_MODE_LOW);
    HAC_CHECK_EQ_INT(g_day.meter.use.looks, 0);
    HAC_CHECK(g_day.extra_measurements > 0u);
    // One an hour, the first and what its warm-up's end brings; none for who came in.
    HAC_CHECK(g_day.meter.use.reports <= 10u);
    battery_rig_end();
}

static void an_empty_cell_is_left_alone_until_usb_comes(void)
{
    begin(still_air, REGULAR);
    battery_rig_run_until(HOUR_MS);
    battery_rig_set_supply(POWER_SOURCE_BATTERY, POWER_POLICY_CRITICAL_MV);
    // Not at once: a report sags a cell. By the gauge's median, and for ten minutes.
    battery_rig_run_until(HOUR_MS + 12u * MINUTE_MS);
    HAC_CHECK_EQ_INT(battery_rig_mode(), POWER_MODE_LOW);
    HAC_CHECK(!battery_rig_scd41_asleep());
    battery_rig_run_until(HOUR_MS + 32u * MINUTE_MS);
    HAC_CHECK_EQ_INT(battery_rig_mode(), POWER_MODE_CRITICAL);
    HAC_CHECK(battery_rig_asleep());
    HAC_CHECK(battery_rig_scd41_asleep());
    // The last thing it did is a frame of its own, which says so.
    const battery_rig_redraw_t last_frame = g_day.redraws[g_day.redraw_count - 1u];
    HAC_CHECK_EQ_INT(last_frame.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(last_frame.result, APP_REDRAW_SHOWN);
    HAC_CHECK(last_frame.at_ms >= HOUR_MS + 12u * MINUTE_MS);
    HAC_CHECK(strstr(battery_rig_kept_state(), "\"power_source\":\"battery\"") != NULL);
    const energy_use_t used = g_day.meter.use;
    const size_t redraws = g_day.redraw_count;

    // It recovers at rest, as a cell does, and that ends nothing.
    battery_rig_set_supply(POWER_SOURCE_BATTERY, BATTERY_RIG_CELL_MV);
    battery_rig_run_until(DAY_MS / 2u);
    HAC_CHECK_EQ_INT(g_day.meter.use.wakes, used.wakes);
    // Nor does the button, which finds the frame there.
    battery_rig_press_button();
    battery_rig_run_until(DAY_MS);
    HAC_CHECK_EQ_INT(g_day.meter.use.wakes, used.wakes + 1u);
    HAC_CHECK(battery_rig_asleep());
    HAC_CHECK(battery_rig_scd41_asleep());
    HAC_CHECK_EQ_U64(g_day.redraw_count, redraws);
    HAC_CHECK_EQ_INT(g_day.meter.use.co2_measurements, used.co2_measurements);
    HAC_CHECK_EQ_INT(g_day.meter.use.air_measurements, used.air_measurements);
    HAC_CHECK_EQ_INT(g_day.meter.use.reports, used.reports);
    HAC_CHECK_EQ_INT(g_day.failures, 0);

    battery_rig_set_supply(POWER_SOURCE_USB, 4220u);
    // CO2 is back once the sensor has warmed up, and none before: the first measurement
    // after a wake-up is worth nothing.
    battery_rig_run_until(DAY_MS + 30u * SECOND_MS);
    HAC_CHECK(!battery_rig_scd41_asleep());
    HAC_CHECK_EQ_INT(g_day.readings[g_day.reading_count - 1u].reading.air.co2_ppm.status,
                     VAL_WARMUP);
    battery_rig_run_until(DAY_MS + 90u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_day.readings[g_day.reading_count - 1u].reading.air.co2_ppm.status, VAL_OK);
    battery_rig_run_until(DAY_MS + HOUR_MS);
    HAC_CHECK_EQ_INT(battery_rig_mode(), POWER_MODE_USB);
    HAC_CHECK(g_day.redraws[redraws].glass != last_frame.glass);
    HAC_CHECK_EQ_INT(g_day.failures, 0);
    HAC_CHECK(strstr(battery_rig_kept_state(), "\"power_source\":\"usb\"") != NULL);
    battery_rig_end();
}

// --- the network --------------------------------------------------------------------------

static link_status_t shown_link(void)
{
    return g_day.readings[g_day.reading_count - 1u].reading.link;
}

static void a_night_without_wifi_costs_a_few_attempts(void)
{
    begin(still_air, REGULAR);
    battery_rig_run_until(2u * HOUR_MS);
    HAC_CHECK_EQ_INT(shown_link(), LINK_ONLINE);
    const uint32_t reports = g_day.meter.use.reports;
    const uint32_t measured = g_day.meter.use.co2_measurements;

    battery_rig_set_network(false);
    battery_rig_run_until(12u * HOUR_MS);
    HAC_CHECK_EQ_INT(g_day.meter.use.reports, reports);
    HAC_CHECK(g_day.failed_reports >= 10u);
    HAC_CHECK(g_day.failed_reports <= 14u);
    HAC_CHECK(g_day.meter.use.failed_radio_ms <= 14u * 31u * SECOND_MS);
    HAC_CHECK_EQ_INT(shown_link(), LINK_NO_WIFI);
    HAC_CHECK_EQ_INT(g_day.meter.use.co2_measurements, measured + 10u * HOUR_MS / INTERVAL_MS);

    battery_rig_set_network(true);
    battery_rig_run_until(14u * HOUR_MS);
    HAC_CHECK(g_day.meter.use.reports > reports);
    HAC_CHECK_EQ_INT(shown_link(), LINK_ONLINE);
    HAC_CHECK_EQ_INT(g_day.wills, 0);
    (void)report("a day with a night without Wi-Fi");
    battery_rig_end();
}

// --- the panel ----------------------------------------------------------------------------

static uint32_t redraws_that(app_redraw_result_t ended)
{
    uint32_t n = 0u;
    for (size_t i = 0u; i < g_day.redraw_count; ++i) {
        n += (g_day.redraws[i].result == ended) ? 1u : 0u;
    }
    return n;
}

// A panel that takes nothing for a day: a try an hour once the first dozen have failed. The
// rest of the day is any other's, and the cell's six weeks are still there.
static void a_day_with_a_dead_panel_is_a_day_like_any_other(void)
{
    begin(still_air, REGULAR);
    battery_rig_break_panel(true);
    battery_rig_run_until(DAY_MS);
    const double days = report("... with a dead panel");
    HAC_CHECK_EQ_INT(redraws_that(APP_REDRAW_SHOWN), 0);
    HAC_CHECK(redraws_that(APP_REDRAW_FAILED) >= 24u);
    HAC_CHECK(redraws_that(APP_REDRAW_FAILED) <= 12u + 24u);
    HAC_CHECK(g_day.meter.use.wakes <= WAKES_A_DAY + 12u + 24u);
    HAC_CHECK(g_day.meter.use.co2_measurements >= WAKES_A_DAY - 1u);
    HAC_CHECK(g_day.meter.use.co2_measurements <= WAKES_A_DAY + 2u);
    HAC_CHECK(g_day.meter.use.reports >= 23u);
    HAC_CHECK(days > DAYS_ASKED_FOR);

    battery_rig_break_panel(false);
    battery_rig_run_until(DAY_MS + HOUR_MS + INTERVAL_MS);
    HAC_CHECK(redraws_that(APP_REDRAW_SHOWN) >= 1u);
    battery_rig_end();
}

int main(void)
{
    HAC_RUN(still_air_is_a_wake_in_five_minutes_and_a_report_an_hour);
    HAC_RUN(the_discovery_goes_out_once_a_day);
    HAC_RUN(looks_are_two_wakes_more_an_interval);
    HAC_RUN(a_longer_interval_is_the_scd41s_alone);
    HAC_RUN(a_setting_asked_for_is_taken_at_the_next_report);
    HAC_RUN(a_look_finds_who_comes_in);
    HAC_RUN(co2_that_rises_alone_waits_for_the_next_measurement);
    HAC_RUN(an_airing_is_shown_before_the_next_regular_measurement);
    HAC_RUN(a_day_of_meetings_is_bounded);
    HAC_RUN(usb_wakes_it_and_a_battery_puts_it_back);
    HAC_RUN(a_low_cell_reports_an_hour_and_looks_no_more);
    HAC_RUN(an_empty_cell_is_left_alone_until_usb_comes);
    HAC_RUN(a_night_without_wifi_costs_a_few_attempts);
    HAC_RUN(a_day_with_a_dead_panel_is_a_day_like_any_other);
    return hac_test_summary();
}
