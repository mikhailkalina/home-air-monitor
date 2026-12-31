# Home Air Monitor — codebase architecture

**Companion to** `requirements.md`
**Scope:** repository layout, layering, port interfaces, dual build for ESP32 and native PC, the simulator, testing strategy, and the procedure for porting to new platforms.

---

## 1. Analysis of the requirements document

### 1.1 What the requirements get right and we keep unchanged

| Decision in the requirements | Assessment |
|---|---|
| A single normalized `air_reading_t` as the contract between layers | The key decision. Kept and extended |
| Sensors unaware of consumers; UI does not poll sensors; MQTT does not read drivers | This is the foundation for platform abstraction |
| Reporting isolated (MQTT / Matter / HTTP as interchangeable backends) | Already almost a port — we formalize it |
| CO₂ (SCD41) separated from VOC/IAQ (BME68x) | Correct, and it shapes the data source model |
| Dirty flag and thresholds for e-paper updates | Pure business logic — moved into the core and covered by tests |
| ESP-IDF 5.x as the primary framework | Agreed, but it must be **one adapter among several**, not the frame of the whole project |

### 1.2 What needs to change

**1. The project tree in §7.1 of the requirements hard-wires ESP-IDF into the repository structure.**
`main/` + `components/` is an ESP-IDF project layout. If the repository root coincides with the ESP-IDF project layout, ESP-IDF stops being an implementation detail and becomes load-bearing: building the logic on a PC becomes impossible, and so does adding a second platform. The relationship must be inverted — a platform-independent core at the top level, with the ESP-IDF project as one application under `apps/`.

**2. `air_reading_t` carries no validity status.**
Yet §15.1 requires that "a sensor error must be shown on screen and in MQTT" and that "the device must not hang when a single sensor fails", and §9.2 requires a stale-data indicator. With the current structure, an SCD41 failure is indistinguishable from `co2_ppm = 0`. Every value needs its own `status` and `timestamp`.

**3. No execution model is defined.**
§15.3 says "split FreeRTOS tasks by responsibility" — but FreeRTOS tasks inside business logic make it both non-portable and untestable. The core should be a single-threaded run-to-completion state machine; concurrency belongs in the adapters.

**4. No testing strategy.**
The requirements say nothing about unit tests, CI or static analysis. Meanwhile, behaviours such as "CO₂ rose by 50 ppm → refresh the display", "one Wi-Fi window every 10 minutes", "data is stale → show the indicator" take hours to verify on hardware and milliseconds on a PC.

**5. Time (`timestamp_ms`, `uptime_s`, intervals) must not come from the system inside the core.**
Otherwise the test "what happens after 8 hours on battery" is impossible to write. The clock is a port.

**6. Deep sleep on the ESP32-S3 is effectively a reboot.**
The core must be able to serialize its state before sleeping and restore it afterwards. This is an architectural requirement, not a detail of §11, and the simulator must be able to emulate that cold start.

---

## 2. Architectural principle

**Hexagonal architecture (ports and adapters).**

```
                    ┌──────────────────────────────────────────┐
                    │                  CORE                    │
                    │   domain · app · ui · policy · scheduler  │
   ports (.h)  ◄────┤   plain C11: no OS, no malloc,           ├────►  ports (.h)
                    │   no esp_*, no stdio, no time()          │
                    └──────────────────────────────────────────┘
                          ▲                              ▲
             ┌────────────┴────────────┐    ┌────────────┴────────────┐
             │  platform/esp32_t5s3    │    │   platform/host         │
             │  ESP-IDF, FreeRTOS,     │    │   SDL2, files, stdio,   │
             │  EPDiy, NVS, esp-mqtt   │    │   libmosquitto, fake HW │
             └─────────────────────────┘    └─────────────────────────┘
                          ▲                              ▲
                  apps/firmware_esp32              apps/simulator
                                                  apps/tests (fakes)
```

### 2.1 Dependency rule (enforced in CI)

1. `core/` depends **only** on `ports/*.h` and a subset of the C standard library (`stdint`, `stdbool`, `stddef`, `string`, `math`). Forbidden: `stdio.h`, `time.h`, `malloc`, `esp_*`, `freertos/*`, `SDL*`.
2. `ports/` is headers only. Not a single `.c` file. Of `core/`, it takes two headers of plain types: `domain/measurement.h` and `frame/framebuffer.h`.
3. `platform/<name>/` implements the ports. It contains no business logic and calls no core functions other than publishing events.
4. `drivers/` (BME68x, SCD4x, GT911, EPD) depend only on `ports/*.h` — the bus, the clock, the log, `port_sensor.h` with the domain types it brings (`core/domain/measurement.h`), and `port_input.h` — and therefore build and test on a PC. A driver's `sensor_source_t` wrapper lives beside it in `drivers/`, not in `platform/` (ADR 0014), and so does the GT911's `port_input` implementation (ADR 0025). Vendored code under `drivers/*/vendor/` keeps its own includes.
5. `apps/<name>/` is the only place where **composition** (wiring) happens: adapters are constructed and handed to the core.
6. The directories of `core/` depend in one direction, with `ports/` among them: `domain`, `text`, `frame`, `ports`, `config`, `history`, `ui`, `sensing`, `recording`, `reporting`, `app`. Each includes its own headers and those of the directories before it, never of one after it (ADR 0046). A new directory gets its place in that order first.

Enforced in CI by `scripts/check_sources.sh`, as an allow-list: a header that is not on it is refused, whatever its name.

| Layer | `<...>` | `"..."` |
|---|---|---|
| `core/` | `stdint`, `stdbool`, `stddef`, `string`, `math` | its own headers, by their path from `core/`, in the order of rule 6; `ports/*.h`, but not in `domain/`, `text/` and `frame/` |
| `ports/` | the same | `ports/*.h`; of `core/`, `domain/measurement.h` and `frame/framebuffer.h` |
| `drivers/`, outside `vendor/` | the same | `ports/*.h`; its own and its `vendor/` headers; of `core/`, `domain/measurement.h`; the BME68x's, Bosch's BSEC2 |

A quoted header must exist where its layer allows it, so an adapter's header is refused in `core/` without the script knowing its name. `scripts/tests/test_include_check.sh` holds the check to an exact set of violations.

The script holds only these three layers to their includes. The modules of `apps/` and `platform/` that need no ESP-IDF -- `rtc_sync.c`, `fw_image.c`, `adp_net_pure.c` and the like -- are held to that by their host tests, which compile them where ESP-IDF's headers do not exist.

### 2.2 Why C11 rather than C++

- ESP-IDF, BSEC2, and the Sensirion and Bosch drivers are all C; avoiding wrappers reduces friction.
- Interfaces are hand-written vtable structs: explicit, predictable in size, easy to substitute in tests.
- No exceptions, RTTI or hidden allocations — which matters for deep sleep and for static memory analysis.

**Exception:** the simulator GUI (`platform/host/sim_gui/`) may be written in C++17, since it is never built for the target. The core knows nothing about it.

---

## 3. Repository layout

Every directory, and in it the files to look for first. What a file does is said at the top of the file; what is planned and not written yet stands below the tree, not in it.

