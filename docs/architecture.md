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
6. The directories of `core/` depend in one direction, with `ports/` among them: `domain`, `text`, `frame`, `ports`, `ui`, `sensing`, `recording`, `reporting`, `app`. Each includes its own headers and those of the directories before it, never of one after it (ADR 0046). A new directory gets its place in that order first.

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

```
home-air-monitor/
├── CMakeLists.txt                  # root: host build (core + drivers + sim + tests)
├── CMakePresets.json               # host-debug, host-asan, host-release, ci
├── cmake/
│   ├── sources_core.cmake          # THE source list for the core, shared by host and IDF
│   ├── sources_drivers.cmake       # the same for drivers/, vendored code listed apart
│   ├── sources_contract.cmake      # the shared contract bodies of tests/contract/
│   ├── image_gen.cmake             # PNG -> C at build time, shared by host and IDF
│   ├── credentials_idf.cmake       # the Wi-Fi credentials overlay, layered and checked (ADR 0032)
│   └── warnings.cmake              # -Wall -Wextra -Werror -Wconversion ...
│
├── ports/                          # ★ HEADERS ONLY. The platform contract.
│   ├── hal_status.h
│   ├── port_clock.h
│   ├── port_log.h
│   ├── port_sync.h                 # critical sections / mutex
│   ├── port_i2c.h
│   ├── port_display.h
│   ├── port_input.h
│   ├── port_net.h                  # the link: state, signal, name and address (ADR 0030, 0031)
│   ├── port_telemetry.h
│   ├── port_storage.h
│   ├── port_files.h                # append-only files on a medium that may not be there (ADR 0024)
│   ├── port_power.h                # the power source and the battery's millivolts (ADR 0043)
│   └── port_sensor.h               # sensor_source_t — abstraction ABOVE the drivers
│
├── core/                           # ★ ALL BUSINESS LOGIC. Platform independent.
│   ├── domain/
│   │   ├── measurement.h/.c        # quantity_t, the one list of quantities (ADR 0048); a measurement
│   │   │                           #   of each, its status and age; air_reading_t
│   │   ├── air_quality.h/.c        # IAQ's bands (ADR 0021); the CO₂ bands are still in view_model.h
│   │   ├── civil_time.h/.c         # date and local time without time.h, the zone a rule (ADR 0023)
│   │   └── device_state.h/.c       # state that must survive deep sleep
│   ├── frame/
│   │   └── framebuffer.h/.c        # platform-neutral buffer (4bpp gray / 1bpp), port_display's too
│   ├── sensing/
│   │   └── sensor_manager.h/.c     # polling, source priority, fault tolerance
│   ├── app/
│   │   ├── app_core.h/.c           # the loop without the waiting: a step, and when the next is (ADR 0047)
│   │   ├── redraw_hold.h/.c        # ... whether a partial redraw waits for a sensor (ADR 0043)
│   │   ├── screen_controller.h/.c  # which screen; port_input's consumer (ADR 0025)
│   │   ├── diagnostics_facts.h/.c  # what the diagnostics screen is handed, from the modules
│   │   │                           #   that know it (ADR 0046)
│   │   ├── battery_gauge.h/.c      # millivolts to the status bar's percentage, an estimate (ADR 0040)
│   │   ├── power_status.h/.c       # port_power into the reading's power fields (ADR 0043)
│   │   ├── link_hold.h/.c          # the link the status bar shows, once held a minute (ADR 0031)
│   │   ├── tap.h/.c                # what counts as a tap
│   │   ├── update_policy.h/.c      # display refresh thresholds (publishing's: reporting/, ADR 0030)
│   │   └── power_policy.h/.c       # duty cycle: usb_mode / battery_mode
│   ├── ui/
│   │   ├── image.h                 # read-only picture, the source of gfx_blit_image()
│   │   ├── gfx.h/.c                # primitives: line, rect, blit, glyph
│   │   ├── fonts/                  # generated bitmap fonts (.c)
│   │   ├── view_model.h/.c         # air_reading_t → what actually gets drawn
│   │   ├── screen_home.c
│   │   ├── diagnostics_view.h/.c   # the diagnostics screen's view model (ADR 0025)
│   │   ├── screen_diagnostics.c    # sources, touch and RTC, readings, network, clock,
│   │   │                           #   battery, recorder; a tap away (ADR 0041)
│   │   ├── screen_firmware_update.h/.c  # modal progress, stages and byte counts (ADR 0039)
│   │   ├── screen_status.c
│   │   ├── screen_error.c
│   │   └── screen_graphs.c
│   ├── reporting/                  # what goes over MQTT and when; phases 4a, 4b (ADR 0029, 0030)
│   │   ├── reporter.h/.c           # the state machine between port_net and port_telemetry
│   │   ├── publish_policy.h/.c     # when the state goes out: status, deltas, heartbeat
│   │   ├── report_limits.h         # the heartbeat, the deltas, the session's timings
│   │   ├── topics.h/.c             # topics from the prefix and device id; QoS and retain
│   │   ├── json_writer.h/.c        # JSON into the caller's buffer, refused whole if it does not fit
│   │   ├── mqtt_payload.h/.c       # the air, the signal, the uptime → the state message, null and a
│   │   │                           #   status when not OK
│   │   └── ha_discovery.h/.c       # Home Assistant discovery, one config per entity
│   ├── recording/                  # sensor recordings and the debug log's files (ADR 0024)
│   │   ├── record_format.h/.c      # a source's sample → one row of the scenario format (§7.1)
│   │   ├── record_files.h/.c       # file names by local day, the bound, oldest day first
│   │   ├── recorder.h/.c           # the watch over the sensor manager; rows to files
│   │   ├── log_file.h/.c           # log lines to log/<day>.log with their UTC time
│   │   └── record_limits.h         # the flush interval and the caps, estimates
│   ├── text/
│   │   └── text_append.h/.c        # text without stdio: integers, fixed point -- recordings, MQTT
│   └── config/
│       ├── app_config.h/.c         # defaults + overrides from storage
│       └── config_parse.c
│
├── drivers/                        # ★ Drivers over port_i2c — they build on a PC too
│   ├── bme68x/
│   │   ├── vendor/                 # Bosch BME68x Sensor API, unmodified (ADR 0016)
│   │   ├── bme68x_hal.c            # Bosch's bus and delay callbacks over port_i2c + port_clock
│   │   ├── bme68x_common.c         # bring-up and log lines both sources share
│   │   ├── bme68x_limits.h         # datasheet values, estimates, choices
│   │   ├── bme68x_source.c         # the BME68x as a sensor_source_t: T, RH, p, raw gas
│   │   ├── bme68x_bsec_source.c    # ... measured as Bosch's BSEC2 asks, with IAQ; only with
│   │   │                           #   the library, which is never in the repository (ADR 0020)
│   │   ├── bme68x_bsec_limits.h    # its numbers: period, instance size, estimates
│   │   └── bme68x_bsec_status.c    # BSEC's accuracy -> value_status_t, pure, built always
│   ├── scd4x/
│   │   ├── vendor/                 # Sensirion embedded-i2c-scd4x, unmodified (ADR 0015)
│   │   ├── scd4x_hal.c             # Sensirion's HAL over port_i2c + port_clock
│   │   ├── scd4x_limits.h          # datasheet values, estimates, choices
│   │   └── scd4x_source.c          # the SCD4x as a sensor_source_t (ADR 0014)
│   ├── pcf8563/
│   │   └── pcf8563.h/.c            # the RTC over port_i2c: UTC, BCD, the VL bit; no port (ADR 0023)
│   ├── gt911/                      # the touch controller (ADR 0025)
│   │   ├── gt911.h/.c              # over port_i2c: find, name, read, sleep, wake;
│   │   │                           #   the vendor's configuration read, never written
│   │   ├── gt911_touch.h/.c        # snapshots to DOWN/MOVE/UP; its frame to the panel's
│   │   └── gt911_input.h/.c        # port_input over it -- the host runs it on a model
│   ├── epd_ed047tc1/
│   └── bq27220/
│
├── platform/
│   ├── esp32_t5s3/
│   │   ├── board_config.h          # pinout, revision, I²C addresses, panel resolution
│   │   ├── adp_clock.c
│   │   ├── adp_i2c.c               # ESP-IDF i2c_master + recovery
│   │   ├── adp_display.c           # EPDiy / LilyGo-EPD47 backend, PSRAM buffer
│   │   ├── epd_white_path.c        # ... the partial refresh's mode through white, built from
│   │   │                           #   EPDiy's GL16 and WHITE_TO_GL16, tested on the host (ADR 0035)
│   │   ├── adp_input.c             # GT911's interrupt and task → event queue (ADR 0025)
│   │   ├── adp_net.c               # the Wi-Fi station behind port_net: a task, the driver (ADR 0032)
│   │   ├── adp_net_pure.c          # ... its decisions -- backoff, timeouts -- tested on the host
│   │   ├── adp_net_limits.h        # ... and every number they run on
│   │   ├── adp_mqtt.c              # esp-mqtt behind port_telemetry: a task, the only caller (ADR 0033)
│   │   ├── adp_mqtt_pure.c         # ... its decisions -- the queues, the session -- tested on the host
│   │   ├── adp_mqtt_limits.h       # ... and every number they run on
│   │   ├── adp_storage.c           # NVS + LittleFS
│   │   ├── adp_power.c             # port_power: G1 on IO10, the cell's divider (ADR 0043);
│   │   │                           #   deep sleep and RTC memory to come (phase 5e)
│   │   ├── adp_log.c               # ESP_LOG
│   │   ├── adp_sd.c                # the microSD card: SD over SPI + FATFS behind port_files (ADR 0024);
│   │   │                           #   lent, its sectors alone, for the USB disk
│   │   ├── usb_disk.c              # the card as a USB disk: the PHY from USB-Serial-JTAG to
│   │   │                           #   TinyUSB's mass storage and back (ADR 0036)
│   │   ├── usb_disk_pure.c         # ... when the host is done, and the button: tested on the host
│   │   ├── tinyusb/tusb_config.h   # ... TinyUSB's configuration: one mass-storage interface
│   │   ├── board_button.c          # the user button on IO21
│   │   ├── board_battery.c         # the battery's divider on GPIO14, and its table (ADR 0040)
│   │   ├── board_power.c           # PWR_EN without EPDiy: the sensors' rail (null display, test app)
│   │   ├── board_rtc_int.c         # the RTC's INT on IO9: each falling edge stamped in an interrupt
│   │   ├── board_markers.c         # four bench marker lines for a Power Profiler (ADR 0042)
│   │   └── board_gpio_isr.c        # ESP-IDF's shared GPIO ISR service, installed once
│   │                               # (no adp_sensors.c: the wrappers are in drivers/, ADR 0014)
│   │
│   ├── host/
│   │   ├── adp_clock_virtual.c     # virtual clock with time acceleration
│   │   ├── adp_i2c_fake.c          # a bus of I²C device models (for drivers)
│   │   ├── i2c_models/             # register file; SCD41 command-level model (ADR 0015);
│   │   │                           #   BME680 register-level model (ADR 0016);
│   │   │                           #   GT911, 16-bit registers and INT (ADR 0025);
│   │   │                           #   a PCF8563 that keeps time (ADR 0023, amended)
│   │   ├── scenario_world.c        # the room the models measure, from the scenario CSVs (ADR 0017)
│   │   ├── adp_display_sdl.c       # 960×540 window at 1:1 + e-paper emulation
│   │   ├── adp_display_png.c       # headless: dump frames to PNG (for CI)
│   │   ├── adp_files_dir.c         # port_files over a directory: --record, the contract
│   │   ├── host_args.c             # numbers on a command line, taken whole or refused
│   │   ├── adp_input_sdl.c         # mouse/keyboard → touch events
│   │   ├── adp_input_script.c      # --taps: scripted touches for headless runs
│   │   ├── adp_net_sim.c           # a link --net-script cuts and restores (ADR 0030)
│   │   ├── adp_telemetry_loopback.c  # an MQTT broker in memory and port_telemetry as its
│   │   │                           #   client: retained, wildcards, wills (ADR 0030)
│   │   ├── adp_telemetry_mqtt.c    # libmosquitto → a real broker: --broker, a client per
│   │   │                           #   session, built only when found (ADR 0030, amended)
│   │   ├── adp_storage_fs.c        # KV in a JSON file, log in CSV
│   │   ├── adp_power_sim.c         # --power usb|battery:<mv> (ADR 0043); deep sleep
│   │   │                           #   emulated as a core restart to come (phase 5d)
│   │   ├── adp_sensors_replay.c    # ★ sensor data replayed from files
│   │   ├── replay/
│   │   │   ├── replay_source.c     # parser and playback loop
│   │   │   └── fault_inject.c      # fault injection
│   │   └── sim_gui/                # C++17: control panel, sliders, timeline
│   │
│   └── posix_headless/             # optional: build for Raspberry Pi / Linux device
│
├── apps/
│   ├── firmware_esp32/             # ESP-IDF project
│   │   ├── CMakeLists.txt
│   │   ├── sdkconfig.defaults
│   │   ├── sdkconfig.calibration*  # overlays for the panel calibration image (ADR 0008)
│   │   ├── sdkconfig.credentials.example  # Wi-Fi's: copied to the gitignored
│   │   │                           #   sdkconfig.credentials, layered last (ADR 0032)
│   │   ├── partitions.csv
│   │   ├── main/
│   │   │   ├── CMakeLists.txt
│   │   │   ├── main.c              # composition: adapters → app_core
│   │   │   ├── event_loop.c        # the FreeRTOS task that steps the core and waits
│   │   │   ├── hang_watch.c        # ... and the watchdog that restarts it when it hangs (ADR 0045)
│   │   │   ├── loop_log.c          # ... and what it says in the log: the core's observer (ADR 0047)
│   │   │   ├── screen_facts.c      # touch and RTC in the diagnostics screen's words, pure
│   │   │   ├── boot_report.c       # the boot's log lines: reset, memory, contracts, stack
│   │   │   ├── boot_clock.c        # the RTC at boot: read into the system time, CLKOUT off
│   │   │   ├── epd_test_pattern.c  # the bring-up pattern (CONFIG_HAC_EPD_TEST_PATTERN)
│   │   │   ├── card_writer.c       # the task that owns the card: recordings, log, mount (ADR 0024)
│   │   │   ├── wall_clock.c        # the RTC at boot and time_set: read, judged, written (ADR 0023)
│   │   │   ├── rtc_sync.c          # the RTC against SNTP by its alarm's tick, set to a second's
│   │   │   │                       #   start, its drift: the event loop's steps (ADR 0023, amended)
│   │   │   ├── net_time.c          # SNTP: the answer on lwIP's task, the rest on the event loop
│   │   │   ├── log_tee.c           # everything ESP_LOG prints, also into a ring for the card
│   │   │   ├── fw_update.c         # firmware from the card: the other OTA slot, rollback (ADR 0037)
│   │   │   ├── fw_image.c          # ... the image's header and the verdict, pure: no version check
│   │   │   ├── power_probe.c       # the bench image's program: every state, marked (ADR 0042)
│   │   │   ├── power_probe_plan.c  # ... its steps and a boot's decision, pure
│   │   │   └── console.c           # the serial console's commands
│   │   ├── components/             # thin wrappers over core/ drivers/ platform/
│   │   │   ├── hac_core/CMakeLists.txt
│   │   │   ├── hac_contract/CMakeLists.txt  # the shared contract bodies
│   │   │   ├── hac_drivers/CMakeLists.txt
│   │   │   └── hac_platform/
│   │   │       ├── CMakeLists.txt
│   │   │       └── test/CMakeLists.txt     # registers tests/contract/esp32/ for -T
│   │   └── test_app/               # on-target Unity app: idf.py -T <component> (ADR 0009)
│   │
│   ├── simulator/
│   │   ├── CMakeLists.txt
│   │   ├── main.c                  # composition and the wait loop
│   │   ├── sim_args.c              # the command line
│   │   ├── sim_sensors.c           # replay or the real drivers over device models
│   │   ├── sim_telemetry.c         # the simulated network; a broker model or a real one
│   │   ├── sim_panel.c             # the window or PNG frames, and the touches
│   │   └── sim_log.c               # what a run prints: the core's observer
│   │
│   ├── slideshow/                  # test app: a picture a minute (ADR 0012)
│   │   ├── slideshow.h/.c          # schedule + rendering, shared by both compositions
│   │   ├── images/                 # panel-ready PNGs (the synthetic test set)
│   │   ├── host/main.c             # composition: simulator window or PNG frames
│   │   └── esp32/                  # ESP-IDF project linking ../../firmware_esp32/components
│   │
│   ├── photo_frame/                # the slideshow with private photographs (ADR 0012)
│   │   ├── images/                 # gitignored: the photographs never enter the repository
│   │   ├── host/CMakeLists.txt     # slideshow's main.c, these pictures, no caption
│   │   └── esp32/                  # ESP-IDF project, slideshow's main component
│   │
│   └── tools/
│       ├── scenario_gen/           # scenario file generator
│       ├── font_gen/
│       └── image_gen/              # photo -> panel-ready PNG -> C (ADR 0012)
│
├── tests/
│   ├── unit/                       # pure functions: thresholds, JSON, parsers, view_model;
│   │                               #   the firmware's event loop, card task, update,
│   │                               #   watchdog and log hook on a fake FreeRTOS (ADR 0044)
│   ├── contract/                   # ★ tests run against ANY implementation of a port
│   ├── scenario/                   # days pushed through the core in seconds, held to bounds (ADR 0047)
│   ├── golden/                     # reference PNGs of each screen
│   └── fuzz/                       # libFuzzer: config and sensor frame parsers
│
├── scenarios/                      # ★ data for the simulator
│   ├── normal_day.csv
│   ├── co2_spike_meeting.csv
│   ├── sensor_scd41_fault.csv
│   ├── battery_drain.csv
│   └── wifi_flapping.csv
│
└── docs/
    ├── architecture.md             # this document
    ├── porting_guide.md
    └── adr/                        # Architecture Decision Records
```

