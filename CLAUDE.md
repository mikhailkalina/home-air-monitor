# Home Air Monitor

Firmware for a home air quality monitor (CO₂, temperature, humidity, pressure, VOC/IAQ)
built on the LILYGO T5 4.7" e-Paper S3 (ESP32-S3-WROOM-1-N16R8, ED047TC1 panel,
960×540 landscape, 16 grey levels).

The codebase follows ports and adapters: the business logic builds both for the ESP32 and
natively for a PC, where the peripherals are replaced by a simulator.

## Key documents

@docs/requirements.md
@docs/architecture.md
@docs/hardware/board_notes.md

`docs/architecture.md` is the source of truth for repository layout, layering and port
interfaces. Consult it before creating new files or introducing new abstractions.

`docs/hardware/board_notes.md` is the source of truth for anything physical: board
revision, framebuffer orientation, GRAY4 packing, pin assignments, memory budget. Facts
recorded there are settled — use them rather than deciding again. Decisions with lasting
consequences live in `docs/adr/`; check the existing ones before re-opening a question.

`docs/hardware/board_log.md` has the runs on the board, an entry for each question or change. It is
not loaded with this file: `grep -n '^## '` lists its entries; read the one of whatever you are about
to change. A new run goes at the end of its entry, and what it settles into `board_notes.md`.

## Environment

Development happens in WSL (Ubuntu). ESP-IDF 5.5 lives at `~/esp/esp-idf` and must be
activated per shell with `. $HOME/esp/esp-idf/export.sh` before `idf.py` is on PATH.

USB passthrough to WSL does not work here, so `scripts/board.sh` runs Espressif's tools on
Windows' Python. Flash the board, reset it, collect its log and use its console yourself:

```bash
scripts/board.sh flash <build dir>       # what its flash_args names; also C:\hac-flash's folders
printf '%s\n' 'expect --timeout 40 console ready' 'send fw' 'expect --timeout 5 FW running' |
    scripts/board.sh monitor --log fw    # resets first; out/board/<UTC>_fw.log; 110: not seen in time
echo 'sleep 30' | scripts/board.sh monitor --no-reset --log look    # the run goes on
bash scripts/tests/test_board.sh         # the script itself, without the board; only in WSL
```

A run may be under way on the board: look with `--no-reset` before a reset or a flash, and ask
before ending one. Exit code 3 means that another program has the port, as a rule my terminal,
YAT: ask me to close it. Mine are the USB cable, the button, the battery and what is seen on the
glass: say what to do and what would mean success. Never run `idf.py monitor` — it does not exit
on its own.

## Layering rules (a violation is a build failure)

- `core/` includes **only** `ports/*.h` and a subset of libc (`stdint`, `stdbool`, `stddef`,
  `string`, `math`). Forbidden: `stdio.h`, `time.h`, `malloc`/`free`, `esp_*`, `freertos/*`, `SDL*`.
  `scripts/check_sources.sh` holds `core/`, `ports/` and `drivers/` to allow-lists of headers
  (`docs/architecture.md` 2.1): what is not listed is refused.
- The directories of `core/` depend one way, `ports/` among them: `domain`, `text`, `frame`,
  `ports`, `config`, `history`, `ui`, `sensing`, `recording`, `reporting`, `app`; each includes only
  itself and the ones before it (ADR 0046, `HAC_CORE_ORDER` in the same script). A new one gets its place first.
- `ports/` is headers only — no `.c` files, no dependencies.
- `platform/<name>/` implements the ports and contains no business logic.
- `drivers/` depend only on `ports/*.h` (bus, clock, log, `port_input.h`, and `port_sensor.h`
  with the `core/domain/measurement.h` types it brings), so they build on a PC. A driver's
  `sensor_source_t` wrapper lives beside it in `drivers/`, not in `platform/` (ADR 0014), and
  so does the GT911's `port_input` implementation (ADR 0025).
  First-party code there may not include `esp_*`, `freertos/`, `driver/`, `SDL` or `stdio`.
  Vendored code under `drivers/*/vendor/` is exempt.