```
home-air-monitor/
├── CMakeLists.txt, CMakePresets.json   # the host build: core, drivers, simulator, tests (8)
├── cmake/                          # sources_core.cmake, sources_drivers.cmake: THE source lists,
│                                   #   one for the host and ESP-IDF; warnings, BSEC2
│
├── ports/                          # ★ HEADERS ONLY. The platform contract (5)
│
├── core/                           # ★ ALL BUSINESS LOGIC, in the order of 2.1, rule 6
│   ├── domain/                     # what is measured, its status and age (4.1); CO2's and
│   │                               #   IAQ's bands (ADR 0021); date and local time without time.h (ADR 0023);
│   │                               #   the network as it was given, network.h (ADR 0066); which
│   │                               #   firmware is newer, firmware.h (ADR 0067)
│   ├── text/                       # text without stdio; UTF-8, a character at a time
│   ├── frame/                      # the framebuffer, port_display's too
│   ├── config/                     # over port_storage: the look, which layout, style, units and
│   │                               #   language the home screen has (ADR 0058, 0060, 0061)
│   ├── history/                    # what was read, a record a minute, in a ring over port_flash;
│   │                               #   and one quantity of it as a graph needs it (ADR 0062)
│   ├── ui/                         # view_model.c, diagnostics_view.c: what is said, decided;
│   │                               #   home_layouts.c, where and how the home screen has it, a table
│   │                               #   for each style and layout (ADR 0060); screen_*.c: drawn, with gfx.c,
│   │                               #   fonts/ and icons/, both generated (ADR 0057); the menu's, tiles
│   │                               #   on two pages, and its pages', over menu_parts.c, also say what
│   │                               #   is under a finger, which is a button.c wherever it leads somewhere
│   │                               #   (ADR 0058); home_picture.c, a layout in a style as a small
│   │                               #   picture to choose it by; graph_view.c, what a graph says and how high it is
│   │                               #   (ADR 0062); card_view.c, what is said of the card (ADR 0064);
│   │                               #   network_view.c, of the network, qr_code.c, and setup_form.c, the
│   │                               #   page that a phone gets (ADR 0066);
│   │                               #   languages.c, every word in every language (ADR 0061)
│   ├── sensing/                    # sensor_manager: polling, priorities, fault tolerance (6.3)
│   ├── recording/                  # a source's samples and the log to the card's files (ADR 0024);
│   │                               #   card_status.c, how that goes in one word (ADR 0064)
│   ├── reporting/                  # what goes over MQTT and when: reporter.c between port_net and
│   │                               #   port_telemetry, the messages, the policy (ADR 0029, 0030);
│   │                               #   firmware_offers.c, a newer firmware's offer (ADR 0067)
│   └── app/                        # app_core.c, the loop without the waiting (6.1), and what it
│                                   #   decides with: update_policy, screen_controller, tap,
│                                   #   battery_gauge, power_status, link_hold; for a battery,
│                                   #   power_policy and duty_cycle (ADR 0052)
│
├── drivers/                        # ★ Drivers over port_i2c — they build on a PC too. A sensor's
│   │                               #   sensor_source_t is *_source.c, its numbers *_limits.h
│   ├── scd4x/                      # CO₂; Sensirion's driver in vendor/, unmodified (ADR 0015)
│   ├── bme68x/                     # the rest of the air; Bosch's API in vendor/ (ADR 0016), and
│   │                               #   the source over BSEC2, built only with its archive (ADR 0020)
│   ├── gt911/                      # touch: the controller, its events, port_input (ADR 0025)
│   └── pcf8563/                    # the RTC; no port (ADR 0023)
│
├── platform/
│   ├── esp32_t5s3/                 # the board, over ESP-IDF:
│   │                               #   board_config.h   every pin, address and panel limit
│   │                               #   adp_<port>.c     a port implemented; adp_*_limits.h its
│   │                               #                    numbers
│   │                               #   *_pure.c         an adapter's decisions, without ESP-IDF
│   │                               #                    and tested on the host
│   │                               #   board_*.c        what no port covers: the button, the rail,
│   │                               #                    the RTC's INT, the battery's divider,
│   │                               #                    the deep sleep
│   │                               #   usb_disk.c       the card lent to a PC (ADR 0036)
│   │                               #   net_settings.c   the network and the broker, kept (ADR 0065)
│   │                               #   image_signature.c  whether the owner signed it (ADR 0067)
│   │                               #   epd_white_path.c the partial refresh's waveform (ADR 0035)
│   └── host/                       # the PC: a window or PNG frames, a virtual clock, files,
│       │                           #   scripted touches and network, a broker model or a real one;
│       │                           #   epd_emulation.h and epd_model.c, the panel as measured;
│       │                           #   energy_model.h, what each thing on a battery costs
│       ├── i2c_models/             # the devices on the fake bus, from their datasheets (5.4)
│       └── replay/                 # a CSV file as a sensor_source_t (7.1)
│
├── apps/                           # compositions: the only place where dependencies are wired
│   ├── firmware_esp32/             # an ESP-IDF project: sdkconfig.defaults, the overlays over it,
│   │   │                           #   partitions.csv
│   │   ├── main/                   # main.c, the composition; event_loop.c, the task that steps the
│   │   │   │                       #   core and waits; card_writer.c, the card's task; the console,
│   │   │   │                       #   the update, fw_update.c, from the card or by fw_fetch.c over
│   │   │   │                       #   the network (ADR 0067); the clock from the network, a crash's
│   │   │   │                       #   report on its way to the card (ADR 0063); setup_*.c,
│   │   │   │                       #   the network set up from a phone (ADR 0066)
│   │   │   └── bench/              # what measures the board, behind Kconfig symbols of its own
│   │   ├── components/             # hac_core, hac_drivers, hac_platform, hac_contract: thin
│   │   │                           #   wrappers over the directories above
│   │   └── test_app/               # the ports' contracts on the board (ADR 0009)
│   ├── simulator/                  # main.c, the composition and the wait loop; sim_*.c its parts
│   ├── slideshow/, photo_frame/    # test apps: a picture a minute (ADR 0012). photo_frame's
│   │                               #   photographs are private and gitignored
│   └── tools/                      # font_gen, icon_gen, image_gen: generated files' generators
│
├── tests/
│   ├── unit/                       # one file per module; the firmware's tasks among them, over the
│   │                               #   fake FreeRTOS of support/fake_rtos/ (ADR 0044)
│   ├── contract/                   # ★ run against ANY implementation of a port (9.2); esp32/ holds
│   │                               #   the board's runners
│   ├── scenario/                   # days pushed through the core in seconds (9.3)
│   ├── golden/                     # each screen against its reference frame, a PNG beside each
│   ├── cli/                        # the simulator from its command line, whole runs
│   ├── fuzz/                       # libFuzzer: the CSV parser
│   └── support/                    # the harness and the fakes
│
├── scenarios/                      # ★ data for the simulator
├── scripts/                        # check_sources.sh, the layers' guard; board.sh, the board
│                                   #   flashed and talked to from WSL; their tests;
│                                   #   offer_firmware.py, a release signed and offered (ADR 0067)
└── docs/                           # this document; adr/, the decisions; hardware/board_notes.md,
                                    #   the board as it is, and board_log.md, its runs; history.md,
                                    #   what each branch did
```

Planned, with the phase of section 10 that brings it:

| What | When |
|---|---|
| What else phase 6 was to have -- the SCD41's calibration, `port_display`'s contract: `docs/phase-6-ui.md` | 6 |
| A Matter reporter beside MQTT's | 7 |
| `platform/host/sim_gui/` in C++17, the simulator's control panel (7.2) | when it is needed |

Two points deserve emphasis:

- `apps/firmware_esp32/components/hac_core/CMakeLists.txt` contains **no copy of the source list** — it includes the same `cmake/sources_core.cmake`. One list of files feeds both builds, so they cannot drift apart.
- The simulator is not "a second firmware" but an application that performs composition, exactly like the firmware.

---

## 4. Data model

### 4.1 A measurement with explicit status

```c
/* core/domain/measurement.h */

typedef enum {
    VAL_UNAVAILABLE = 0,  /* sensor absent, or does not provide this quantity */
    VAL_WARMUP,           /* sensor warming up (SCD41, BME68x burn-in)        */
    VAL_OK,
    VAL_STALE,            /* value older than the allowed age                 */
    VAL_ERROR,            /* read failure or physically implausible value     */
} value_status_t;

typedef enum {             /* how far the source trusts its own number (ADR 0021) */
    ACC_NOT_REPORTED = 0,  /* most sources: no verdict */
    ACC_UNRELIABLE, ACC_LOW, ACC_MEDIUM, ACC_HIGH,
} value_accuracy_t;

typedef struct {
    float            value;
    value_status_t   status;
    uint64_t         ts_ms;      /* monotonic acquisition time */
    uint8_t          source_id;  /* which sensor_source produced it */
    value_accuracy_t accuracy;   /* beside the status, not one of them */
} measurement_f32_t;

typedef enum {                 /* what the device measures: the one list (ADR 0048) */
    QUANTITY_TEMPERATURE = 0,
    QUANTITY_HUMIDITY,
    QUANTITY_PRESSURE,
    QUANTITY_CO2,
    QUANTITY_IAQ,
    QUANTITY_VOC_INDEX,
    QUANTITY_GAS_RESISTANCE,
    QUANTITY_COUNT,
} quantity_t;

typedef union {                /* a measurement of each, by name and by quantity_t */
    struct {
        measurement_f32_t temperature_c;
        measurement_f32_t humidity_rh;
        measurement_f32_t pressure_hpa;
        measurement_f32_t co2_ppm;
        measurement_f32_t iaq;
        measurement_f32_t voc_index;
        measurement_f32_t gas_resistance_ohm;
    };
    measurement_f32_t by_quantity[QUANTITY_COUNT];
} air_sample_t;

typedef struct {               /* what the device knows now, for its screens */
    air_sample_t air;          /* merged from the sources; the state message's too */

    measurement_f32_t battery_percent;
    measurement_f32_t battery_mv;
    uint8_t           battery_bars;   /* quarters; on USB about how full the cell is (ADR 0057) */
    power_source_t    power_source;   /* USB, the battery, or unknown (ADR 0043) */

    touch_status_t touch;      /* a touch would be answered, is not listened for, or the
                                  controller does not answer (ADR 0025) */
    card_status_t card;        /* what the device does with the card of its recordings (ADR 0064) */
    bool unreported;           /* on a battery: the numbers drawn are newer than the last
                                  report's (ADR 0057) */
    usb_link_t usb;            /* what it is to a PC: a serial port, a disk, nothing (ADR 0057) */
    link_status_t link;        /* held a minute, or how the last report ended (ADR 0031) */
    int8_t wifi_rssi_dbm;      /* when it was last up */
    uint64_t wall_time_ms;     /* real time, if synchronized */
} air_reading_t;
```