Two points deserve emphasis:

- `apps/firmware_esp32/components/hac_core/CMakeLists.txt` contains **no copy of the source list** — it includes the same `cmake/sources_core.cmake`. One list of files feeds both builds, so they cannot drift apart.
- The simulator is not "a second firmware" but an application that performs composition, exactly like the firmware. `apps/simulator/main.c` is roughly the same length as `apps/firmware_esp32/main/main.c`.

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
    power_source_t    power_source;   /* USB, the battery, or unknown (ADR 0043) */

    link_status_t link;        /* held a minute (ADR 0031) */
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
/* core/domain/device_state.h — lives in RTC slow memory on the ESP32 */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint32_t boot_count;
    uint64_t last_display_update_ms;
    uint64_t last_publish_ms;
    air_sample_t last_published;      /* for the "changed by N" thresholds */
    uint8_t  bsec_state[BSEC_STATE_MAX];   /* 180 bytes in BSEC 2.6.1.0 (ADR 0020) */
    uint16_t bsec_state_len;
    uint32_t crc32;
} persisted_state_t;
```

The core receives this block at start-up and hands it back before sleeping, through `port_storage`. Where it physically lives — RTC memory, NVS or a file — is the adapter's decision.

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

The core **never** calls `esp_timer_get_time()`, `xTaskGetTickCount()` or `time()`. Consequences:

- the test "there must be exactly N publishes over six hours" runs in milliseconds;
- the simulator supports `--time-scale 3600`, replaying a full day in 24 seconds;
- no flaky tests caused by wall-clock timing.

`wall_ms()` is UTC. On the board it is ESP-IDF's system time, set at boot from the PCF8563 when
the chip says its time is valid, at the console by `time_set`, and since phase 4f by SNTP once
Wi-Fi is up -- each answer, an hour apart, also measuring the RTC by its alarm's tick on INT,
stamped in an interrupt, and writing it to the start of a second, in steps the event loop takes
(`apps/firmware_esp32/main/net_time.c`, `rtc_sync.c`, ADR 0023's amendment); until then it is 0. The core turns it into local time itself (`core/domain/civil_time.h`), with a zone rule
the composition passes in -- the footer's "updated HH:MM" (ADR 0023).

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
    hal_status_t (*suspend)(sensor_source_t *self);            /* before deep sleep   */
    void         (*deinit)(sensor_source_t *self);
    hal_status_t (*set_ambient)(sensor_source_t *self,         /* optional: NULL      */
                                const sensor_ambient_t *ambient);

    void *impl;
};
```

