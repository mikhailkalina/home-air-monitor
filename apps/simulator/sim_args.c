// SPDX-License-Identifier: Apache-2.0

#include "sim_args.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "domain/civil_time.h"
#include "hal_status.h"
#include "host_args.h"
#include "reporting/topics.h"

// Headless runs must terminate on their own, or CI hangs.
#define SIM_DEFAULT_HEADLESS_DURATION_S 600u

// The device id a simulator announces itself with unless --device-id says
// otherwise; a board's comes from its Wi-Fi MAC (mqtt_device_id_from_mac()), a
// form the simulator refuses in front of a real broker.
#define SIM_DEFAULT_DEVICE_ID "simulator"

// CHOICES: the time scales a real broker allows. Below 1, the heartbeat is
// further apart in real time than Home Assistant's expire_after, three of
// them, wants (ADR 0029); above 60, the reporter's 10 s for a connection
// (REPORT_CONNECT_TIMEOUT_MS) is under 167 ms of real time, little enough to
// give up on a broker that answers.
#define SIM_BROKER_TIME_SCALE_MIN 1.0
#define SIM_BROKER_TIME_SCALE_MAX 60.0

void sim_usage(const char *argv0)
{
    printf(
        "usage: %s [options]\n"
        "\n"
        "  --scenario-co2 <file>  CSV of what the SCD41 measures: CO2, temperature, humidity\n"
        "  --scenario-env <file>  CSV of what the BME68x measures: temperature, humidity,\n"
        "                         pressure, gas resistance, and IAQ if it has the column\n"
        "  --sensors <mode>       replay (default): the files feed the core directly;\n"
        "                         fake-i2c: the real SCD4x and BME68x drivers read device\n"
        "                         models on a fake I2C bus, which measure the files\n"
        "  --time-scale <n>       virtual seconds per real second (default 1)\n"
        "  --headless             no window: write frames instead (implies a duration)\n"
        "  --frames <dir>         directory for the headless PNG frames\n"
        "  --zoom <f>             window scale, 1 = one panel pixel per screen pixel\n"
        "  --duration <s>         stop after this many virtual seconds (0 = never)\n"
        "  --wall-time <utc>      start the wall clock here, YYYY-MM-DDTHH:MM:SSZ, instead\n"
        "                         of at this PC's time; it moves on with --time-scale\n"
        "  --no-wall-time         no wall clock: the board before its RTC is set\n"
        "  --record <dir>         write each source's rows into <dir>/data/, as the board\n"
        "                         writes them to its card\n"
        "  --recording <file>     replay a recording (the board's or --record's) as the\n"
        "                         source its name says: <day>_scd4x.csv, <day>_bme68x.csv;\n"
        "                         repeatable, one per source. The wall clock starts at\n"
        "                         the earliest first row unless --wall-time says otherwise\n"
        "  --taps <list>          scripted taps, \"<seconds>:<x>,<y>;...\" in panel pixels: a\n"
        "                         tap switches between the home and diagnostics screens\n"
        "                         (headless or windowed; the window's clicks do the same)\n"
        "  --telemetry <mode>     publish over MQTT to a broker model in memory, over a\n"
        "                         simulated network: stdout prints every message the\n"
        "                         broker takes, loopback its sessions and wills and a summary\n"
        "  --device-id <id>       the device id in the topics, [A-Za-z0-9_-], at most 32\n"
        "                         (default " SIM_DEFAULT_DEVICE_ID "); two simulators on one\n"
        "                         broker need two: with one id they take each other's\n"
        "                         session over\n"
        "  --net-script <list>    the network cut and restored, \"<seconds>:down;<seconds>:up\"\n"
        "  --broker <url>         publish to a real MQTT broker, mqtt://<host>[:<port>] -- a\n"
        "                         Home Assistant's -- in real time: --time-scale 1 to 60%s\n"
        "  --mqtt-user <name>     the user to log in to --broker as; the password comes from\n"
        "                         the environment, " SIM_MQTT_PASSWORD_ENV ", never from here\n"
        "  --power <supply>       usb; battery:<mv>, a cell at <mv> millivolts; or\n"
        "                         profile:<file>, the two over time (scenarios/\n"
        "                         battery_drain.csv). On a battery the sensors are read at\n"
        "                         its pace and the simulated chip is off in between, its\n"
        "                         memory lost but for what the board keeps; at the end, what\n"
        "                         it cost and how long a cell lasts (default: no power port,\n"
        "                         the bar's \"Battery n/a\")\n"
        "  --interval <s>         on a battery, CO2 every so many seconds: 60 to 600, 300\n"
        "                         unless given\n"
        "  --dynamic <on|off>     ... and a look at temperature and humidity every 100 s in\n"
        "                         between, and a measurement when they have moved: on\n"
        "                         unless given\n"
        "  --help\n"
        "\n"
        "Panel: %ux%u, 16 grey levels. E-paper timings and ghosting are measured on the\n"
        "panel (platform/host/epd_emulation.h, docs/adr/0008-panel-timing.md). The window\n"
        "waits out each refresh divided by --time-scale: use 1 to see the real latency.\n",
        argv0,
#ifdef HAC_SIM_MQTT
        "",
#else
        "\n                         (not in this build: libmosquitto was not found)",
#endif
        SIM_PANEL_WIDTH, SIM_PANEL_HEIGHT);
}