- `apps/<name>/main.c` is the only place where dependencies are wired together.
- The core never reads time from the system: only `port_clock->now_ms()`. This is what makes it testable.
- No panel-specific or platform-specific constant may appear in `core/`. Panel limits reach
  the core as values reported by `port_display`, never as literals.
- No pin number appears outside `platform/*/board_config.h`, as a `GPIO_NUM_<n>` macro or
  as a bare literal. `scripts/check_sources.sh` enforces this.
- Create a new port only when there are **two** real implementations (hardware plus simulator).
  Otherwise write a plain function.

If a task appears to require changing `core/` in order to make a platform work, stop and say
so rather than working around it. That is a sign the port abstraction is wrong, and it is
worth more than the task.

## Code rules

What a review of all the code found on 2026-12-22, as rules, so that new code does not bring it
back. Each names the code to take as its example and what holds it. Where that is review, nothing
else will catch it: go through this list before proposing a commit.

- **A composition only composes.** `apps/<name>/main.c` builds the adapters, sets up the modules
  and waits. What is due, shown, published or counted is decided in `core/`, in the one loop that
  the board, the simulator and the tests share (`core/app/app_core.c`, ADR 0047); a platform's own
  decisions sit beside its adapter in a file without ESP-IDF. *Example:* `adp_net.c` drives the
  Wi-Fi, `adp_net_pure.c` decides when to try again. *Held by* the host's tests, which cannot
  reach a decision left in `main.c`.
- **What a module needs from a later layer is handed to it**, as facts, a function or an observer.
  *Example:* `core/app/diagnostics_facts.h`; `app_observer_t`, which keeps the log's words out of
  the core. *Held by* `scripts/check_sources.sh`.
- **One fact has one place**: a list, a limit, an enum's words, the life of a file. Look for it
  with `git grep` before writing it; the second copy is the moment to share it. *Example:*
  `quantity_t`, which whatever treats all quantities alike loops over (ADR 0048);
  `hal_status_name()`, beside its enum; `record_writer.c`, under both the recordings and the log.
  *Held by* review; the quantities' lists also by `_Static_assert` and tests.
- **Nothing without a caller.** No port member, parameter, enumerator or macro for a later phase:
  the phase that needs it adds it. A change that leaves something unused removes it. *Held by*
  review; the compiler sees only what is `static`.
- **A function does one thing**, in steps with names. Half of them are ten lines or less; past
  sixty, look for the second thing. An enum where a `bool` argument would choose the behaviour, a
  table where calls differ only in their arguments. *Example:* `fw_update.c`, from `open_image()`
  to `boot_from_it()`; `redraw_kind_t` in `update_policy.c`; `COMMANDS` in `console.c`. *Held by*
  review.
- **Outcomes are told apart**: done, nothing to do, not yet, refused, failed. The caller acts on
  each, and an attempt is not a success. *Example:* `app_redraw_result_t` (ADR 0044);
  `HAL_ERR_NOT_READY` beside `HAL_ERR_IO`. *Held by* a test that brings each one about.
- **Every wait ends, and the core never waits.** A wait for a task, a device or a peer has a
  timeout, and an answer that comes after it is not taken for the next one's. Retries back off, and
  start over only after what they retried has worked for a while. *Example:*
  `card_writer_request()`; `session_worked_ms` in `reporter.h`. *Held by* the watchdog, which
  restarts a board whose loop stands still for 30 s (ADR 0045), and by tests.
- **Every decision has a test on the host, the glue's too**: the firmware's tasks and queues run
  there over `tests/support/fake_rtos/`. A bug's fix starts with the test that fails without it,
  and a test nobody has seen fail proves nothing: break the code once and look. *Example:*
  `tests/unit/test_event_loop.c`, `tests/unit/test_net_time.c`. *Held by* review.