This is the **substitution point for the simulator**: on hardware, `impl` is the SCD41 driver over I²C; on a PC it is CSV playback. The core sees the same `sensor_source_t` either way.

Two promises were added when the sensor manager arrived (phase 3c, `ports/port_sensor.h` has the full life cycle): `init()` may be called again at any time without `deinit()`, and starts the source over, which is how a failing or replugged sensor is recovered (ADR 0017); and `set_ambient()`, optional, hands a source conditions measured elsewhere — the SCD41 takes the BME68x's pressure for its CO2 compensation (ADR 0018).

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
    hal_status_t (*power)(port_display_t*, bool on);
    void *impl;
};
```

Note the split: `max_partial_refreshes_before_full` and `min_full_refresh_interval_ms` are **properties of the panel**, reported by the adapter to the core, while the policy that applies them (§9.1 of the requirements, plus LilyGO's warning about artifacts from prolonged partial refresh) lives in `core/app/update_policy.c` and is tested on a PC.

A 960×540 buffer at 4 bpp is **253 KB** — it fits in PSRAM on the ESP32-S3 (8 MB available), and is an ordinary `malloc` inside the adapter on a PC. The core never allocates: `get_framebuffer()` returns a buffer the platform has already provided.

### 5.6 Input, network, telemetry, storage, power

```c
/* ports/port_input.h */
typedef enum { INPUT_TOUCH_DOWN, INPUT_TOUCH_UP, INPUT_TOUCH_MOVE, INPUT_BUTTON } input_kind_t;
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
    bool         (*poll)(port_telemetry_t*, telemetry_message_t *out);  /* non-blocking */
    void *impl;
};