What this buys directly against the requirements:

- §15.1 "a sensor error must be shown on screen and in MQTT" — `status` is both rendered in the UI and serialized into the payload.
- §9.2 "stale data indicator" — `VAL_STALE` is derived in the core from `ts_ms` and `now_ms`, and tested with a fake clock.
- §13.1 "SCD41 warm-up" — `VAL_WARMUP` instead of garbage values at start-up.
- §4.3 "data sources" — `source_id` records whether temperature came from the BME68x or, in a degraded mode, from the SCD41.

**Adding a quantity**, PM2.5 for one (§15.2). What treats all quantities alike loops over `quantity_t`: the merge, ageing, statuses, the recordings and their replay. What is left to write:

1. `measurement.h`: the quantity, last in `quantity_t`, and its name, last in `air_sample_t`; the line in `measurement.c` that holds the two together. `port_sensor.h`: its `SENS_CAP_*` bit.
2. `record_format.c`: its column in a recording. Nothing builds without it.
3. `mqtt_payload.c`: its keys in the state message. `ha_discovery.h/.c`: its entity. A test fails without them.
4. What nothing reminds of, because it is a decision: the deltas that redraw and publish it, its place on a screen, its key in the log (`loop_log.c`).
5. The driver, and in the composition the order of its sources.

### 4.2 State that survives deep sleep

```c
/* core/app/persisted_state.h — in RTC slow memory on the ESP32 */
typedef struct {
    uint32_t magic;
    uint32_t version;
    uint64_t saved_ms;
    uint32_t sleeps;                  /* since the last cold start */
    sensor_manager_kept_t sensors;    /* the schedule, the last readings, and each source's own
                                         state: BSEC's whole instance among them */
    update_policy_kept_t policy;      /* the reading on the glass, the partial budget */
    uint64_t rendered_ms;             /* ... and when it was drawn */
    /* the redraws' backoff, what the recorder has seen, the link shown */
    power_status_kept_t power;        /* the battery gauge */
    duty_cycle_kept_t duty;           /* the battery's pace (ADR 0052) */
    reporter_kept_t reporter;         /* what was reported last, and what is owed */
    uint32_t crc32;
} persisted_state_t;
```

Each module keeps its changing fields in a `<module>_kept_t` of its own, apart from what a boot sets up again, and goes on by copying it back (ADR 0051). `app_core_prepare_sleep()` puts the block together and stores it through `port_storage`; `app_core_init()` finds it there after the sleep. A block that is damaged, another version's or from the clock's future is no block: the device starts as from a power-on. What BSEC has learnt survives a loss of power too, by its driver's own record in flash (ADR 0050).

---

## 5. Ports (the platform contract)

The substantive parts follow. The common style is a vtable plus an opaque `impl`.

### 5.1 Shared types

```c
/* ports/hal_status.h */
typedef enum {
    HAL_OK = 0,
    HAL_ERR_TIMEOUT,
    HAL_ERR_IO,
    HAL_ERR_NOT_FOUND,
    HAL_ERR_INVALID_ARG,
    HAL_ERR_NO_MEM,
    HAL_ERR_UNSUPPORTED,
    HAL_ERR_BUSY,
    HAL_ERR_NOT_READY,
} hal_status_t;
```

`esp_err_t` never reaches the core; the mapping happens in `platform/esp32_t5s3/adp_*.c`.

### 5.2 The clock — the most important port

```c
/* ports/port_clock.h */
typedef struct port_clock_s port_clock_t;
struct port_clock_s {
    uint64_t (*now_ms)(const port_clock_t *self);       /* monotonic */
    uint64_t (*wall_ms)(const port_clock_t *self);      /* UTC, 0 if unsynchronized */
    void     (*delay_ms)(const port_clock_t *self, uint32_t ms);
    void *impl;
};
```

`now_ms()` goes on through a deep sleep, by its length: what is kept through one is full of times (ADR 0051). The board's esp_timer restarts at every boot, so its clock goes on from the RTC timer, which does not (ADR 0053).

The core **never** calls `esp_timer_get_time()`, `xTaskGetTickCount()` or `time()`. Consequences:

- the test "there must be exactly N publishes over six hours" runs in milliseconds;
- the simulator supports `--time-scale 3600`, replaying a full day in 24 seconds;
- no flaky tests caused by wall-clock timing.