- **A comment says what holds now** and the code cannot say: why, what is promised to the caller,
  where a number comes from. How it came to be belongs to the ADR and `docs/history.md`. Whoever
  changes a fact looks with `git grep` for what else states it. *Held by* review.
- **What measures the board is not the product**: it lives in `apps/firmware_esp32/main/bench/`,
  behind a Kconfig symbol that is off by default.
- **A refactoring changes nothing, and shows it**: the golden frames, `mqtt_messages_dump` and a
  headless simulator run (`--telemetry stdout`) give the same bytes before and after. A change of
  behaviour found on the way is named in the commit message.

## Commands

```bash
# Static checks (no compiler needed — fastest signal, run this first)
./scripts/check_sources.sh
bash scripts/tests/test_include_check.sh
bash scripts/tests/test_pin_literal_check.sh

# Native build and tests
cmake --preset host-debug && cmake --build build/host-debug
ctest --test-dir build/host-debug --output-on-failure

# Build with sanitizers
cmake --preset host-asan && cmake --build build/host-asan && ctest --test-dir build/host-asan

# With Bosch's BSEC2 (ADR 0020): needs the archive in the gitignored third_party/bsec/
cmake --preset host-bsec && cmake --build build/host-bsec && ctest --test-dir build/host-bsec
HAC_TEST_VERBOSE=1 ./build/host-bsec/tests/test_bme68x_bsec_source   # what BSEC did

# Run the simulator (--sensors fake-i2c: the real drivers over device models; the wall
# clock starts at the PC's time, or --wall-time 2026-10-25T00:58:00Z, or --no-wall-time)
./build/host-debug/apps/simulator/simulator \
    --scenario-co2 scenarios/co2_spike_meeting.csv \
    --scenario-env scenarios/normal_day.csv --time-scale 60

# On a battery (ADR 0051, 0052): deep sleeps between the measurements, the chip's memory wiped
# and set up again on the virtual clock; what each day did and costs in the summary. A supply
# that changes: --power profile:scenarios/battery_drain.csv. With --telemetry loopback, a session
# per report
./build/host-debug/apps/simulator/simulator --headless --duration 7200 \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv \
    --power battery:3900                     # with --sensors fake-i2c: the real drivers

# Record what the sources report, as the board records to its card (ADR 0024), and replay
# a recording -- the board's, from its card's data/, or this one -- through the same merge
./build/host-debug/apps/simulator/simulator --headless --duration 3600 --record out/card \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv
./build/host-debug/apps/simulator/simulator --recording out/card/data/<day>_scd4x.csv \
    --recording out/card/data/<day>_bme68x.csv --time-scale 60

# Headless run (CI path; --duration is required or it never stops)
./build/host-debug/apps/simulator/simulator --headless --frames out/ \
    --scenario-co2 scenarios/co2_spike_meeting.csv \
    --scenario-env scenarios/normal_day.csv --time-scale 60 --duration 600

# Taps without a window (ADR 0025, 0058): "<seconds>:<x>,<y>;..." in panel pixels -- here the
# stripes, which open the menu, its tile Sensors, mmHg, Pressure, which opens its history, 8 hours, and the house,
# home from any page. The menu's Screen is at 240,155, Sensors at 720,155, Languages at 240,305, Network at 720,305, the card at 240,455,
# Diagnostics at 720,455; its second page is at 907,36 and has the Firmware at 240,155. The way back to the
# menu is at 150,36, and a reading at home opens its history. The window's clicks do the same
./build/host-debug/apps/simulator/simulator --headless --duration 200 \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv \
    --taps "30:60,30;35:720,155;40:531,486;45:792,278;50:324,501;60:60,30"

# The card on the screens (ADR 0064): --record gives the simulator one, whose size is made up, and the script does
# to it what a person would: in, out, low, full, unreadable, lent; each change a [card] line. The taps: the menu,
# its card, "Eject the card", "Eject"
./build/host-debug/apps/simulator/simulator --headless --duration 200 --record out/card \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv \
    --card-script "20:low;30:in" --taps "60:60,30;65:240,455;70:480,480;75:715,483"

# The network's page and its setup from a phone (ADR 0066): with --telemetry there is a network; no phone joins the
# simulator's, each change is a [setup] line. The taps: the menu, its Network, "Set up from a phone", "Cancel"
./build/host-debug/apps/simulator/simulator --headless --duration 200 --telemetry loopback \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv \
    --taps "60:60,30;65:720,305;70:480,480;100:480,480"

# A newer firmware offered and installed (ADR 0067): the script plays its owner and Home Assistant: offer, withdraw,
# install, broken, mended; each change a [firmware] line, nothing is fetched, and the run ends where the board would
# restart. The taps: the menu, its second page, the Firmware, "Install"
./build/host-debug/apps/simulator/simulator --headless --duration 300 --telemetry loopback \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv \
    --firmware-script "40:offer" --taps "60:60,30;65:907,36;70:240,155;75:480,480"

# Every MQTT message, as Home Assistant would receive it (ADR 0029)
./build/host-debug/tests/mqtt_messages_dump

# The simulator in a Home Assistant, over its real broker (ADR 0030, amended): needs
# libmosquitto-dev when configuring; real time, --time-scale 1 to 60; the password from
# the environment, never the command line; Ctrl-C ends it and the will marks it unavailable
HAC_MQTT_PASSWORD=... ./build/host-debug/apps/simulator/simulator --headless --duration 0 \
    --broker mqtt://<broker>:1883 --mqtt-user <user> \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv

# The reporter over a broker model in memory (ADR 0030): stdout prints every message the
# broker takes, loopback its sessions and wills and a summary; --net-script cuts the network,
# and the status bar says so a minute later -- each change a [link] line (ADR 0031)
./build/host-debug/apps/simulator/simulator --headless --duration 1800 \
    --scenario-co2 scenarios/co2_spike_meeting.csv --scenario-env scenarios/normal_day.csv \
    --telemetry loopback --net-script "600:down;1200:up"     # or --telemetry stdout --device-id x

# Firmware
. $HOME/esp/esp-idf/export.sh
cd apps/firmware_esp32 && idf.py build
# Flash with everything flash_args names -- ota_data_initial.bin at 0xf000 above all: after an
# update from the card (ADR 0037) the board boots ota_1, and an app alone at 0x20000 never boots. An
# update from the card brings no partition table: without `history` there are no graphs (ADR 0062).
# Or copy build/home_air_monitor.bin to the card's root (the USB disk, ADR 0036) and eject.

# The network and the broker are kept on the board, in no image (ADR 0065): given once at its console, or
# from a phone (the menu's Network, ADR 0066), for the next start, and for the test app too. The password is asked for: from a script $HAC_SECRET
# stands for it, which board.sh takes from the environment and keeps out of the log. Read it into the
# variable (read -rs), never write it in a command. The broker: 'send mqtt_set mqtt://<host>:1883 <user>',
# and MQTT_SET for WIFI_SET. wifi_forget, mqtt_forget; wifi and mqtt say how it goes
printf '%s\n' 'send wifi_set "<network>"' 'expect --timeout 5 the password of' 'send $HAC_SECRET' \
    'expect --timeout 20 WIFI_SET kept' 'send restart' 'expect --timeout 40 console ready' |
    HAC_SECRET="$password" scripts/board.sh monitor --no-reset --log wifi

# A release to the boards over the network (ADR 0067): tag first, build then, with BSEC. The board takes only what the
# owner's key has signed, ~/.config/home-air-monitor/firmware_key.pem, which is never committed, printed or copied; its
# public half, fw_key.h, is. The password as above, in HAC_MQTT_PASSWORD. The image first, onto a web server at home: this PC's
# firewall lets no board in, or --serve would do in place of --url
HAC_MQTT_PASSWORD="$password" scripts/offer_firmware.py offer --url http://<server>:8070/v0.6.2.bin \
    --broker mqtt://<host>:1883 --user hac-release apps/firmware_esp32/build-bsec/home_air_monitor.bin

# Firmware with BSEC2 IAQ, in its own build dir and sdkconfig (ADR 0020); then grep
# CONFIG_HAC_BSEC out of build-bsec/sdkconfig and bme680_iaq_33v_300s_4d out of the .bin
cd apps/firmware_esp32 && idf.py -B build-bsec -D SDKCONFIG=build-bsec/sdkconfig \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.bsec" build
# The test app with BSEC takes some 25 minutes, 20 of them BSEC's contract; without, 4, the network's contracts included
cd apps/firmware_esp32/test_app && idf.py -T hac_platform -B build-bsec \
    -D SDKCONFIG=build-bsec/sdkconfig -D HAC_BSEC=ON build

# After adding or changing a Kconfig symbol — `idf.py build` alone is not enough
cd apps/firmware_esp32 && idf.py reconfigure && idf.py build

# On-target contract tests (ADR 0009): Unity app, every linked test runs at boot
cd apps/firmware_esp32/test_app && idf.py -T hac_platform build

# Slideshow test app (ADR 0012): a picture a minute or at a tap, PNGs from apps/slideshow/images/
./build/host-debug/apps/slideshow/host/slideshow --time-scale 20
./build/host-debug/apps/slideshow/host/slideshow --headless --frames out/
cd apps/slideshow/esp32 && idf.py build      # -DSLIDESHOW_IMAGES_DIR=<dir> for others
python3 apps/tools/image_gen/image_gen.py prepare photo.jpg --out-dir <dir>  # needs Pillow

# Photo frame: the same app with the gitignored apps/photo_frame/images/ -- private, never commit
./build/host-debug/apps/photo_frame/host/photo_frame --time-scale 20
cd apps/photo_frame/esp32 && idf.py build

# Panel calibration image (ADR 0008), in its own build dir and sdkconfig
cd apps/firmware_esp32 && idf.py -B build-calibration -D SDKCONFIG=build-calibration/sdkconfig \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.calibration" build

# What a crash left (ADR 0063): crash/<day>_elf<hash>.bin on the card, by the first nine digits of
# the ELF's SHA-256, which alone decodes it. A rebuild writes over the ELF: keep that of whatever is
# flashed to stay. The console's `crash` and `hang` make one:
# they crash the board on purpose and report nothing of an earlier crash
ELF=apps/firmware_esp32/build-bsec/home_air_monitor.elf
mkdir -p out/elf && cp $ELF out/elf/$(sha256sum $ELF | cut -c1-9).elf
esp-coredump --chip esp32s3 info_corefile -t raw -c <file> out/elf/<hash>.elf   # after export.sh

# Power probe (ADR 0042): the bench image for a Power Profiler recording, installed from
# the card; a power-on without USB runs the program once, then the usual firmware ever
# after. CONFIG_HAC_POWER_PROBE_PROGRAM: 4 the wakes (the overlay's; flash its bootloader too,
# over USB), 3 the rises, 2 the floors, 1 the survey
cd apps/firmware_esp32 && idf.py -B build-probe -D SDKCONFIG=build-probe/sdkconfig \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.bsec;sdkconfig.power_probe" build
```