/* ports/port_storage.h */
typedef struct port_storage_s port_storage_t;
struct port_storage_s {
    hal_status_t (*kv_get)(port_storage_t*, const char *k, void *buf, size_t *len);
    hal_status_t (*kv_set)(port_storage_t*, const char *k, const void *buf, size_t len);
    hal_status_t (*kv_erase)(port_storage_t*, const char *k);
    hal_status_t (*retained_get)(port_storage_t*, void *buf, size_t *len);  /* RTC memory */
    hal_status_t (*retained_set)(port_storage_t*, const void *buf, size_t len);
    hal_status_t (*log_append)(port_storage_t*, const void *rec, size_t len);
    void *impl;
};

/* ports/port_power.h */
typedef enum { POWER_USB, POWER_BATTERY, POWER_CHARGING } power_source_t;
typedef struct port_power_s port_power_t;
struct port_power_s {
    power_source_t (*source)(const port_power_t*);
    hal_status_t   (*battery)(const port_power_t*, uint16_t *mv, uint8_t *percent);
    void           (*deep_sleep_ms)(port_power_t*, uint32_t ms);  /* DOES NOT RETURN */
    hal_status_t   (*light_sleep_ms)(port_power_t*, uint32_t ms);
    void *impl;
};
```

**Phase 5a has two of these calls** (ADR 0043): `source()` -- USB, the battery, or unknown on a board without a sense line -- and `battery_mv()`, the battery's node in millivolts, which the core turns into a percentage itself (`core/app/power_status.h`, ADR 0040's gauge); `power_source_t` lives in `core/domain/measurement.h`, beside the reading that carries it. The sleeps come with the battery mode (`docs/phase-5-plan.md`, 5e).

`deep_sleep_ms` is marked as non-returning, which forces the logic to be written correctly: anything that must be preserved is saved before the call. The simulator behaves identically — it destroys the core object and recreates it from the retained block.

**Telemetry is polled, as input is** (phase 4b, ADR 0030). Every call returns at once: `publish()` copies the message into the adapter's queue -- `HAL_ERR_NOT_READY` without a session, `HAL_ERR_NO_MEM` when the queue is full -- and what arrives waits for `poll()`, the adapter waking the event loop as the touch adapter does. The sketch above once had no `poll()`, which would have meant a callback into the core from the MQTT client's task. Neither port reconnects or queues on the core's behalf: `core/reporting/reporter.c` decides when to connect, and starts each session with `online`, every discovery config and the state, so nothing published while offline is kept for later -- the card keeps the history (ADR 0024). The network's state reaches the state message's `rssi` as it is; the screen's reading gets the link only held -- `online`, `no broker` or `no Wi-Fi` once it has lasted a minute (`core/app/link_hold.h`, ADR 0031) -- so a link that flaps redraws nothing, and an outage longer than a minute redraws twice, its start and its end.

**The board's network is a station with a task of its own** (phase 4e, ADR 0032): `platform/esp32_t5s3/adp_net.c` over ESP-IDF's Wi-Fi, its decisions -- a lost link sought at once, failed attempts after a backoff of 1 s doubling to 30 s, an attempt without an address given up at 30 s, refused credentials never given up -- in `adp_net_pure.c`, tested on the host. `up()` and `down()` record and wake the task; the driver is the task's alone. The network and its password come from a gitignored overlay, `sdkconfig.credentials`, and never reach NVS; without them the firmware sets no station up and links no Wi-Fi. The radio starts only once the boot's first redraw is over, away from the switched rail's inrush and from any panel drive (`app_core.h`'s `first_redraw_over`).

**The board's MQTT client is esp-mqtt behind a task of its own** (phase 4g, ADR 0033): `platform/esp32_t5s3/adp_mqtt.c`. esp-mqtt's task holds its client's lock while it waits for the network, and every call into the client takes that lock, `esp_mqtt_client_enqueue()` included; so the event loop calls none of it. `publish()` and `subscribe()` copy into a ring in PSRAM, `connect()` and `disconnect()` record what is asked, and the adapter's task alone hands esp-mqtt the messages -- `enqueue()`, never `publish()` -- and makes, starts, stops and destroys a client per session, its reconnection off and its outbox bounded. Plain MQTT on the LAN, no TLS. The broker, its user, password and the topics' prefix come from the same overlay as the network's; the device id from the station's MAC.

**Files on a removable medium are a port of their own** (phase 3f, ADR 0024), not `port_storage`'s `log_append`: the sensor recordings and the debug log are streams of rows on a microSD card that may be absent, pulled out or full, where `port_storage` holds small values written whole into NVS and RTC memory.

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

**Firmware updates have a modal screen** (ADR 0039). The card's updater reports
stages and written bytes through a one-entry queue and waits for the pump to
acknowledge each display attempt -- for 15 s at most, and it goes on whether or not
the milestone was shown (ADR 0045). Only the pump renders or flushes. It starts
before the card, including for the boot's mount. `screen_controller` ignores
touch while the update is active, then lets an error return home by tap or
timeout. `core/ui/screen_firmware_update` renders the byte progress and stages;
its content refreshes are paced by update milestones rather than sensors.

**A firmware that hangs restarts** (ADR 0045). The board's event loop gives ESP-IDF's
task watchdog a sign of life at every pass (`hang_watch.c`); after 30 s without one the
board restarts, and an update from the card that has not confirmed itself is rolled back.

---

## 6. The core: execution model

### 6.1 A run-to-completion state machine instead of FreeRTOS tasks

```c
/* core/app/app_core.h */
hal_status_t app_core_init(app_core_t *c, const app_core_deps_t *deps, const app_core_config_t *cfg);
uint64_t     app_core_step(app_core_t *c);           /* what is due; when to step again */
bool         app_core_take_input(app_core_t *c);     /* touch alone, for a loop that looks more often */
void         app_core_firmware_update(app_core_t *c, const firmware_update_progress_t *p);
void         app_core_prepare_sleep(app_core_t *c);  /* serialize state: phase 5d */
```

The core spawns no threads, never blocks and never sleeps. One step does everything that is due -- touch, the sensors, the reporter, the link the screen shows, a redraw -- and says when it wants to be called again (ADR 0047). An event that comes sooner, a touch or news from the network, is a reason to step now and carries nothing: what happened waits in its port, and a step too early changes nothing. The first sketch of this section had a typed event for each; neither loop ever needed to look at one.

Implementing the wait is the platform's job:

| Platform | Loop implementation |
|---|---|
| ESP32, USB power | a FreeRTOS task, `apps/firmware_esp32/main/event_loop.c`: a queue read with the time left to the deadline, 10 s at most (ADR 0045) |
| ESP32, battery (phase 5e) | `app_core_prepare_sleep()` → `esp_deep_sleep(next_deadline - now)` |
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
    uint8_t            *glass_pixels;    /* a second frame, in whichever memory has the room */
    size_t              glass_pixels_size;
    app_observer_t      observer;    /* told what happened: the log's words are the composition's */
    app_hooks_t         hooks;       /* what the composition does within a step */
} app_core_deps_t;
```