`wall_ms()` is UTC. On the board it is ESP-IDF's system time, set at boot from the PCF8563 when
the chip says its time is valid, at the console by `time_set`, and since phase 4f by SNTP once
Wi-Fi is up -- each answer, an hour apart, also measuring the RTC by its alarm's tick on INT,
stamped in an interrupt, and writing it to the start of a second, in steps the event loop takes
(`apps/firmware_esp32/main/net_time.c`, `rtc_sync.c`, ADR 0023's amendment); until then it is 0. The core turns it into local time itself (`core/domain/civil_time.h`), with a zone rule
the composition passes in -- the status bar's time of the last reading (ADR 0023, 0057).

### 5.3 The sensor abstraction (the seam that files plug into)

```c
/* ports/port_sensor.h */
typedef enum {                        /* a bit for each quantity_t */
    SENS_CAP_TEMPERATURE = 1u << QUANTITY_TEMPERATURE,
    SENS_CAP_HUMIDITY    = 1u << QUANTITY_HUMIDITY,
    SENS_CAP_PRESSURE    = 1u << QUANTITY_PRESSURE,
    SENS_CAP_CO2         = 1u << QUANTITY_CO2,
    SENS_CAP_IAQ         = 1u << QUANTITY_IAQ,
    SENS_CAP_VOC         = 1u << QUANTITY_VOC_INDEX,
    SENS_CAP_GAS_RES     = 1u << QUANTITY_GAS_RESISTANCE,
} sensor_caps_t;

typedef air_sample_t sensor_sample_t;  /* one source's part of the air (4.1) */

typedef struct sensor_source_s sensor_source_t;
struct sensor_source_s {
    const char   *name;
    uint8_t       id;
    sensor_caps_t caps;

    hal_status_t (*init)(sensor_source_t *self);
    hal_status_t (*start)(sensor_source_t *self);              /* begin a measurement */
    uint32_t     (*ready_in_ms)(const sensor_source_t *self);  /* when to read        */
    hal_status_t (*read)(sensor_source_t *self, sensor_sample_t *out);
    hal_status_t (*suspend)(sensor_source_t *self, void *state, size_t *size);  /* before a deep
                                                                  sleep: what it goes on with */
    hal_status_t (*resume)(sensor_source_t *self, const void *state, size_t size);  /* after it,
                                                                  instead of init() */
    void         (*deinit)(sensor_source_t *self);
    hal_status_t (*set_ambient)(sensor_source_t *self,         /* optional: NULL      */
                                const sensor_ambient_t *ambient);
    hal_status_t (*set_interval)(sensor_source_t *self, uint32_t interval_ms);  /* optional: how
                                                                  often it will be asked */
    hal_status_t (*look)(sensor_source_t *self, sensor_sample_t *out);  /* optional: something
                                                                  quicker than a measurement */
    hal_status_t (*power_down)(sensor_source_t *self);  /* optional: before a sleep that no
                                                           measurement is to end */

    void *impl;
};
```

This is the **substitution point for the simulator**: on hardware, `impl` is the SCD41 driver over I²C; on a PC it is CSV playback. The core sees the same `sensor_source_t` either way.

Two promises were added when the sensor manager arrived (phase 3c, `ports/port_sensor.h` has the full life cycle): `init()` may be called again at any time without `deinit()`, and starts the source over, which is how a failing or replugged sensor is recovered (ADR 0017); and `set_ambient()`, optional, hands a source conditions measured elsewhere — the SCD41 takes the BME68x's pressure for its CO2 compensation (ADR 0018). The battery brought two more, both optional (ADR 0052): `set_interval()`, from which the SCD41's driver chooses between its periodic measurement and single shots, and `look()`, its temperature and humidity in 50 ms between two of those. An empty cell brought `power_down()`, optional as well: the least the sensor can draw, from which only `init()` brings it back (ADR 0054).

### 5.4 The I²C bus — a second, lower substitution point

```c
/* ports/port_i2c.h */
typedef struct port_i2c_s port_i2c_t;
struct port_i2c_s {
    hal_status_t (*write)(port_i2c_t*, uint8_t addr, const uint8_t *d, size_t n, uint32_t to_ms);
    hal_status_t (*read )(port_i2c_t*, uint8_t addr, uint8_t *d, size_t n, uint32_t to_ms);
    hal_status_t (*write_read)(port_i2c_t*, uint8_t addr,
                               const uint8_t *w, size_t wn,
                               uint8_t *r, size_t rn, uint32_t to_ms);
    hal_status_t (*recover)(port_i2c_t*);   /* §17: I²C bus recovery */
    void *impl;
};
```

**Why two levels of abstraction.** They solve different problems:

| Level | What is substituted | What it lets you test |
|---|---|---|
| `sensor_source_t` | the whole sensor | business logic: thresholds, fault tolerance, UI, publishing |
| `port_i2c_t` | the bus | the drivers themselves: Sensirion CRC, BME68x commands, NACK/timeout handling |

Both modes are available on a PC: `--sensors replay` (fast, data from a file) and `--sensors fake-i2c` (the real drivers against device models on the fake bus: a register file, or a command-level model where the protocol needs one, as the SCD41's does — ADR 0015; the BME680's is a register map whose raw values invert the datasheet's compensation — ADR 0016). In fake-i2c mode the models measure a room played from the same scenario files (`platform/host/scenario_world.c`), so the two modes show the same scenario and a test holds them to it (ADR 0017). The second mode catches driver bugs without hardware.

The sketch above is the shape; the precise promises — what a zero-length transfer does, how `to_ms` is honoured, which error points at the device and which at the bus — are written in `ports/port_i2c.h` and checked by `tests/contract/port_i2c_contract.c` against both implementations (ADR 0011).

### 5.5 Display

```c
/* ports/port_display.h */
typedef enum { PIXFMT_GRAY4 = 0, PIXFMT_MONO1 } pixel_format_t;

typedef enum {
    REFRESH_FULL,      /* full refresh with inversion */
    REFRESH_PARTIAL,   /* partial, accumulates ghosting */
    REFRESH_FAST_MONO, /* fast black-and-white mode */
    REFRESH_CLEAR,     /* clear / panel recovery */
} refresh_mode_t;

typedef struct { uint16_t x, y, w, h; } rect_t;

typedef struct port_display_s port_display_t;
struct port_display_s {
    uint16_t       width;         /* 960 */
    uint16_t       height;        /* 540 */
    pixel_format_t format;        /* GRAY4 — 16 levels on the ED047TC1 */
    uint32_t       min_full_refresh_interval_ms;
    uint32_t       max_partial_refreshes_before_full;  /* burn-in protection */

    framebuffer_t *(*get_framebuffer)(port_display_t*);
    hal_status_t (*flush)(port_display_t*, const rect_t *area, refresh_mode_t mode);
    void (*assume_shown)(port_display_t*);   /* after a deep sleep: the glass holds what the
                                                framebuffer does (ADR 0051) */
    void *impl;
};
```

Note the split: `max_partial_refreshes_before_full` and `min_full_refresh_interval_ms` are **properties of the panel**, reported by the adapter to the core, while the policy that applies them (§9.1 of the requirements, plus LilyGO's warning about artifacts from prolonged partial refresh) lives in `core/app/update_policy.c` and is tested on a PC.

A 960×540 buffer at 4 bpp is **253 KB** — it fits in PSRAM on the ESP32-S3 (8 MB available), and is an ordinary `malloc` inside the adapter on a PC. The core never allocates: `get_framebuffer()` returns a buffer the platform has already provided.

### 5.6 Input, network, telemetry, storage, power

```c
/* ports/port_input.h */
typedef enum { INPUT_TOUCH_DOWN, INPUT_TOUCH_UP, INPUT_TOUCH_MOVE } input_kind_t;
typedef struct { input_kind_t kind; uint16_t x, y; uint8_t id; uint64_t ts_ms; } input_event_t;

typedef struct port_input_s port_input_t;
struct port_input_s {
    bool (*poll)(port_input_t*, input_event_t *out);  /* non-blocking */
    void *impl;
};

/* ports/port_net.h -- up() asks for the link and keeps asking; nothing waits */
typedef enum { NET_DOWN, NET_CONNECTING, NET_UP, NET_FAILED } net_state_t;
typedef struct { char ssid[33]; uint8_t ipv4[4]; } net_info_t;  /* address only while up */
typedef struct port_net_s port_net_t;
struct port_net_s {
    hal_status_t (*up)(port_net_t*);
    hal_status_t (*down)(port_net_t*);
    net_state_t  (*state)(const port_net_t*);
    int8_t       (*rssi_dbm)(const port_net_t*);
    void         (*info)(const port_net_t*, net_info_t *out);   /* phase 4d, ADR 0031 */
    void *impl;
};

/* ports/port_telemetry.h -- the full promises are in the header (ADR 0030) */
typedef struct port_telemetry_s port_telemetry_t;
struct port_telemetry_s {
    hal_status_t (*connect)(port_telemetry_t*, const telemetry_session_t *s);  /* last will */
    hal_status_t (*disconnect)(port_telemetry_t*);
    hal_status_t (*publish)(port_telemetry_t*, const char *topic,
                            const uint8_t *payload, size_t len,
                            uint8_t qos, bool retain);       /* copies; never waits */
    hal_status_t (*subscribe)(port_telemetry_t*, const char *filter, uint8_t qos);
    bool         (*is_connected)(const port_telemetry_t*);
    bool         (*settled)(const port_telemetry_t*);   /* nothing accepted is on its way */
    bool         (*poll)(port_telemetry_t*, telemetry_message_t *out);  /* non-blocking */
    void *impl;
};

/* ports/port_storage.h -- values that outlive the RAM (ADR 0051) */
typedef struct port_storage_s port_storage_t;
struct port_storage_s {
    hal_status_t (*kv_get)(port_storage_t*, const char *key, void *data, size_t size);  /* flash */
    hal_status_t (*kv_set)(port_storage_t*, const char *key, const void *data, size_t size);
    hal_status_t (*retained_get)(port_storage_t*, void *data, size_t size);        /* RTC memory */
    hal_status_t (*retained_set)(port_storage_t*, const void *data, size_t size);
    void *impl;
};

/* ports/port_power.h */
typedef struct port_power_s port_power_t;
struct port_power_s {
    power_source_t (*source)(const port_power_t*);
    hal_status_t   (*battery_mv)(port_power_t*, uint16_t *mv);
    void *impl;
};
```

**What is written little by little and for ever is a port of its own too** (phase 6, ADR 0062): the history of the readings, a megabyte of flash without a file system, written sixteen bytes at a time.

```c
/* ports/port_flash.h -- the full promises are in the header */
typedef struct port_flash_s port_flash_t;
struct port_flash_s {
    uint32_t sector_bytes;   /* what one erase() clears */
    uint32_t sector_count;   /* 0: there is no such area */
    hal_status_t (*read)(port_flash_t*, uint32_t offset, void *data, size_t size);
    hal_status_t (*write)(port_flash_t*, uint32_t offset, const void *data, size_t size);
    hal_status_t (*erase)(port_flash_t*, uint32_t sector);
    void *impl;
};
```

A partition is one implementation (`adp_flash.c`), memory that keeps a NOR flash's rules the other (`adp_flash_host.c`). A board whose partition table is older than the firmware has no such area, and runs without a history.

**The power port** (ADR 0043) has `source()` -- USB, the battery, or unknown on a board without a sense line -- and `battery_mv()`, the battery's node in millivolts, which the core turns into a percentage itself (`core/app/power_status.h`, ADR 0040's gauge); `power_source_t` lives in `core/domain/measurement.h`, beside the reading that carries it, and both are in the state message for Home Assistant (ADR 0054). The sleep is not a call of it: the core only says whether the device may sleep, and the composition does it, by the platform's own means (6.1, 7.3).

**Telemetry is polled, as input is** (phase 4b, ADR 0030). Every call returns at once: `publish()` copies the message into the adapter's queue -- `HAL_ERR_NOT_READY` without a session, `HAL_ERR_NO_MEM` when the queue is full -- and what arrives waits for `poll()`, the adapter waking the event loop as the touch adapter does. The sketch above once had no `poll()`, which would have meant a callback into the core from the MQTT client's task. Neither port reconnects or queues on the core's behalf: `core/reporting/reporter.c` decides when to connect, and starts each session with `online`, every discovery config and the state, so nothing published while offline is kept for later -- the card keeps the history (ADR 0024). What arrives is Home Assistant's birth. On a battery there is a session per report instead: the reporter brings the network up, says what is due, waits for `settled()`, says goodbye and takes the network down (ADR 0052). The network's state reaches the state message's `rssi` as it is; the screen's reading gets the link only held -- a session, no broker or no Wi-Fi once it has lasted a minute (`core/app/link_hold.h`, ADR 0031) -- so a link that flaps redraws nothing, and an outage longer than a minute redraws twice, its start and its end. The signal is in that reading too and asks for no redraw (ADR 0057).

**The board's network is a station with a task of its own** (phase 4e, ADR 0032): `platform/esp32_t5s3/adp_net.c` over ESP-IDF's Wi-Fi, its decisions -- a lost link sought at once, failed attempts after a backoff of 1 s doubling to 30 s, an attempt without an address given up at 30 s, refused credentials never given up -- in `adp_net_pure.c`, tested on the host. `up()` and `down()` record and wake the task; the driver is the task's alone. The network and its password are kept on the board (below); without them there is no port, and the driver is set up only if an access point is asked for. The radio starts only once the boot's first redraw is over, away from the switched rail's inrush and from any panel drive (`app_core.h`'s `first_redraw_over`).

**The board's MQTT client is esp-mqtt behind a task of its own** (phase 4g, ADR 0033): `platform/esp32_t5s3/adp_mqtt.c`. esp-mqtt's task holds its client's lock while it waits for the network, and every call into the client takes that lock, `esp_mqtt_client_enqueue()` included; so the event loop calls none of it. `publish()` and `subscribe()` copy into a ring in PSRAM, `connect()` and `disconnect()` record what is asked, and the adapter's task alone hands esp-mqtt the messages -- `enqueue()`, never `publish()` -- and makes, starts, stops and destroys a client per session, its reconnection off and its outbox bounded. Plain MQTT on the LAN, no TLS. The broker, its user and password are kept on the board too; the topics' prefix is the image's, the device id the station's MAC.

**The network and the broker are kept on the board, and in no image** (phase 6, ADR 0065): `platform/esp32_t5s3/net_settings.c`, two values through `port_storage`, each written whole. They are given at the console -- `wifi_set`, `mqtt_set`, the password asked for and not echoed -- and hold from the next start on. The console's task hands them to the event loop's, which writes (`apps/firmware_esp32/main/net_settings_writer.c`).

**Or they are given from a phone** (ADR 0066), on a page of the board's own access point, which the menu's "Network" opens. The core says that it is wanted, by `app_hooks_t::network_setup`, once the screen with the point's name and password is on the glass, and that it is over; how far it is comes with the other facts, a `network_facts_t`. On the board `setup_session.c` is behind both. `adp_net` starts the access point in the station's place, on its own task, and calls the composition's `serve` there, which starts and stops the web server (`setup_server.c`, over `esp_http_server`) and the names (`setup_names.c`, on lwIP's task). What a form brings back is read by `setup_request.c` and goes the console's way, and the board restarts. What decides anything in it has no ESP-IDF and is tested on the host. No port: the simulator has no phone, and plays the states (`apps/simulator/sim_network.c`).