A new symbol in `main/Kconfig.projbuild` does **not** reach `sdkconfig` from a plain
`idf.py build`: the config step is not re-run, the symbol is absent from
`build/config/sdkconfig.h` entirely, and `#if CONFIG_<NEW_SYMBOL>` therefore evaluates
to 0. Code behind it is silently compiled out — the build succeeds, nothing warns, and
the feature is simply not in the image. Observed when `CONFIG_HAC_EPD_TEST_PATTERN`
was added in phase 2b. `idf.py reconfigure` first, then verify by grepping the symbol
out of `sdkconfig` (and, for anything that must be in the image, out of
`strings build/home_air_monitor.bin`) rather than assuming the flag took effect.
The same trap applies to `sdkconfig.defaults` and overlays: defaults only fill symbols an
existing `sdkconfig` does not already hold, so a value added to an overlay never reaches a
build directory configured before it. Observed in phase 2c with
`CONFIG_ESP_MAIN_TASK_STACK_SIZE`; delete that build's `sdkconfig` and grep again. Phase 3f's
`CONFIG_FATFS_LFN_HEAP` (long file names for the card) is guarded: `adp_sd.c` refuses to
build with an `sdkconfig` that predates it. Its own build directories were regenerated when
the phase landed (the old files kept as `sdkconfig.old`); any other one needs the same.