The core is handed modules where only the composition can set them up -- the sensors' ids and priorities, the topics and the device's name, the battery's table -- and ports for the rest. It logs nothing itself: `app_observer_t` tells of each redraw, tap, message and change of link, and `apps/firmware_esp32/main/loop_log.c` writes the board's lines, `apps/simulator/sim_log.c` the simulator's.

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

The logic: drive each source through `init()`, `start()`, `ready_in_ms()` and `read()` on its own schedule; for each quantity take, among the sources its priority names, the best status — `VAL_OK`, then `VAL_STALE`, `VAL_WARMUP`, `VAL_ERROR`, `VAL_UNAVAILABLE` — and of equals the one named first; record `source_id`. A failing source's fields become `VAL_ERROR` at once, a fallback takes over where there is one, and three failures in a row start the source over with `init()` after a doubling backoff. The poll never waits and returns its next deadline, which `app_core` combines with `update_policy`'s. The §15.1 requirement that "the device must not hang when a single sensor fails" is a unit test instead of a field trial involving a desoldered sensor (`tests/unit/test_sensor_manager.c`). ADR 0017 has the details and the reasoning.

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
- **Recordings from the device**: the board writes each sensor source's rows to its microSD card in this format (`data/<day>_scd4x.csv`, `data/<day>_bme68x.csv`, ADR 0024), and `simulator --recording <file>` replays one as the source that recorded it, with its id and priority, so a real day replays through the same merge; `--record <dir>` writes the same files from the simulator. Recording over MQTT, planned here for phase 4 at first, is not needed for that any more.
- **Alternative sources**: JSONL, and generators (`--generator sine:co2:400:2000:900s`).