// --- one option each ---------------------------------------------------------
//
// `text` is the value that followed it, or NULL for a flag. False, having said
// what was wrong.

typedef bool (*take_fn)(sim_args_t *a, const char *text);

static bool take_sensors(sim_args_t *a, const char *text)
{
    if (strcmp(text, "replay") == 0) {
        a->sensors = SIM_SENSORS_REPLAY;
    } else if (strcmp(text, "fake-i2c") == 0) {
        a->sensors = SIM_SENSORS_FAKE_I2C;
    } else {
        fprintf(stderr, "--sensors must be replay or fake-i2c, not %s\n", text);
        return false;
    }
    return true;
}

static bool take_time_scale(sim_args_t *a, const char *text)
{
    if (!host_arg_positive(text, &a->time_scale)) {
        fprintf(stderr, "--time-scale must be a number greater than 0, not %s\n", text);
        return false;
    }
    return true;
}

static bool take_zoom(sim_args_t *a, const char *text)
{
    double zoom = 0.0;
    if (!host_arg_positive(text, &zoom)) {
        fprintf(stderr, "--zoom must be a number greater than 0, not %s\n", text);
        return false;
    }
    a->zoom = (float)zoom;
    return true;
}

static bool take_duration(sim_args_t *a, const char *text)
{
    if (!host_arg_u32(text, &a->duration_s)) {
        fprintf(stderr, "--duration must be whole seconds, not %s\n", text);
        return false;
    }
    a->duration_set = true;
    return true;
}

static bool take_wall_time(sim_args_t *a, const char *text)
{
    civil_time_t t;
    if (!civil_time_parse_iso8601_utc(text, &t) || !civil_time_to_unix_ms(&t, &a->wall_time_ms)) {
        fprintf(stderr, "--wall-time must be UTC as YYYY-MM-DDTHH:MM:SSZ, not %s\n", text);
        return false;
    }
    a->wall_time_pinned = true;
    return true;
}

static bool take_no_wall_time(sim_args_t *a, const char *text)
{
    (void)text;
    a->no_wall_time = true;
    return true;
}

static bool take_headless(sim_args_t *a, const char *text)
{
    (void)text;
    a->headless = true;
    return true;
}

static bool take_interval(sim_args_t *a, const char *text)
{
    if (!host_arg_u32(text, &a->settings.interval_s) || !settings_valid(&a->settings)) {
        fprintf(stderr, "--interval must be %u to %u whole seconds, not %s\n",
                SETTINGS_INTERVAL_MIN_S, SETTINGS_INTERVAL_MAX_S, text);
        return false;
    }
    a->settings_given = true;
    return true;
}

static bool take_dynamic(sim_args_t *a, const char *text)
{
    a->settings.dynamic = strcmp(text, "on") == 0;
    if (!a->settings.dynamic && strcmp(text, "off") != 0) {
        fprintf(stderr, "--dynamic must be on or off, not %s\n", text);
        return false;
    }
    a->settings_given = true;
    return true;
}

static bool take_recording(sim_args_t *a, const char *text)
{
    if (a->recording_count >= SIM_MAX_RECORDINGS) {
        fprintf(stderr, "--recording may be given at most %u times\n",
                (unsigned)SIM_MAX_RECORDINGS);
        return false;
    }
    a->recordings[a->recording_count++] = text;
    return true;
}

static bool take_telemetry(sim_args_t *a, const char *text)
{
    if (strcmp(text, "stdout") == 0) {
        a->telemetry = SIM_TELEMETRY_STDOUT;
    } else if (strcmp(text, "loopback") == 0) {
        a->telemetry = SIM_TELEMETRY_LOOPBACK;
    } else {
        fprintf(stderr, "--telemetry must be stdout or loopback, not %s\n", text);
        return false;
    }
    return true;
}

typedef struct {
    const char *name;
    bool has_value;
    take_fn take;  // NULL: the text itself is kept, at `text`
    size_t text;   // offsetof() a const char * in sim_args_t
} option_t;

#define TEXT_OPTION(name, field) {(name), true, NULL, offsetof(sim_args_t, field)}

static const option_t k_options[] = {
    TEXT_OPTION("--scenario-co2", scenario_co2),
    TEXT_OPTION("--scenario-env", scenario_env),
    TEXT_OPTION("--frames", frames_dir),
    TEXT_OPTION("--record", record_dir),
    TEXT_OPTION("--taps", taps),
    TEXT_OPTION("--device-id", device_id),
    TEXT_OPTION("--net-script", net_script),
    TEXT_OPTION("--broker", broker),
    TEXT_OPTION("--mqtt-user", mqtt_user),
    TEXT_OPTION("--power", power),
    {"--sensors", true, take_sensors, 0u},
    {"--time-scale", true, take_time_scale, 0u},
    {"--zoom", true, take_zoom, 0u},
    {"--duration", true, take_duration, 0u},
    {"--wall-time", true, take_wall_time, 0u},
    {"--recording", true, take_recording, 0u},
    {"--telemetry", true, take_telemetry, 0u},
    {"--no-wall-time", false, take_no_wall_time, 0u},
    {"--headless", false, take_headless, 0u},
    {"--interval", true, take_interval, 0u},
    {"--dynamic", true, take_dynamic, 0u},
};