**Files on a removable medium are a port of their own** (phase 3f, ADR 0024), not `port_storage`'s: the sensor recordings and the debug log are streams of rows on a microSD card that may be absent, pulled out or full, where `port_storage` holds small values written whole into NVS and RTC memory.

```c
/* ports/port_files.h -- the full promises are in the header */
typedef struct port_files_s port_files_t;
struct port_files_s {
    hal_status_t (*open_append)(port_files_t*, const char *path, port_file_t **out);
    hal_status_t (*append)(port_files_t*, port_file_t*, const void *data, size_t len);
    hal_status_t (*flush)(port_files_t*, port_file_t*);   /* fsync */
    hal_status_t (*close)(port_files_t*, port_file_t*);   /* always releases */
    hal_status_t (*list)(port_files_t*, const char *dir, port_files_visit_fn, void *ctx);
    hal_status_t (*remove)(port_files_t*, const char *path);
    void *impl;
};
```

No medium is `HAL_ERR_NOT_READY`, a full one `HAL_ERR_NO_MEM`. There is no `read`: nothing in the core reads a file back yet, and the contract reads back through its runner, independently of the implementation under test. FAT on the card (`adp_sd.c`) and a directory on the PC (`adp_files_dir.c`) are the two implementations.

**The card can be lent to a PC as a USB disk** (ADR 0036): the board's USB-C is the S3's own USB, whose one internal PHY serves USB-Serial-JTAG -- the console, the log, esptool -- or USB-OTG, never both. Asked for at the console (`usb_disk`) or by the button, the card's task closes the files, `adp_sd` lends the card's sectors, and `platform/esp32_t5s3/usb_disk.c` gives the PHY to TinyUSB's mass storage, which that task then runs; once the host ejects the disk, or is gone, the PHY goes back to USB-Serial-JTAG without a reset and the card is mounted again. No port: one implementation; to `port_files`' users the lent card is no card.

**The card itself has no port either** (ADR 0064). What a screen says of it comes with the composition's other facts (`app_hooks_t::facts`, a `card_facts_t`), and what somebody at the screen asks of it goes out by a hook, `app_hooks_t::card`, which does not wait: the facts say how far it is. On the board the card's task is behind both, in the simulator `apps/simulator/sim_card.c`.

**A firmware comes from the card or over the network** (ADR 0037, 0067), by the same code, `fw_update.c`, which is
given a source to read from. Over the network the reporter hears of an offer
(`core/reporting/firmware_offers.h`) and of Home Assistant's command, the menu's page "Firmware" has a button, and either calls
`app_hooks_t::firmware_install`. On the board that is `fw_fetch.c`: a task for as long as it takes, which checks the owner's signature
(`platform/esp32_t5s3/image_signature.c`), fetches the image over plain HTTP and restarts into it. No port: the
simulator plays its stages (`apps/simulator/sim_firmware.c`). What offers one is `scripts/offer_firmware.py`.

**Firmware updates have a modal screen** (ADR 0039). Whoever installs reports
stages and written bytes through a one-entry queue and waits for the pump to
acknowledge each display attempt -- for 15 s at most, and it goes on whether or not
the milestone was shown (ADR 0045). Only the pump renders or flushes. It starts
before the card, including for the boot's mount. `screen_controller` ignores
touch while the update is active, then lets an error return home by tap or
timeout. `core/ui/screen_firmware_update` renders the byte progress and stages;
its content refreshes are paced by update milestones rather than sensors.

**A firmware that hangs restarts** (ADR 0045). The board's event loop gives ESP-IDF's
task watchdog a sign of life at every pass (`hang_watch.c`); after 30 s without one the
board restarts, and an update that has not confirmed itself is rolled back.

**What a crash leaves reaches the card** (ADR 0063). ESP-IDF's panic handler, the watchdog's too,
writes every task's stack to the partition `coredump`. At the next mount the card's task copies that
to `crash/` and logs what it says; the event loop's task clears it, between two redraws. Without a
card it stays. No port: nothing on a PC writes such a dump, and what is decided about one is in
`crash_report.c`, without ESP-IDF.

---

## 6. The core: execution model

### 6.1 A run-to-completion state machine instead of FreeRTOS tasks

```c
/* core/app/app_core.h */
hal_status_t app_core_init(app_core_t *c, const app_core_deps_t *deps, const app_core_config_t *cfg);
uint64_t     app_core_step(app_core_t *c);           /* what is due; when to step again */
bool         app_core_take_input(app_core_t *c);     /* touch alone, for a loop that looks more often */
void         app_core_firmware_update(app_core_t *c, const firmware_update_progress_t *p);
app_sleep_t  app_core_prepare_sleep(app_core_t *c, uint64_t *wake_ms);  /* its state stored, and
                                                        until when -- or why not */
```

The core spawns no threads, never blocks and never sleeps. One step does everything that is due -- touch, the sensors, the reporter, the link the screen shows, a redraw -- and says when it wants to be called again (ADR 0047). An event that comes sooner, a touch or news from the network, is a reason to step now and carries nothing: what happened waits in its port, and a step too early changes nothing. The first sketch of this section had a typed event for each; neither loop ever needed to look at one.

Implementing the wait is the platform's job:

| Platform | Loop implementation |
|---|---|
| ESP32, USB power | a FreeRTOS task, `apps/firmware_esp32/main/event_loop.c`: a queue read with the time left to the deadline, 10 s at most (ADR 0045) |
| ESP32, battery | the same task; between two steps `apps/firmware_esp32/main/battery_rest.c` asks `app_core_prepare_sleep()` → deep sleep until the time it gives, and a boot, a lean one by the timer; light sleep while a sensor measures (ADR 0053); on an empty cell no time, and only USB goes on from there (ADR 0054) |
| Simulator, `--power battery` | the same, the chip's memory wiped and set up again on the virtual clock (7.3) |
| Simulator | headless, the virtual clock jumps to the deadline; in the window or with a real broker it follows real time through `--time-scale` |
| Tests | `while (t < end) { t = app_core_step(&core); }` — a full day in a second (`tests/scenario/`) |

The same business logic code runs in all four.

### 6.2 Dependency injection

```c
/* core/app/app_core.h */
typedef struct {
    const port_clock_t *clock;
    port_display_t     *display;
    port_input_t       *input;       /* may be NULL */
    const time_zone_t  *zone;
    sensor_manager_t   *sensors;     /* set up: its sources and priorities are the composition's */
    power_status_t     *power;       /* set up over port_power, or NULL */
    reporter_t         *reporter;    /* set up over port_net and port_telemetry, or NULL */
    history_t          *history;     /* set up over port_flash, or NULL: no graphs */
    uint8_t            *glass_pixels;    /* a second frame, in whichever memory has the room */
    size_t              glass_pixels_size;
    port_storage_t     *storage;     /* keeps the look, and the state through a deep sleep; or NULL */
    persisted_state_t  *sleep_room;  /* where that state is put together; NULL: never put to sleep */
    app_observer_t      observer;    /* told what happened: the log's words are the composition's */
    app_hooks_t         hooks;       /* what the composition does within a step */
} app_core_deps_t;
```

The core is handed modules where only the composition can set them up -- the sensors' ids and priorities, the topics and the device's name, the battery's table -- and ports for the rest. It logs nothing itself: `app_observer_t` tells of each redraw, tap, message, change of link and of what the supply asks, and `apps/firmware_esp32/main/loop_log.c` writes the board's lines, `apps/simulator/sim_log.c` the simulator's.

Both compositions have the same shape: build the adapters, set up those modules, fill the struct, start the core, wait between its steps. In outline, the firmware's:

```c
/* apps/firmware_esp32/main/main.c */
void app_main(void) {
    board_t *b = &s_board;
    start_log(b);
    start_display_and_bus(b);   /* the display first: it raises the sensors' rail */
    b->net = start_network(b);
    compose_sensors(b);
    b->reporter = start_telemetry(b);
    start_battery(b);
    start_loop(b);              /* app_core_init(), then the task that steps it */
    start_card(b);
    start_console(b);
}
```

The simulator's `compose()` does the same over the scenario files, a window or PNG frames, a simulated network and the loopback broker, and its `run()` is the wait loop.

The difference between firmware and simulator lives entirely in **their composition**: `apps/<name>/`, and nothing in `core/`.

### 6.3 Sensor manager and fault tolerance

`core/sensing/sensor_manager.c` implements §4.3 of the requirements declaratively. The priorities are data, and they are the composition's, not the core's — the core holds no source ids and no sensor names:

```c
/* apps/firmware_esp32/main/main.c, and the same in apps/simulator/main.c */
static const uint8_t prefer_bme68x[] = {BME68X_SOURCE_ID, SCD4X_SOURCE_ID};
sensor_manager_set_priority(&mgr, QUANTITY_TEMPERATURE, prefer_bme68x, 2u); /* SCD41 on failure */
sensor_manager_set_priority(&mgr, QUANTITY_HUMIDITY,    prefer_bme68x, 2u);
sensor_manager_set_priority(&mgr, QUANTITY_PRESSURE,    only_bme68x,   1u);
sensor_manager_set_priority(&mgr, QUANTITY_CO2,         only_scd4x,    1u); /* SCD41 only */
```

The logic: drive each source through `init()`, `start()`, `ready_in_ms()` and `read()` on its own schedule; for each quantity take, among the sources its priority names, the best status — `VAL_OK`, then `VAL_STALE`, `VAL_WARMUP`, `VAL_ERROR`, `VAL_UNAVAILABLE` — and of equals the one named first; record `source_id`. A failing source's fields become `VAL_ERROR` at once, a fallback takes over where there is one, and three failures in a row start the source over with `init()` after a doubling backoff. A source may be slow, as BSEC's is with a reading every 300 s: its reading stays good for two of its intervals, and between two of them a quantity moves with the readings of the source its priority names next -- the BME680's level, the SCD41's movement (ADR 0049). The poll never waits and returns its next deadline, which `app_core` combines with `update_policy`'s. The §15.1 requirement that "the device must not hang when a single sensor fails" is a unit test instead of a field trial involving a desoldered sensor (`tests/unit/test_sensor_manager.c`). ADR 0017 has the details and the reasoning.

---

## 7. The simulator

### 7.1 Replaying data from files

**Scenario format (CSV with a header — human-readable and editable in a spreadsheet):**

```csv
# scenarios/co2_spike_meeting.csv
# t_offset_s — offset from the start of the scenario; playback loops after the last row
t_offset_s,temperature_c,humidity_rh,pressure_hpa,co2_ppm,gas_res_ohm,status
0,22.1,44.0,1013.2,620,180000,ok
60,22.2,44.3,1013.1,680,179500,ok
120,22.6,46.8,1013.0,940,175000,ok
180,23.1,49.2,1012.9,1380,168000,ok
240,23.4,50.1,1012.8,1720,164000,ok
300,23.5,50.4,1012.8,2050,162000,ok
360,23.2,48.0,1012.9,1400,170000,ok
420,22.8,45.5,1013.0,850,176000,ok
480,22.4,44.2,1013.1,640,179000,ok
```

Playback engine rules:

- **Looping** — after the last row, time resets to the start; an eight-minute scenario runs indefinitely, portraying a "meeting then ventilation" cycle.
- **Interpolation** between rows (linear, disableable by flag) — a full day can be described in twenty rows rather than 1440.
- **The `status` column** drives faults: `ok`, `error`, `stale`, `warmup`, `unavailable`, `nan`, `out_of_range`. A row with `co2_ppm=0,status=error` exercises the §15.1 requirement.
- **A missing column** means `VAL_UNAVAILABLE`, modelling a sensor that is not installed.
- **Optional columns** (phase 3f, ADR 0024), for what the device records: `utc`, the row's wall time, empty before the clock is set; `<field>_status`, a field's own status where it differs from the row's, so a row can carry a warming gas reading beside a valid temperature -- interpolation then works field by field; `<field>_acc`, the source's accuracy verdict (ADR 0021). A file without them plays exactly as before.
- **Recordings from the device**: the board writes each sensor source's rows to its microSD card in this format (`data/<day>_scd4x.csv`, `data/<day>_bme68x.csv`, ADR 0024), and `simulator --recording <file>` replays one as the source that recorded it, with its id and priority, so a real day replays through the same merge; `--record <dir>` writes the same files from the simulator, and `--card-script "600:out;1200:in"` does to that card what a person or a full disk would (ADR 0064). Recording over MQTT, planned here for phase 4 at first, is not needed for that any more.

Multiple files are supported: `--scenario-co2 a.csv --scenario-env b.csv`. The sources run independently, with their own intervals and their own loop points, which is closer to reality than a single combined file.

### 7.2 The simulator window

Built: the display area on the left, with the e-paper emulation. The panels around it are a plan: sensors, time, supply and network are set on the command line, and the log goes to the terminal.

```
┌──────────────────────────────────────────────┬─────────────────────────┐
│                                              │ SENSORS                 │
│                                              │  CO₂   [====|===] 1380  │
│         Pixel-for-pixel display area         │  Temp  [===|====] 23.1  │
│                 960 × 540                    │  RH    [==|=====] 49.2  │
│           (zoom 1x / 0.5x / 2x)              │  ☐ override manual      │
│            16 levels of grey                 │                         │
│           e-paper emulation:                 │ FAULTS                  │
│            · refresh latency                 │  [x] SCD41 NACK         │
│            · flash on full refresh           │  [ ] I²C timeout        │
│            · ghosting from partial refresh   │  [ ] Wi-Fi drop         │
│                                              │  [ ] Broker down        │
│                                              │  [ ] Low battery 8%     │
│                                              │                         │
├──────────────────────────────────────────────┤ TIME                    │
│ [▶] [⏸] [⏭]  ×1 ×10 ×60 ×3600   t=04:12:30   │  virtual clock          │
├──────────────────────────────────────────────┤ POWER                   │
│ LOG                                          │  ● awake  ○ deep sleep  │
│ 04:12:28 sensor scd41 -> 1380 ppm            │  wake in: 118 s         │
│ 04:12:29 policy: Δco2=440 > 50 -> refresh    │  [Force cold boot]      │
│ 04:12:30 display: PARTIAL 0,0 960x540 (82ms) │  battery: 74 %          │
│ 04:12:30 mqtt: homeair/t5s3/state (retain)   │                         │
└──────────────────────────────────────────────┴─────────────────────────┘
```