Multiple files are supported: `--scenario-co2 a.csv --scenario-env b.csv`. The sources run independently, with their own intervals and their own loop points, which is closer to reality than a single combined file.

### 7.2 The simulator window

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

- **Refresh latency**, measured on the panel in phase 2c (ADR 0008): full ≈ 3.3–3.7 s, most of it the flashing clear -- since ADR 0035 the vendor's shorter clear and a draw from white, ≈ 1.8–1.9 s by estimate until the board times it; partial ≈ 0.24 s plus 1.8 ms per row touched — by rows, not by area. It makes it immediately obvious when a redraw strategy leaves the UI feeling sluggish.
- **Ghosting accumulation** across partial refreshes, with a forced full refresh after N of them, reproduces LilyGO's warning about artifacts and irreversible panel damage from prolonged partial refreshing.
- **A 16-level grey palette** shows at once when a design is unreadable at 4 bpp — before the enclosure is ordered.
- **Highlighting the flushed region** on each update reveals when a supposedly "partial" update is in fact redrawing the entire screen.

Touch: a mouse click becomes `INPUT_TOUCH_DOWN`/`UP` in panel coordinates, with two-point support (Shift+click) to match the GT911.

### 7.3 Emulating deep sleep

Via the `Force cold boot` button, and automatically whenever the core calls `deep_sleep_ms()`, the simulator:

1. captures the retained block,
2. destroys the core object,
3. advances the virtual clock by the sleep duration,
4. recreates the core and hands back the retained block.

This catches, on a PC, the most expensive class of battery-mode bugs: garbage on the screen after sleep, a `boot_count` that never increments, BSEC state lost so IAQ restarts from zero, thresholds compared against an empty `last_published`.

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

Firmware: `cd apps/firmware_esp32 && idf.py build flash monitor`.

---

## 9. Testing

### 9.1 Levels

| Level | Where | What it verifies | Speed |
|---|---|---|---|
| Unit | host | CO₂/IAQ thresholds, JSON and HA Discovery generation, source merging, `view_model`, config parsers | ms |
| Golden UI | host | a rendered screen compared against a reference PNG | ms |
| Contract | host + on-target | that every implementation of a port behaves identically | ms / s |
| Scenario | host | a day of operation in seconds: the sequence of refreshes, publishes and sleeps | s |
| Fuzz | host | the scenario CSV parser, MQTT commands, config read from NVS | minutes |
| On-target smoke | hardware | I²C, panel timing, current draw, Wi-Fi | minutes |

### 9.2 Contract tests — the mechanism that makes portability real

One test suite, parameterized by the implementation under test:

```c
/* tests/contract/test_storage_contract.c */
void run_storage_contract(port_storage_t *s) {
    uint8_t buf[64]; size_t len = sizeof buf;
    TEST_ASSERT_EQUAL(HAL_ERR_NOT_FOUND, s->kv_get(s, "absent", buf, &len));
    TEST_ASSERT_EQUAL(HAL_OK, s->kv_set(s, "k", "v", 2));
    len = sizeof buf;
    TEST_ASSERT_EQUAL(HAL_OK, s->kv_get(s, "k", buf, &len));
    TEST_ASSERT_EQUAL(2, len);
    /* a key longer than the NVS limit (15 chars) must behave the same everywhere */
    TEST_ASSERT_EQUAL(HAL_ERR_INVALID_ARG, s->kv_set(s, LONG_KEY_16, "v", 2));
}
```