## Never commit

- `sdkconfig`; only `sdkconfig.defaults` belongs in the repository.
- `sdkconfig.credentials`, an image, an ELF and an `sdkconfig` from before 2026-12-30: they hold the Wi-Fi
  network, the broker and both passwords in plain text. What is built since holds none (ADR 0065), and no
  build reads that file. None of them goes into an issue or a pull request, nor a dump of the board's flash,
  whose NVS partition has the same today.
- A crash's dump, from the card's `crash/` or the flash, and what was decoded from one: it holds every
  task's stack, and perhaps the passwords (ADR 0063). Never attach one to an issue or a pull request.
- Any credentials, tokens, certificates or keys. Provide `credentials.h.example` instead. The one key that is here,
  `fw_key.h`, is a public one (ADR 0067).
- Anything from Bosch's BSEC/BSEC2 archive: the binary (`libalgobsec.a`) ships under a
  proprietary Bosch agreement, and the headers, configurations (`bsec_iaq.c`/`.config`) and
  examples are marked "Confidential" with no redistribution of their source. Not a header,
  not a configuration array, not an excerpt. The archive lives in the gitignored
  `third_party/bsec/` (THIRD_PARTY_NOTICES.md, ADR 0020).
- Build output, `managed_components/`, `dependencies.lock`, simulator frame dumps.