What emulating e-paper physics in the window gives you:

- **Refresh latency**, as measured on the panel (ADR 0008, 0035): full ≈ 1.8 s, most of it the flashing clear; partial ≈ 0.24 s plus 1.8 ms per row touched — by rows, not by area. It makes it immediately obvious when a redraw strategy leaves the UI feeling sluggish.
- **Ghosting accumulation** across partial refreshes, with a forced full refresh after N of them, reproduces LilyGO's warning about artifacts and irreversible panel damage from prolonged partial refreshing.
- **A 16-level grey palette** shows at once when a design is unreadable at 4 bpp — before the enclosure is ordered.
- **Highlighting the flushed region** on each update reveals when a supposedly "partial" update is in fact redrawing the entire screen.

Touch: a mouse click becomes `INPUT_TOUCH_DOWN`/`UP` in panel coordinates, one finger where the GT911 reports two.

### 7.3 Emulating deep sleep

With `--power battery:<mv>`, or while `--power profile:<file>` says that USB is out, the simulator is the battery's device: whenever `app_core_prepare_sleep()` allows it, it (ADR 0051, 0052):

1. fills with rubbish whatever the chip has in its RAM: the core, the sensor manager, the drivers, the framebuffers and the display driver's idea of the glass;
2. advances the virtual clock to the wake;
3. sets everything up again, as a boot does; the core finds the retained block.

What goes on without the chip stays: the clock, the device models or the scenario files, the picture on the glass, the storage. This catches, on a PC, the most expensive class of battery-mode bugs: the old picture's ink on the screen after a sleep, a sensor's warm-up starting over at every wake, thresholds compared against nothing. `tests/scenario/test_deep_sleep.c` holds a day of it, over the real drivers, to the same day without a sleep, bit for bit.

### 7.4 Headless mode for CI

`--headless --frames out/` writes frames to PNG instead of opening an SDL window. The same binary serves scenario tests and golden comparisons. SDL becomes an optional dependency (`-DSIM_GUI=OFF`), so CI does not need graphics.

### 7.5 A real broker, and Home Assistant