The same file runs:
- on a PC against `adp_storage_fs`, as an ordinary CTest;
- on the device against `adp_storage_nvs`, in the on-target test app (`apps/firmware_esp32/test_app/`, built with `idf.py -T hac_platform build` — ADR 0009).

This is what makes "it works in the simulator" mean "it will work on hardware". Without contract tests, abstractions inevitably diverge at the edges — NVS key length limits, behaviour on a full partition, I²C error codes.

The suites that exist run that way: `port_clock` and `port_log` at every boot, `port_i2c` and `port_sensor` in the test app, `port_files` against a directory on the host and against the board's microSD card in the test app (ADR 0024), and `port_input` against the GT911 driver over its model, the simulator's scripted taps and its window's mouse on the host and against the real controller in the test app (ADR 0025), and `port_net` and `port_telemetry` against the simulated network and the loopback client of the broker model on the host, and `port_telemetry` against libmosquitto and a private mosquitto broker on the host and in CI (ADR 0030 and its amendment), and `port_net` against the board's Wi-Fi station in the test app when the image has a network to join (ADR 0032), and `port_telemetry` against esp-mqtt and the owner's broker in the test app when the image has one, its network taken away and given back by the station (ADR 0033). Where a runner cannot provoke a condition -- filling a real card takes hours -- the suite says the check was not exercised rather than passing it.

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

A test like this verifies in one second what would otherwise take a day of observation on the device. The sketch is the battery's, phase 5d's. `tests/scenario/test_day.c` has the days on USB: a quiet one, an afternoon of meetings, a sensor that keeps failing, a night without Wi-Fi -- each held to bounds, not to exact counts, which the simulator's CLI tests hold.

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

The firmware built there has neither BSEC, whose archive is not in the repository (ADR 0020), nor a network: `idf.py build` on the development machine stays the check for those, and for the test app, the slideshow and the bench images.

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

Checklist (`docs/porting_guide.md`):

1. Create `platform/<name>/` and implement the ports: `clock`, `log`, `sync`, `display`, `input`, `net`, `telemetry`, `storage`, `power`, plus either `i2c` or ready-made `sensor_source_t` instances.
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