This repository is public, so anything pushed stays in the git history permanently.
If a secret is ever committed, say so immediately rather than removing it in a follow-up commit.

## Licensing constraints

The project is Apache-2.0. Two specific hazards, both already investigated:

- `Xinyuan-LilyGO/LilyGo-EPD47` is **GPL-3.0**, not LGPL. It is a source of hardware facts
  (pins, orientation, panel geometry) and must never become a build dependency: linking it
  would put the whole image under GPL-3 and collide with the proprietary BSEC blob linked
  since phase 3d in a build with `CONFIG_HAC_BSEC`. See ADR 0007.
- EPDiy is LGPL-3.0 and is an accepted dependency. LGPL constrains relinkability of the
  LGPL part only, which is why BSEC can coexist with it. The exit, if a closed-source build
  is ever needed, is one adapter file plus a pin table.

Adding or removing a dependency requires updating `THIRD_PARTY_NOTICES.md` in the same
commit, after checking its license. Copyleft components need explicit discussion, never a
silent addition.

## Working rules

- A new core file goes into `cmake/sources_core.cmake` and **nowhere else** — that list is shared
  by the host and ESP-IDF builds. A new driver file goes into `cmake/sources_drivers.cmake` the
  same way, vendored files into its separate vendor list. Never duplicate source lists in
  `apps/firmware_esp32/components/*/CMakeLists.txt`.
- Vendored third-party code lives in a `vendor/` directory, byte-for-byte as upstream, with a
  `README.md` naming the tag, commit and file hashes. Never edit it; it builds with the relaxed
  options of `cmake/sources_drivers.cmake` and is included as SYSTEM.
- Every new port needs a suite in `tests/contract/` that runs against all of its implementations,
  on the host and on the device. The same source compiles into both — never a copy.
- Include what you use. Do not rely on a header arriving transitively; this has broken the
  IDF build twice where the host build was silent, because newlib's include chain is
  shorter than glibc's.