`--broker mqtt://<host>[:<port>]` (phase 4c, ADR 0030's amendment) puts the reporter in front of a real MQTT broker through `platform/host/adp_telemetry_mqtt.c`, over libmosquitto -- an optional dependency like SDL, built only when it is found -- and the simulator appears in that broker's Home Assistant as a device of its own: its id is `simulator` unless `--device-id` says otherwise, and never the board's form (`hac-<MAC>`, `core/reporting/topics.h`). `--mqtt-user` names the user; the password comes from `HAC_MQTT_PASSWORD`, never from the command line. A real broker, its keepalive and Home Assistant live in real time, so the loop then follows real time headless too, at a `--time-scale` of 1 to 60. The simulated network stays under the client, and `--net-script` silences its session as Wi-Fi going would. The run ends without a DISCONNECT, so the broker publishes the will and Home Assistant shows the device unavailable, as when the board loses its power.

---

## 8. Build system

### 8.1 A single source list

```cmake
# cmake/sources_core.cmake
set(HAC_CORE_SOURCES
    ${HAC_ROOT}/core/domain/measurement.c
    ${HAC_ROOT}/core/domain/air_quality.c
    ${HAC_ROOT}/core/domain/civil_time.c
    ${HAC_ROOT}/core/app/app_core.c
    ${HAC_ROOT}/core/app/update_policy.c
    ${HAC_ROOT}/core/frame/framebuffer.c
    ${HAC_ROOT}/core/sensing/sensor_manager.c
    # ...
)
set(HAC_CORE_INCLUDES ${HAC_ROOT}/core ${HAC_ROOT}/ports)
```

Host build:

```cmake
# CMakeLists.txt (root)
cmake_minimum_required(VERSION 3.20)
project(home_air_monitor C CXX)
set(HAC_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
include(cmake/sources_core.cmake)
include(cmake/warnings.cmake)

add_library(hac_core STATIC ${HAC_CORE_SOURCES})
target_include_directories(hac_core PUBLIC ${HAC_CORE_INCLUDES})
hac_apply_warnings(hac_core)      # -Wall -Wextra -Werror -Wconversion

add_subdirectory(drivers)
add_subdirectory(platform/host)
add_subdirectory(apps/simulator)
enable_testing()
add_subdirectory(tests)
```

The ESP-IDF build uses **the same file**:

```cmake
# apps/firmware_esp32/components/hac_core/CMakeLists.txt
set(HAC_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../../..)
include(${HAC_ROOT}/cmake/sources_core.cmake)
idf_component_register(SRCS ${HAC_CORE_SOURCES}
                       INCLUDE_DIRS ${HAC_CORE_INCLUDES})
```

Adding a file to the core automatically reaches both builds. This eliminates the classic dual-build failure mode where something compiles on a PC but not on the device.

### 8.2 Presets

```jsonc
// CMakePresets.json
{
  "configurePresets": [
    { "name": "host-debug",   "binaryDir": "build/host-debug",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Debug", "SIM_GUI": "ON" } },
    { "name": "host-asan",    "inherits": "host-debug",
      "cacheVariables": { "HAC_SANITIZERS": "address,undefined" } },
    { "name": "ci-headless",  "inherits": "host-debug",
      "cacheVariables": { "SIM_GUI": "OFF" } }
  ]
}
```

```bash
cmake --preset host-debug && cmake --build build/host-debug
./build/host-debug/apps/simulator/simulator \
    --scenario-co2 scenarios/co2_spike_meeting.csv \
    --scenario-env scenarios/normal_day.csv \
    --time-scale 60 --broker mqtt://localhost:1883
```

Firmware: `cd apps/firmware_esp32 && idf.py build`, then flashed as `CLAUDE.md` says.

---

## 9. Testing

### 9.1 Levels

| Level | Where | What it verifies | Speed |
|---|---|---|---|
| Unit | host | CO₂/IAQ thresholds, JSON and HA Discovery generation, source merging, `view_model`, config parsers | ms |
| Golden UI | host | a rendered screen compared against a reference PNG | ms |
| Contract | host + on-target | that every implementation of a port behaves identically | ms / s |
| Scenario | host | a day of operation in seconds: the sequence of refreshes, publishes and sleeps | s |
| Fuzz | host | the scenario CSV parser | minutes |
| On-target smoke | hardware | I²C, panel timing, current draw, Wi-Fi | minutes |

### 9.2 Contract tests — the mechanism that makes portability real

One test suite, parameterized by the implementation under test:

```c
/* tests/contract/port_storage_contract.c, in outline */
check(r, "kv_get() of a key never set is HAL_ERR_NOT_FOUND", ...);
check(r, "kv_get() gives what kv_set() last set", ...);
check(r, "a value of another size is none: HAL_ERR_NOT_FOUND", ...);
/* NVS takes no longer a key, so nothing else may either */
check(r, "a key too long, empty or of other characters is HAL_ERR_INVALID_ARG", ...);
```

The same file runs:
- on a PC against `adp_storage_host.c`, as an ordinary CTest;
- on the device against `adp_storage.c`, over NVS and RTC memory, in the on-target test app (`apps/firmware_esp32/test_app/`, built with `idf.py -T hac_platform build` — ADR 0009).

This is what makes "it works in the simulator" mean "it will work on hardware". Without contract tests, abstractions inevitably diverge at the edges — NVS key length limits, behaviour on a full partition, I²C error codes.

The suites that exist run that way: `port_clock` and `port_log` at every boot, `port_i2c` and `port_sensor` in the test app, `port_files` against a directory on the host and against the board's microSD card in the test app (ADR 0024), and `port_input` against the GT911 driver over its model, the simulator's scripted taps and its window's mouse on the host and against the real controller in the test app (ADR 0025), and `port_net` and `port_telemetry` against the simulated network and the loopback client of the broker model on the host, and `port_telemetry` against libmosquitto and a private mosquitto broker on the host and in CI (ADR 0030 and its amendment), and `port_net` against the board's Wi-Fi station in the test app when the board has a network to join (ADR 0032), and `port_telemetry` against esp-mqtt and the owner's broker in the test app when the board has one, its network taken away and given back by the station (ADR 0033), and `port_power` against the simulator's supply on the host and the board's in the test app (ADR 0043), and `port_storage` against a file on the host and against NVS and RTC memory in the test app (ADR 0051), and `port_flash` against memory on the host and against a partition that nothing uses in the test app (ADR 0062). Beside them the test app has what no port says and the host cannot: the button, the SCD41 asleep, and the board's access point, after which the station has to come back (ADR 0066). Where a runner cannot provoke a condition -- filling a real card takes hours -- the suite says the check was not exercised rather than passing it.

### 9.3 Scenario tests

```c
TEST(scenario, battery_mode_wifi_budget) {
    sim_env_t env = sim_env_make(.scenario = "scenarios/normal_day.csv",
                                 .power    = POWER_BATTERY,
                                 .duration_h = 24);
    sim_run(&env);
    /* §11.2: in battery mode, publish no more than once per 60 s */
    ASSERT_LE(env.stats.publish_count, 24 * 60);
    /* §9.1: a full refresh no more than once every 10 minutes */
    ASSERT_LE(env.stats.full_refresh_count, 24 * 6);
    /* §15.1: a sensor failure does not stop the cycle */
    ASSERT_GT(env.stats.wake_count, 0);
    ASSERT_EQ(env.stats.watchdog_resets, 0);
}
```

A test like this verifies in one second what would otherwise take a day of observation on the device. The sketch is the battery's. `tests/scenario/test_day.c` has the days on USB: a quiet one, an afternoon of meetings, a sensor that keeps failing, a night without Wi-Fi -- each held to bounds, not to exact counts, which the simulator's CLI tests hold. `test_deep_sleep.c` has a day of deep sleeps, held to the same day awake (7.3), and `test_battery_day.c` days on a battery: what is measured, looked at, drawn and reported in still air and in a lively room, without Wi-Fi, with USB in and out, down to an empty cell -- and what each costs by the energy model (ADR 0052).

### 9.4 CI

```yaml
# .github/workflows/checks.yml, in outline
jobs:
  static:    scripts/check_sources.sh     # SPDX headers, 2.1's include lists, pin
                                          # literals -- and the checks' own tests
  format:    clang-format --dry-run --Werror
  build:     cmake --preset ci-headless && ctest --output-on-failure
                                          # libmosquitto and mosquitto installed: the
                                          # contract and the simulator on a real broker;
                                          # golden frames are among the tests
  asan:      cmake --preset host-asan   && ctest
  firmware:  idf.py build                 # in ESP-IDF 5.5's container
```

The firmware built there has no BSEC, whose archive is not in the repository (ADR 0020): `idf.py build` on the development machine stays the check for it, and for the test app, the slideshow and the bench images.

ASan and UBSan on a PC catch classes of bug — a framebuffer overrun, a use-after-free in the event queue — that on an ESP32 surface as rare hangs and take days to track down.

---

## 10. Order of work

The difference from §16 of the requirements: a substantial amount of work happens before any hardware exists, and the UI is finished entirely on a PC.

| Phase | Content | Result |
|---|---|---|
| **0. Skeleton** | repository, CMake dual build, CI, `hal_status`, `port_clock`, domain types, first unit tests | `ctest` green; the core compiles for both host and S3 |
| **1. Simulator** | CSV replay, 960×540 SDL window, `framebuffer` + `gfx` + fonts, Home/Status/Error screens, `update_policy` | The full UI and threshold logic finished **without hardware** |
| **2. Board bring-up** | `board_config.h` for the specific revision, `adp_i2c`, `adp_display` (EPDiy/ED047TC1), `adp_clock`, `adp_log` | The same UI seen on the PC appears on the panel. The core is unchanged |
| **3. Sensors** | BME68x and SCD4x drivers over `port_i2c`, wrapped as `sensor_source_t`, plus a fake-i2c model for the PC | Real measurements; drivers covered by tests on a PC |
| **4. Telemetry** | `mqtt_payload`, `ha_discovery` (pure functions, tested), MQTT for both platforms: `adp_telemetry_mqtt` (host, libmosquitto), `adp_mqtt` (board, esp-mqtt) | The simulator appears in Home Assistant as a device, before the hardware is ready |
| **5. Power** | `power_policy`, `persisted_state_t`, `adp_power`, cold-boot emulation in the simulator | The battery duty cycle is debugged in accelerated time, then measured on hardware |
| **6. Reliability and UX** | touch menu, error screens, NVS config, OTA, watchdog, on-device contract tests | A prototype meeting §14 |
| **7. Matter** | `platform/esp32_t5s3/adp_telemetry_matter.c` as a second reporter | The core and UI are untouched |

Note that phases 1 and 2 can proceed in parallel with two people: one builds the UI and logic on a PC, the other brings up the board. Their meeting point is the `port_display` interface.

---

## 11. Porting to a new platform

Checklist:

1. Create `platform/<name>/` and implement the ports of `ports/`: the clock, the log and the display; touch, the network with telemetry, files and power where the platform has them -- `app_core_deps_t` (6.2) says what may be left out; and either `i2c` or ready-made `sensor_source_t` instances.
2. Run `tests/contract/` against the new adapters. Until those pass, the platform is not ready.
3. Create `apps/<name>/main.c` — composition and the wait loop, nothing more.
4. Add a `board_config.h` with the pinout and panel parameters.
5. The core, drivers, UI and reporters are **not touched**.

The work for a new platform is on the order of 1500–2500 lines of adapters. By comparison, under the layout in §7.1 of the requirements, porting would mean rewriting almost everything.

Realistic reuse candidates: the ESP32-C6 (Thread/Matter), a different e-paper board (a different resolution touches only `board_config.h`), a Raspberry Pi Zero with an HDMI panel, or a headless aggregation agent collecting from several devices.

---

## 12. Architectural risks and limitations

| Risk | How it shows up | Mitigation |
|---|---|---|
| **Simulator ≠ hardware** | green on a PC, but I²C timeouts, insufficient RAM or panel timing issues on the device | Contract tests on the device; an on-target smoke suite in each phase's acceptance criteria; the rule that the simulator verifies logic, not timing and not power |
| **Leaky abstractions** | BSEC requires an opaque state blob; e-paper has panel-specific waveform modes | The port passes state as an opaque buffer; `refresh_mode_t` is the minimal common subset; panel specifics stay in the adapter, which reports only numeric constraints to the core |
| **Over-abstraction** | a port for everything, forty vtables, nobody can follow the control flow | The rule: a port is created when there are **two** real implementations (hardware plus simulator). Otherwise it is just a function |
| **BSEC unavailable for the host architecture** | IAQ cannot be computed on a PC | Narrower than feared: BSEC 2.6.1.0 ships an x86-64 Linux library, so with the archive the BSEC source and its tests build on such a host (`HAC_BSEC`, ADR 0020) -- never in CI, which has no archive. No `iaq_engine` interface: there is one real implementation. The simulator replays IAQ from the CSV; without BSEC the firmware shows raw gas resistance, as §17.2 of the requirements suggests |
| **vtable overhead** | an indirect call instead of a direct one | Negligible at a measurement rate of 0.03–0.2 Hz. In hot paths (`gfx` primitives) the calls are direct; the port is only crossed at `flush` |
| **Drift between the two builds** | a file added to only one of them | The shared `sources_core.cmake`; the firmware build runs in CI on every PR |
| **The card in the device's way** | an SD write that takes a quarter second stalls the event loop; logging waits on the card; a pulled card or a power cut corrupts what was being written | One task owns the card; the event loop only copies events into its queue, the log's hook only into a ring in PSRAM. A recording file is never reopened, so a write cut short stays its last line, which the parser forgives; flushes every few seconds bound what a power cut costs (ADR 0024) |

---

## 13. Summary

The original requirements already contain the right central idea — decoupling through a normalized measurement structure. The architecture proposed here carries it through to its conclusion: **ESP-IDF, EPDiy, NVS, esp-mqtt and the sensors themselves become replaceable parts rather than the frame of the project.**

Three decisions determine everything else:

1. **The clock, display, sensors, network, storage and power are ports.** The core does not know where it is running.
2. **The core is a single-threaded state machine of the form "event → actions plus next wake time".** Waiting is implemented by the platform: deep sleep on the device, accelerated virtual time in the simulator, instantaneous jumps in tests.
3. **There are two substitution points for sensor data** — `sensor_source_t` (scenario files, for exercising business logic) and `port_i2c_t` (a register-level model, for exercising the drivers themselves).

The practical effect: the UI, e-paper refresh thresholds, fault tolerance, the battery duty cycle and the Home Assistant integration are all developed and debugged on a PC, leaving for the hardware only what genuinely requires hardware — I²C timing, panel waveforms and current measurement.