static const option_t *find_option(const char *arg)
{
    for (size_t i = 0u; i < sizeof(k_options) / sizeof(k_options[0]); ++i) {
        if (strcmp(arg, k_options[i].name) == 0) {
            return &k_options[i];
        }
    }
    return NULL;
}

static bool take_option(sim_args_t *a, const option_t *o, const char *text)
{
    if (o->take != NULL) {
        return o->take(a, text);
    }
    memcpy((char *)a + o->text, &text, sizeof(text));
    return true;
}

// --- which go together -----------------------------------------------------------

static bool check_broker(sim_args_t *out)
{
    if (out->telemetry != SIM_TELEMETRY_OFF) {
        fprintf(stderr, "--broker and --telemetry each choose a broker: give one of them\n");
        return false;
    }
#ifdef HAC_SIM_MQTT
    char err[SIM_MQTT_ERROR_MAX];
    if (adp_telemetry_mqtt_parse_url(out->broker, &out->broker_url, err, sizeof(err)) != HAL_OK) {
        // Not the URL itself: one with a password in it is refused, and
        // must not be printed either.
        fprintf(stderr, "--broker: %s\n", err);
        return false;
    }
#else
    fprintf(stderr, "--broker: this build has no MQTT client -- libmosquitto 2.x was not "
                    "found when it was configured (install libmosquitto-dev, configure "
                    "again)\n");
    return false;
#endif
    out->telemetry = SIM_TELEMETRY_BROKER;
    if (out->time_scale < SIM_BROKER_TIME_SCALE_MIN ||
        out->time_scale > SIM_BROKER_TIME_SCALE_MAX) {
        fprintf(stderr,
                "--broker runs in real time, at a --time-scale from %.0f to %.0f: a real "
                "broker's keepalive and Home Assistant's expire_after are real seconds\n",
                SIM_BROKER_TIME_SCALE_MIN, SIM_BROKER_TIME_SCALE_MAX);
        return false;
    }
    return true;
}

static bool check_telemetry(sim_args_t *out)
{
    if (out->broker != NULL && !check_broker(out)) {
        return false;
    }
    if (out->mqtt_user != NULL && out->broker == NULL) {
        fprintf(stderr, "--mqtt-user needs --broker\n");
        return false;
    }
    if (out->telemetry == SIM_TELEMETRY_OFF &&
        (out->device_id != NULL || out->net_script != NULL)) {
        fprintf(stderr, "--device-id and --net-script need --telemetry or --broker\n");
        return false;
    }
    if (out->device_id == NULL) {
        out->device_id = SIM_DEFAULT_DEVICE_ID;
    }
    if (out->broker != NULL && mqtt_device_id_is_from_mac(out->device_id)) {
        fprintf(stderr,
                "--device-id %s: that is a board's id (" MQTT_DEVICE_ID_MAC_PREFIX
                " and a MAC), and on a real broker the simulator would take that board's place "
                "in Home Assistant; choose another\n",
                out->device_id);
        return false;
    }
    return true;
}

static bool check(sim_args_t *out)
{
    if (out->frames_dir != NULL && !out->headless) {
        // --frames without --headless would open a window and never write a
        // file, which is not what anyone means by it.
        out->headless = true;
    }
    if (out->headless && !out->duration_set) {
        out->duration_s = SIM_DEFAULT_HEADLESS_DURATION_S;
    }
    if (out->no_wall_time && out->wall_time_pinned) {
        fprintf(stderr, "--wall-time and --no-wall-time contradict each other\n");
        return false;
    }
    if (!check_telemetry(out)) {
        return false;
    }
    if (out->settings_given && out->power == NULL) {
        fprintf(stderr, "--interval and --dynamic are a battery's: they need --power\n");
        return false;
    }
    if (out->recording_count > 0u && out->sensors == SIM_SENSORS_FAKE_I2C) {
        fprintf(stderr, "a recording replays into the core directly: --recording needs "
                        "--sensors replay\n");
        return false;
    }
    return true;
}

bool sim_args_parse(int argc, char **argv, sim_args_t *out)
{
    memset(out, 0, sizeof(*out));
    out->time_scale = 1.0;
    out->zoom = 1.0f;
    out->settings = settings_default();

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            sim_usage(argv[0]);
            exit(0);
        }
        const option_t *o = find_option(argv[i]);
        if (o == NULL) {
            fprintf(stderr, "unknown option: %s\n", argv[i]);
            sim_usage(argv[0]);
            return false;
        }
        const char *text = NULL;
        if (o->has_value) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s needs a value\n", o->name);
                return false;
            }
            text = argv[++i];
        }
        if (!take_option(out, o, text)) {
            return false;
        }
    }
    return check(out);
}