- Pure functions (thresholds, MQTT payloads, HA Discovery, parsers, view models) get unit tests
  before being wired into the rest of the system. Cover the boundaries, not just the happy path.
- Screen changes are verified by golden tests in `tests/golden/`: raw framebuffer bytes compared
  against reference `.bin` files, each with a matching PNG so the diff is reviewable. Regenerate
  with `UPDATE_GOLDEN=1` only after confirming the change is intended.
- A CI check that has never been seen to fail is not known to work. New checks get a fixture
  test under `scripts/tests/`, asserting an exact violation set so over-firing is caught too.
- A maker's recommendation -- a datasheet's, a library's integration guide's -- is a requirement
  of this firmware's logic, not an option to weigh: how often a sensor is read, the mode it runs
  in, its timing, its calibration. Read it before designing around the part, say where the code
  meets it, and list what does not meet it yet (`docs/phase-5-plan.md`, "What the makers
  require"). The owner's decision, 2026-12-22.
- Datasheets and makers' guides are kept on the owner's PC in `C:\Projects\Home\home-air-monitor\docs\`
  (`/mnt/c/Projects/Home/home-air-monitor/docs/` from WSL), a folder for each part, as `SCD41`. Look
  there first. One that is not there is downloaded from its maker and saved into its part's folder, its
  version and date in the file's name. Never into this repository: they are their makers'. The owner's
  decision, 2026-12-25.
- Values that are estimates rather than measurements must say so at their definition, naming
  what will replace them. Keep them together in one place, never scattered as literals. The change
  that records the measurement also replaces the estimate, and the comment with it.
- New files under `scripts/` must be committed with the executable bit set:
  `git update-index --chmod=+x <path>`. A plain `chmod` alone does not reach git.
- Before finishing a task, run `./scripts/check_sources.sh` and `ctest`; if `core/` or `drivers/`
  changed, also run `idf.py build`. A red CI is not the place to discover a missing SPDX header
  or a platform include that leaked into the core.
- Report honestly what could not be verified in this environment and why, rather than assuming
  it passes. A claim that compiles while being false is worth flagging explicitly.
- Record significant architectural decisions in `docs/adr/NNNN-<title>.md` (context, decision,
  consequences). Anything a future reader would otherwise mistake for an arbitrary choice
  belongs there. Check the highest existing number before creating one.
- Findings that matter later must land in the repository, not only in a reply to me. A caveat
  in a session summary is gone when the session ends: put it in a comment at the code site,
  in the open items of `board_notes.md` and their entry in `board_log.md`, or in an ADR.
- Work happens on a branch per phase and lands through a pull request. `main` stays green.
- When a task is complete and verified, end by proposing a commit message in a copyable
  block: a subject line under 72 characters in the imperative mood; a blank line; then a
  body explaining why the change was needed and what it costs. Not a list of changed files
  — git already shows those. Reference the ADR or phase when the change implements a
  recorded decision. Do not run `git commit`; I decide when to commit.
- A version is an annotated tag, `v0.<phase>.<n>`, `n` one more for each: `v0.6.0` was the first, on 2026-12-30. `git describe` makes it
  the firmware's version, on its diagnostics and in Home Assistant, so tag first and build then. I decide when, as with a commit.
- **No Conventional Commits prefix** — no `feat:`, `fix:`, `docs:` or the rest. The subject
  is a plain imperative sentence, matching every commit in this repository's history
  (`Guarantee delay_ms() advances by at least the requested time`, `Flush only the pixels a
  partial refresh actually changed`). An earlier revision of this file asked for the prefix;
  that was never the practice here, and the one commit that followed it is the odd one out.
- **No trailers.** No `Co-Authored-By`, no `Signed-off-by`, nothing after the body.

## Style

- C11 for `ports/`, `core/`, `drivers/` and `platform/`. C++17 is allowed only in
  `platform/host/sim_gui/`.
- Every source and header file starts with `// SPDX-License-Identifier: Apache-2.0`
  (or the block-comment form where line comments are inappropriate). Vendored third-party
  code under `*/vendor/` and `*/third_party/` keeps its original headers untouched.
- `-Wall -Wextra -Werror -Wconversion -Wshadow`. Formatting is `.clang-format`, enforced in CI,
  whose version of the tool is named in that file and formats a few constructs its own way.
- Names: `module_verb()` for what a header declares, everything else `static`; `_t` for types;
  `MODULE_VALUE` for enumerators; `s_` for a file's mutable state; include guards `HAC_..._H`. The
  unit is part of the name: `_ms`, `_bytes`, `_c`, `_MV`.
- A header opens with what the module promises; a function's comment says what it does when it
  cannot do it. Comments are `//`.
- Errors use `hal_status_t`; `esp_err_t` is mapped inside the adapter and never reaches the core.
- No magic numbers. A number with a meaning has a name in the header of the module it belongs to,
  or in that module's `*_limits.h`, and its comment opens with how it is known: DATASHEET,
  MEASURED, CHOICE or ESTIMATE. The board's own are in `platform/*/board_config.h`, the emulated
  panel's in `platform/host/epd_emulation.h`.
- All code, comments, documentation and commit messages are in English.

## Current phase

Done: phases 0 to 4 -- the core and the simulator, the board, the sensors with BSEC, the
clock, the card, touch, MQTT into Home Assistant -- and, of phase 5 (`docs/phase-5-plan.md`),
5a, USB sensed and the rail down when idle, 5b, the loop in the core, 5c, BSEC every 300 s
and what it has learnt kept across restarts, 5d, the battery's cycle in the simulator: the deep
sleep, the policy and the energy model, and, of 5e, the battery mode on the board, what
could be built without the board (ADR 0053), with what a wake costs measured there and at one pace,
without settings (ADR 0059), and, of 5f, the
cut-off at an empty cell and the battery in Home Assistant, but for a cell run down (ADR 0054).

Phase 6, the interface (`docs/phase-6-ui.md`), is under way, a branch for each step of its "In this
order". Done of it: all before the languages, the home screen drawn from tables and its redraws by
what the layout shows (ADR 0056), its states in icons, with fonts of any characters (ADR 0057), the
menu that the stripes open, for the layout and the units (ADR 0058), three styles in each of
two layouts, a table for each (ADR 0060), ten languages, whose words are drafts until a native
speaker has read them (ADR 0061), the history of the readings in flash of its own, with a graph of
each (ADR 0062), whose partition table a board gets over USB alone, a crash's report on the card
(ADR 0063), that card's state, room and ejection on the screen (ADR 0064), the network and the broker
kept on the board and given at its console (ADR 0065), or from a phone, on a page of the board's own access
point (ADR 0066), a newer firmware signed by its owner and fetched over the network (ADR 0067), and the
menu in tiles, whose pages follow each other by partial refreshes (ADR 0034 and 0058, amended).

Next: the rest of phase 6, which its plan lists under "What the phase was to have before this plan": first the
SCD41's calibration. Beside it, what phase 5 left: what its plan leaves to build of 5e; 5f's
runs on the board, an empty cell and the next USB plug; 5g. What the board still owes is in the open
items of `docs/hardware/board_notes.md`: above all Home Assistant's long-term statistics over
unattended days, which are the acceptance of requirements 16, "Phase 3", and the sensors'
temperature against a reference beside the device.

`docs/history.md` has what each branch did, what it measured and what it left to see, a heading
for each. It is not loaded with this file: read the entry of whatever you are about to change. A
branch adds its note there, at the end. This section changes only when what is done, or next,
does.

The phase order is in section 10 of `docs/architecture.md`. Do not run ahead to later phases
unless asked. Note that phase numbers here refer to those branches; the "phase 2c" named in
`docs/hardware/board_log.md` and in the e-paper emulation constants is the panel calibration
branch.
