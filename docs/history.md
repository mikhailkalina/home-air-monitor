# What each branch did

One note a branch, from phase 2a on, oldest first: what it did, what was measured, what it
left to see. Each is as it was written when the branch landed, and is not kept up to date.
What holds now is in the code, in the ADR the note names, and in
`docs/hardware/board_notes.md`, whose last section says what the board still owes. What a note
calls an open item of that file is an entry of `docs/hardware/board_log.md` since 2026-12-23.

The notes were in `CLAUDE.md` until 2026-12-23. That file is read whole at the start of every
session, and they had grown to four fifths of it.

## Phase 2a: the core on the ESP32-S3

Phase 2a complete and confirmed on hardware: the core runs on the ESP32-S3 with a null
display adapter, `port_clock` and `port_log` contract suites pass on device, the framebuffer
diff produces real partial-refresh rectangles, and the startup memory budget is measured
(382 KB internal, 8.38 MB PSRAM free).

## Phase 2b: the panel through EPDiy

Phase 2b complete and confirmed on hardware: `adp_display.c` drives the ED047TC1 through
EPDiy's highlevel API (ADR 0007, FastEPD removed), and `screen_home` renders on the physical
panel from the same core code the simulator runs, with partial refreshes of the CO₂ headline.
Measured: full refresh 3.2–3.7 s (of which `epd_clear()` ~2.4 s), partial ~0.4 s, EPDiy
~1 MB of PSRAM.

## Phase 2c: the panel measured

Phase 2c complete and confirmed on hardware: refresh timings measured into
`platform/host/epd_emulation.h`, partial-refresh budget set to 10 from observed ghosting,
15 usable greys (ADR 0008); the on-target test app (ADR 0009); a regional full refresh
tried and rejected (ADR 0010). Still open from it: residue in the greys and column stripes
in white. The high-voltage rails are not off between refreshes: on this revision `PWR_EN`,
which EPDiy never clears, switches them, not `epd_poweroff()` (measured in phase 3a;
`docs/hardware/board_notes.md`, "Power rails and connectors").

## Phase 2d: the I2C bus

Phase 2d complete and confirmed on hardware: `adp_i2c.c` drives the shared I²C bus through
ESP-IDF's `i2c_master` behind `port_i2c` (ADR 0011). The boot scan finds the RTC at `0x51`
and the touch controller at `0x5D`, where a GT911 answers — not the `0x5A` recorded before.
The `port_i2c` contract passes in the test app, including a forced hang that `recover()`
clears and a stalled SCL. Serial console on USB-Serial-JTAG: `i2c_scan`, `i2c_recover`.

## Between 2d and 3: the slideshow and the photo frame

Side work between 2d and 3, branch `slideshow-test-app` (ADR 0012, 0013): an image
pipeline (`image_gen.py`), `gfx_blit_image()`, a slideshow test app and a photo frame, and
the panel's grey levels measured into one table the simulator and `prepare` share. Next is
still phase 3.

## Phase 3a: the SCD4x driver

Phase 3a on branch `phase-3a-scd4x-driver` (ADR 0014, 0015): Sensirion's SCD4x driver
vendored under `drivers/scd4x/vendor/`, its HAL over `port_i2c`/`port_clock`, `scd4x_source`
as a `sensor_source_t` in periodic and single-shot modes, the fake bus turned into a bus of
device models with an SCD41 command-level model, the `port_sensor` contract as a shared body
— all verified on the host. On the board: the sensors are wired and the boot scan finds the
SCD4x at `0x62` and the BME68x at `0x77`, but only since the bus comes up after the display
adapter — the sensors run from the switched `3V3` that EPDiy's init raises, and before it
they hold the bus low. A software reset (`restart`) keeps them powered. Nothing composes
`scd4x_source` in the firmware yet.

## Phase 3b: the BME68x driver

Phase 3b on branch `phase-3b-bme68x-driver` (ADR 0016): Bosch's BME68x Sensor API vendored
under `drivers/bme68x/vendor/`, its callbacks over `port_i2c`/`port_clock`, `bme68x_source`
as a `sensor_source_t` in forced mode — temperature, humidity, pressure and raw gas
resistance, no IAQ without BSEC — and a BME680 register-level model whose raw values invert
the datasheet's compensation, so host tests prove the plumbing, not Bosch's arithmetic. The
home screen's IAQ cell shows gas resistance while nothing provides IAQ. All verified on the
host only. Three estimates in `drivers/bme68x/bme68x_limits.h` — heater profile, gas
burn-in, self-heating offset — are phase 3c's to replace.

## Phase 3c: the sensor manager

Phase 3c on branch `phase-3c-sensor-manager` (ADR 0017, 0018): `core/sensing/sensor_manager.c`
drives every `sensor_source_t` through init/start/ready_in_ms/read on its own schedule, merges
the fields by priorities the composition passes in (temperature and humidity from the BME68x,
the SCD41 as fallback), marks a failed source's fields `VAL_ERROR` at once, and starts a source
that fails three times over with `init()` after a doubling backoff (5 s to 120 s) -- `init()`
again without `deinit()` is now part of `port_sensor`. An optional `set_ambient()` in the port
carries the BME68x's pressure to the SCD41's CO2 compensation. Both event loops wake at the
earlier of the manager's and `update_policy`'s deadlines, and age the reading against the
clock read *after* the poll (a poll takes time; before it, every fresh value looked stale).
`bringup_reading.c` and the simulator's own merge are gone. The simulator has
`--sensors replay|fake-i2c`; in fake-i2c the drivers read device models that measure
`platform/host/scenario_world.c`, played from the same CSVs, and a test holds the two modes to
the same readings. The firmware wires both sensors on the bus `adp_i2c` brings up, hands the
measured temperature to `adp_display_set_temperature()`, and logs each source's sample once a
minute. `CONFIG_HAC_DISPLAY_NULL` and the test app raise `PWR_EN` themselves
(`board_power.c`). The `i2c.master` log tag is not quietened (ADR 0017). Verified on the host
(unit, contract, integration, ASan). On the board, 2026-10-16: the test app's `port_sensor`
contract passes against both real sensors -- an SCD41 and a BME680 -- with `PWR_EN` raised by
`board_power.c`; this BME680's calibration is now the host model's default; the firmware ran
both under the manager for half an hour, and unplugging both showed `ERR` at once and recovered
25 s after the replug without a reboot. Measured: event loop stack 4,716 of 8,192 bytes used,
internal RAM after EPD init 1,352 bytes lower than before the sensors, the heater stable from
the second measurement after each init. Still owed by the board
(`docs/hardware/board_notes.md`, open item "Phase 3c's measurements"): temperature against a
reference beside the device, the gas reading's real burn-in (hours), CO2 near outdoor air, the
SCD41's warm-up.

Also on this branch, at the owner's request after watching the board (ADR 0019, superseding ADR
0004's deferral and ADR 0008's budget): the partial-refresh budget is 20 (10
again since 2026-12-22, phase 5a below), past it `update_policy` keeps refreshing partially until
the panel's minimum full-refresh interval allows a full refresh, and the next redraw due after that is full -- the screen no longer
freezes, and nothing is redrawn only because the interval elapsed. At most one redraw per 5 s
sensor cycle (`min_redraw_interval_ms`), so both sensors' readings of a cycle cost one partial
refresh: at most 20 partials and at least 105 s between full refreshes. The screen changes only
when the readings do (the periodic redraw this branch kept is gone since phase 3e, ADR 0023).
The simulator's panel model
performs and counts such partials and rescues only past the 40 the panel was tested with. And
the home screen's text is as large as its widest strings allow -- CO2 at 160px, the grid's
readings at 72px, labels and units at 32px, bar and footer at 40px, 3px rules -- with
`tests/unit/test_screen_home_layout.c` checking by pixels that the worst cases do not collide;
the gas cell's label is "Gas".

## Phase 3d: BSEC2 and IAQ

Phase 3d on branch `phase-3d-bsec-iaq` (ADR 0020): Bosch's BSEC2 2.6.1.0 behind
`CONFIG_HAC_BSEC` / `HAC_BSEC`, both off by default -- the archive is never committed, not
even its headers, which Bosch marks "Confidential" (THIRD_PARTY_NOTICES.md corrected). With it,
`drivers/bme68x/bme68x_bsec_source.c` measures the BME68x as BSEC asks: low-power mode, BSEC's
call only once its time has come (never early), its conditioning and 320 C/197 ms heater
profiles, heat-compensated temperature and humidity, IAQ with accuracy 0 as `VAL_WARMUP` and
1-3 as `VAL_OK` (`bme68x_bsec_status.c`, tested in CI), gas by BSEC's run-in, BSEC's CO2
equivalent never subscribed to. The firmware's `main.c` composes it instead of
`bme68x_source`; the IAQ cell shows IAQ. Shared bring-up moved to `bme68x_common.c`. BSEC's
state survives a sensor re-init in RAM, not a reboot (open item, phase 5/6). The host runs it
against Bosch's x86-64 library (`host-bsec` preset): unit tests and the `port_sensor` contract
over the BME680 model. Known and accepted for now: the event loop's synchronous panel flush
makes BSEC's call late at every full refresh (3.2-3.7 s against a 187 ms tolerance); each late
call is logged and counted, and the board decides (ADR 0020, "Timing"). First board run
2026-10-16, 21 minutes: BSEC's profiles as on the host, run-in and accuracy `low` after 197 s,
two late calls (459 ms at boot's full refresh, 490 ms at a partial one), accuracy still `low`
at the end. Second run, 21 minutes with breaths and airing: accuracy `high` at 955 s through 17
late calls (one per full refresh); IAQ's band redraws flap at 50, BSEC's clean-air resting value
and the Excellent/Good boundary; a brownout reset before that boot (board_notes.md, open items
"BSEC on the board" and "A reboot loop when the switched 3V3 comes up").

Also on this branch, at the owner's request after that run (ADR 0021): `measurement_f32_t`
carries `value_accuracy_t` beside its status -- a field, not new statuses; the core's own
four-step scale, BSEC's 0-3 mapped onto it in the driver -- and a `VAL_OK` number rated
`ACC_LOW` or `ACC_UNRELIABLE` gets a question mark and the footer "IAQ not calibrated";
IAQ's bands (`core/domain/air_quality.h`: 50/100/150/200, judged on the rounded number) show
under the number as "Excellent", "Good", "Fair", "Moderate", "Poor", and a change of band, or
of the question mark, redraws; and "ppm" and the CO2 mark moved to the label's line, "CO2
ppm", where no reading draws, after the moving unit left residue on the panel. The layout test
holds the last by pixels. Not yet seen on the panel.

## Phase 3e: the wall clock

Phase 3e on branch `phase-3e-rtc-wall-clock` (ADR 0023): the device has a wall clock. The
PCF8563 at `0x51` -- powered from `VCC_RTC`, `VDD3V3` through a diode with a rechargeable cell
behind it, so not on `PWR_EN` (`board_notes.md`, "The RTC") -- holds UTC, never local time;
`drivers/pcf8563/` reads and sets it over `port_i2c` (BCD, the VL bit, 2000-2099, a decode
failure for anything else), with no port: one RTC, and the simulator's wall time is
`adp_clock_virtual`'s. `adp_clock`'s `wall_ms()` is ESP-IDF's system time (`gettimeofday`), 0
before 2026 -- what nothing set -- so phase 4's SNTP needs nothing there; the composition sets
it from the RTC at boot when the chip says the time is valid. Console: `time` and `time_set
<YYYY-MM-DDTHH:MM:SSZ>` (UTC). `core/domain/civil_time.c` converts to local time without
`time.h`, from a zone rule the composition passes in: Vilnius, `time_zone_eu(120)`. The footer
says "updated HH:MM" -- the local minute the freshest value on screen was measured, "DD.MM
HH:MM" from an earlier day, "--:--" without a clock -- never an age, and `update_policy` has no
periodic redraw any more: nothing on the screen changes with time alone, and staleness is a
status change. Departs from requirements 9.1's two-minute example. Measured on the simulator's
panel model: no scenario's refresh count changes; a redraw in a new minute spans headline and
footer, +105 ms, +2.9 % of panel time on `co2_spike_meeting.csv`. Two footer notes shortened to
fit the dated form ("N not calibrated", "Temp. not calibrated"). Simulator: the PC's time at
start, or `--wall-time`, or `--no-wall-time`. Verified on the host. On the board, 2026-10-16:
the RTC held 2000-01-27 with VL set and was ignored; `time_set` wrote it, the footer showed
the time, nothing redrew while the readings held still, and after more than a minute with no
power at all the RTC was still valid -- the backup cell is fitted and holds. The first boot after
a power cut is not in the terminal's log: the terminal reopening the port resets the chip again
(`reason=usb`). Still owed (`board_notes.md`, open item "The RTC on the board"): `time` against a
reference, longer outages, the drift. Two logs caught brownouts at the moment `PWR_EN` rises
(open item "A reboot loop when the switched 3V3 comes up").

## Phase 3f: the microSD card

Phase 3f on branch `phase-3f-sd-recordings` (ADR 0024): the microSD card. The slot, from the
v2.4 schematic (`board_notes.md`, "The microSD slot"): SPI only, `VDD3V3` not `PWR_EN`, no
pull-up on MISO (the S3's internal one), card-detect only on a test pad; IO15/IO16, `P5`'s pins 2
and 3, are the card's now. `ports/port_files.h` -- open to append, append, flush (fsync), close,
list with sizes, remove; no medium `HAL_ERR_NOT_READY`, full `HAL_ERR_NO_MEM`; no read, the
contract reading back through its runner -- with `adp_sd.c` (SD over SPI2 + FATFS, never
formats, FAT32 only, long names) and `adp_files_dir.c` (a host directory), and a contract on
both, five broken wrappers caught. The scenario format grows optional columns -- `utc`,
`<field>_status` (interpolation per field), `<field>_acc` -- and the word `unavailable`; a torn
last line and a NUL tail are forgiven; every old file plays as before. `core/recording/`: the
row format, file names by Vilnius day (`data/<day>_scd4x.csv`, `_2` for the next file of a day --
a recording is never reopened -- `undated-NNNN` before the clock), the bound (1 GiB data, 512 MiB
log, estimates; the oldest day removed first), the recorder (a watch on the event loop, the
writing on the card's task, flushed every 10 s, an estimate) and the log's files. On the board
`card_writer.c` owns the card: mounts at start, every minute quietly and at `sd_mount`, records,
drains `log_tee.c`'s ring (1024 lines in PSRAM, filled by an `esp_log_set_vprintf` hook that
never touches the card) into `log/<day>.log` with UTC; console `sd`, `sd_mount`, `sd_eject`,
`rec`. Simulator: `--record <dir>`, `--recording <file>` (source by the name's tag, wall clock
from the first row). Verified on the host (unit, contract, the round trip value for value and
through the CLI redraw for redraw); the firmware, its BSEC variant and the test app build.
Measured in the build: image +113 KB, static internal RAM +12.8 KB (7 KB of it the SPI driver's
code ESP-IDF puts in IRAM). On the board, 2026-10-16: the first image reset itself at boot five
or six times in a row when `PWR_EN` rose -- interrupt watchdog with the CPU stuck on a cache
access, once a brownout -- then ran, mounted a 16 GB card and recorded; a second, with the card's
task moved after the rail, never booted. What both did there and 3e did not: `log_tee`'s hook
writing EPDiy's next log line into the octal PSRAM within microseconds of the rail switching on.
The hook is now held off PSRAM while the rail comes up (`log_tee_hold()`), and the third image
booted at the first attempt and recorded: ~53 bytes a row for the SCD41, ~83 for BSEC, the event
loop's longest post 33 us against the card's slowest write of 103 ms (`board_notes.md`, open
items "A reboot loop when the switched 3V3 comes up" and "The microSD card on the board (phase
3f)", which lists what is still to see). The lesson for phase 5: nothing touches PSRAM in the
first moments after `PWR_EN` rises.

## Phase 3g: touch

Phase 3g on branch `phase-3g-touch-input` (ADR 0025): touch. `drivers/gt911/` -- the GT911
over `port_i2c` (found at `0x5D` or `0x14`, woken first since nothing resets it, its product
ID checked, its configuration read and never written: the host model refuses and counts any
write there), the snapshots-to-events function and `port_input` over both, all run on the
host against `platform/host/i2c_models/gt911_model.c`, written from the datasheet Rev.10
(sleep, the 2-5 ms wake pulse, the 58 ms) and the programming guide's register map, which no
legible copy confirmed. `adp_input.c` adds only GPIO47's interrupt and a task that reads the
controller and wakes the event loop (`event_loop_post_input()`). `core/app/screen_controller.c`
is port_input's one consumer: a tap (`core/app/tap.c`) switches between the home screen and
a diagnostics screen (`core/ui/screen_diagnostics.c`: sources, readings, clock, recorder),
which goes home after a minute untouched. A screen change is `update_policy_request()`: due
at once, a partial refresh counted like any other -- and partials past the budget now stop at
the budget again (`UPDATE_POLICY_MOST_PARTIALS_PER_BUDGET`, 40 for this panel), since a
person tapping could pass the 40 the panel was tested with: the owner's to confirm (ADR 0019
amended). The `port_input` contract runs on the host against the GT911 over its model, the
simulator's `--taps` and the SDL adapter, with five broken wrappers caught; in the test app
against the real controller, with a sleep-and-wake case. Console: `touch`, `touch_sleep`,
`touch_wake`. The coordinate mapping is the vendor's (swap, Y mirrored), unconfirmed. The
panel model predicts 1,080 ms from tap to glass. Verified on the host (ASan included). On
the board, 2026-10-17 (ELF `f63cfdf60...`, BSEC): the controller named itself, `911`,
firmware 0x1060, its configuration a falling edge, 540 x 960, two points -- now the host
model's defaults; six taps switched the screen, each on the glass 1,163-1,173 ms after the
lift (80 ms rendering, 1,068 ms EPDiy; the model within 1.1 %); three of the six changes made
BSEC's call late. Then three days unattended: corners, a finger during a full refresh,
`touch_sleep`/`touch_wake` and the timeout all as designed -- and a boot loop after a cable
plugged in made the controller re-latch at `0x14`: a second of refused reads at `0x5D`, each
logged three times by ESP-IDF's I2C driver, overflowed app_main's 3.5 KB stack into the heap.
Fixed: the controller is found by address-only probes of both addresses (which log nothing),
on the touch task (6 KB, not app_main), and looked for again whenever a read fails (ADR 0025,
"The controller's address"). The fix on the board (ELF `6f8a91905...`): found at `0x14` at
the first attempt, no error lines, no panic; `touch_sleep` then `restart`: the sleeping
controller refused its address in the boot scan, and init() woke it. The test app: `9 Tests
0 Failures`, twice -- the controller at `0x14` in one run and at `0x5D` in the other -- the
`port_input` contract and the sleep-and-wake case against the real controller. Phase 3g's
board checks are done (`board_notes.md`, "The touch panel on the board").

## When a reading redraws

Follow-up to ADR 0021 on branch `redraw-thresholds` (ADR 0026): IAQ's band flapped at 50 --
BSEC's index rests on the Excellent/Good boundary, and three days unattended made its band
changes 96 % of all redraws. IAQ now redraws as the other readings do, when its number has moved
by strictly more than `UPDATE_POLICY_DEFAULT_IAQ_DELTA`, 5 points, since the frame on the glass;
the band plays no part in the trigger, and the band drawn is the band of the number drawn. The
owner's choice, after a first image that kept the band and added a delta of 10 (43 minutes on
the board, no IAQ redraw). The noise's excursions peaked at 51.5 (median), 56.6 (p90), 58 at
most, the smallest real event at 65 (the recordings of 2026-10-18 and 19, analysed locally, never
committed). The owner's two days replayed: IAQ redraws 544 and 959 -> 215 and 253, full
refreshes 28 and 49 -> 11 and 14, the number on the glass never more than 10 from the air, every
move past a band's boundary by more than 10 on the glass within 1 s; at the board's rate an
estimated 280 and 243 IAQ redraws a day. Status and accuracy-mark changes redraw at once as
before. The simulator plays an `iaq` column from `--scenario-env` and its `[policy]` lines carry
`now_ms=`; `scenarios/iaq_flapping_at_50.csv` is synthetic, checked by
`tests/cli/simulator_iaq_flapping.cmake`. Verified on the host; the board day (`reason=iaq`, full
refreshes, late BSEC calls per day) is still to run (`board_notes.md`, open item "BSEC on the
board").

On the same branch (ADR 0027): pressure, shown in whole hPa, had no
threshold and reached the glass only when something else redrew; it now redraws when it has
moved by strictly more than `UPDATE_POLICY_DEFAULT_PRESSURE_DELTA_HPA`, 1 hPa, reason `pressure`.
On the owner's replayed days it never fires -- the other readings redrew every few minutes and
pressure never lagged more than 0.83 hPa -- so it is a bound for a room where nothing else moves.
It does not remove a one-step offset at a rounding boundary (pressure one hPa off on the glass
for up to 57 minutes on 2026-10-19).

On the same branch (ADR 0028): a reading more than half its delta from the frame on the glass for
15 minutes without a break redraws, reason `settle` (`UPDATE_POLICY_SETTLE_DELTA_FRACTION`,
`settle_after_ms`) -- an offset that persists in still air, which the deltas alone leave on the
glass for as long as nothing else redraws. Not a timer: it redraws only a reading that has moved,
once. `update_policy_evaluate()` now records which readings are off and since when (never the
budget; `update_policy_commit()` clears them), and its deadline wakes the loop for them. Raw values,
not the screen's digits: a rounding boundary's tenth of a hPa is not redrawn. The owner's two days
replayed: 3 and 5 settle redraws, 230 and 291 redraws in all -> 229 and 287, the longest stretch
of a reading more than half a delta off cut from 20-24 minutes to 15. Verified on the host.

## Phase 4a: what goes over MQTT

Phase 4a on branch `phase-4a-mqtt-payload` (ADR 0029): what goes over MQTT, as pure
functions -- nothing sends yet. `core/reporting/topics.c` builds `<prefix>/<id>/state`,
`<prefix>/<id>/status` and `homeassistant/sensor/<id>/<entity>/config` from a prefix and a
device id it checks (every level `[A-Za-z0-9_-]`, HA's rule for a discovery node id; bounded
lengths), all QoS 1 and retained. `mqtt_payload.c` turns the reading into one JSON object,
every key always present: a value only for `VAL_OK` -- stale included, `null` otherwise, since HA
stamps a state with its arrival -- and `<key>_status` beside it with the recordings' words;
`iaq_accuracy`, `rssi`, `uptime`; the recordings' decimals. `ha_discovery.c` writes one config
per entity -- measurements, and gas resistance, IAQ accuracy, RSSI and uptime as diagnostics --
with the screen's decimals as `suggested_display_precision`, `expire_after` three heartbeats,
and an empty config for what the build does not provide, which removes it; only the SCD41's
`co2` says carbon dioxide. No `object_id` (deprecated in HA 2025.10). Every name and version is
the composition's. The fixed-point text moved from `core/recording/record_text.h` to
`core/text/text_append.h`, and `core/reporting/json_writer.c` is built on it. Verified on the
host: exact text for every status and accuracy, NaN, -0.0, a buffer exactly large enough and a
byte short, illegal ids; and `mqtt_messages_parse`, which parses every message with Python's
`json` and checks that the templates name only keys the state has. Nothing seen in a Home
Assistant yet: phase 4b sends.

## Phase 4b: the reporter

Phase 4b on branch `phase-4b-reporter` (ADR 0030): the reporter, its ports and a broker
model. `ports/port_net.h` as architecture 5.6 sketched it (up() asks and keeps asking; the
composition calls it once). `ports/port_telemetry.h`: connect with a last will, disconnect,
publish, subscribe, is_connected and a non-blocking `poll()` for what arrives, as port_input
has -- a departure from 5.6; nothing waits, publish() copies, `HAL_ERR_NOT_READY` without a
session, `HAL_ERR_NO_MEM` with the queue full; the port never reconnects or keeps messages
for later. `core/reporting/reporter.c` decides all that: connect when the network is up,
backoff 5 s to 120 s, give up an attempt after 10 s; every session subscribes to HA's
status, then "online", the nine discovery configs and the state; HA's live birth brings the
configs again; nothing is queued while offline (the card keeps the history); a refused
message is retried after 1 s with the newest reading; the will is "offline", keepalive 60 s.
The state carries `rssi` from port_net; the screen's reading never gets the link, so an
outage redraws nothing (the status bar still says "offline" on the board: ADR 0030, "Not
decided"). `core/reporting/publish_policy.c`, apart from update_policy (a departure from
architecture 3): at once per session, on a status or IAQ-accuracy change, past a delta, at
least every 60 s heartbeat, at most once per sensor cycle; the deltas are the display's, in
`core/reporting/report_limits.h`, sized by replaying the owner's 2026-10-18 and 19 (local
only): 1,554 and 1,597 messages a day, 8 % and 11 % over the heartbeat's 1,440. Host:
`adp_net_sim.c` (`--net-script`), `adp_telemetry_loopback.c` (a broker per MQTT 3.1.1 --
retained, `+`/`#`, wills on a drop or a takeover, refusals, a stall); the simulator's
`--telemetry stdout|loopback` and `--device-id`. Both event loops wake at the earliest of the
sensor manager's, update_policy's and the reporter's deadlines; `app_core` only since phase
5b. Verified on the host: both contracts with six broken wrappers each, the reporter on a
fake clock, a CLI test whose outage leaves the redraw log and the recordings byte-identical.
The firmware and the test app build with `.reporter = NULL`: nothing is sent from the board.

## Phase 4c: the simulator on a real broker

Phase 4c on branch `phase-4c-simulator-mqtt` (ADR 0030, amendment "The simulator on a real
broker"): the simulator in front of a real MQTT broker -- a Home Assistant's.
`platform/host/adp_telemetry_mqtt.c` is port_telemetry over libmosquitto, built only when
libmosquitto 2.x is found (`SIM_MQTT`, `hac_platform_host_mqtt`, `HAC_SIM_MQTT`), as the SDL
window is: one libmosquitto client per session, each on a thread of its own running
`mosquitto_loop_forever()` -- not `mosquitto_loop_start()`, whose async connect resolves the
name in the caller and whose thread cannot be joined once it ends by itself -- so connect()
never waits, a drop stops the loop instead of reconnecting (`mosquitto_disconnect()` in
`on_disconnect`), and nothing is resent into a later session. The callbacks queue under a lock
and call a waker; the next session's CONNECT waits for the last one's DISCONNECT (at most 1 s);
the network going silences the session -- its thread cancelled, the socket left open -- so the
broker publishes the will one and a half keepalives after the last packet it heard; the end of a run closes every socket
without a DISCONNECT, so the will goes out. Simulator: `--broker mqtt://<host>[:<port>]` (no
TLS, no user or password in the URL), `--mqtt-user`, the password from `HAC_MQTT_PASSWORD`,
printed nowhere; the loop follows real time with `--broker`, headless too, at `--time-scale` 1
to 60; Ctrl-C and SIGTERM now end any run with its summary; stdout line-buffered in real time.
A board's device id is `hac-` and its MAC's twelve hex digits, fixed now in
`core/reporting/topics.h` (`mqtt_device_id_from_mac()`, `_is_from_mac()`) for the board's
composition to use, and the simulator refuses that form in front of a real broker: it never
takes a board's place in Home Assistant. libmosquitto is used under EDL-1.0 (BSD-3-Clause), one
side of its EPL-2.0/EDL-1.0 dual licence, host only, a system package, never in an image
(THIRD_PARTY_NOTICES.md). Tests: the port_telemetry contract against libmosquitto and a private
mosquitto on a free port (`tests/support/mqtt_test_broker.c`, or `HAC_TEST_MQTT_BROKER`), cut
and restore exercised, the full queue not; `tests/cli/simulator_broker.py`, with an MQTT client
of its own: the device appears (online, seven configs, two empty, the state, retained), Home
Assistant's birth brings the nine configs again, a broker restart is recovered, SIGKILL and
`--duration` leave the will, a password file refuses the wrong password ("not authorised") and
takes the right one; both say "not exercised" without a broker or libmosquitto. CI's host and
ASan jobs install `libmosquitto-dev` and `mosquitto`. Verified locally with 2.0.22 unpacked
from Ubuntu's packages (nothing could be installed): debug, ASan/UBSan and ThreadSanitizer
clean, the default build without it green. Seen in Home Assistant 2026.10.2, 2026-10-21 (a
container in WSL, Ubuntu's mosquitto 2.0.22, the board's recordings of 2026-10-18 at x1): the
device and its nine entities, Home Assistant's restart (discovery again), the broker's restart
(session 2 after 15 s -- 10 of them the reporter's connect timeout on an attempt the adapter
knew was refused: the port cannot say so, a port change to weigh with the board's adapter),
Ctrl-C (unavailable at once, the will), and an outage (`--net-script "120:down;300:up"`: the
will 34 s after the cut, 90 s after the last packet the broker had heard -- a real broker counts
the keepalive from there, MQTT 3.1.1 3.1.2.10, so a vanished device is offline 30 to 90 s later;
the loopback broker model now counts the same way, with the client's pings, where it counted
from the cut and was up to a keepalive late). History and long-term statistics seen the same
day, 2 h 37 min from a copy of Home Assistant's database: seven statistics, the hourly means
within 0.04 % of the recording's; and two simulators with one `--device-id` take each other's
session over for as long as both run, so each needs its own (its help says so). Still to see:
a broker with a password, Home Assistant on its own machine (the amendment's list).

## Phase 4d: the network on the screen

Phase 4d on branch `phase-4d-network-on-screen` (ADR 0031): the network on the screen. The
status bar says `online` (an MQTT session -- Home Assistant's word), `no broker` (the Wi-Fi up,
no session) or `no Wi-Fi` in the stale grey, and nothing without telemetry -- in a place as wide
as the widest word, so a change of word moves nothing else. A change shows only once the link
has held it for a minute (`core/app/link_hold.c`, `LINK_HOLD_DEFAULT_MS`, an estimate), both
ways and the first state too (`LINK_UNKNOWN`: the place, no word); no telemetry at once. So a
link costs at most one redraw a minute, and one flapping faster none. `air_reading_t.link` is
the held state, which both loops feed after the reporter's step from `reporter_link()` and wake
for; `telemetry_connected` is gone, the link of the moment and the signal stay the reporter's, and
`update_policy`'s status trigger fires on `link` -- drawn -- not on those (the open item now
holds `charging` alone). Not in `update_policy`: a hold there would draw the raw link whenever
anything else redrew. The diagnostics screen has two network lines -- `Wi-Fi` state (`up`,
`joining`, `failed`, `off`), SSID, signal, address; `MQTT` `online`/`offline`, `sent N` (in
thousands past 9,999), `refused N`, `last HH:MM` -- drawn as they are when the screen is drawn
and redrawn only for the held link, drawn as the bar's word in its title line, and the SSID; its
title is 32px to make room for thirteen lines. (The first version compared the held link without
drawing it: an empty diff, retried every second while the screen was up -- found by the owner in
the window, fixed, and held by a test that every change of the link changes the picture.) `port_net` gains `info()`: the SSID as configured, also while down, and the IPv4 address
while up; the contract checks it, nine broken wrappers caught; the simulator's network is
`sim-ap` at `192.0.2.10` and its `--net-script` holds 1,024 changes. The simulator prints each
change as `[link]`. CLI tests: the outage's link on the screen a minute late each way and the
same redraws until then (ADR 0030's "the same redraws throughout" replaced); a link cut 3 s in
every 10 s for half an hour -- 169 sessions -- redraws exactly as a steady one (172), one cut
90 s in 180 s shows each change a minute late and never two within a minute (20, 177 redraws).
Golden frames: `online` in the normal ones, nothing in the warm-up one, a new `no_broker`, the
diagnostics screen with the network and a new `no_telemetry`. Verified on the host (ASan, BSEC,
a real mosquitto); the firmware, its BSEC variant and the test app build. On the board, with no
reporter yet: no word where "offline" was, `Wi-Fi off` / `MQTT off` on the diagnostics screen
(`board_notes.md`, open item "The network on the screen (phase 4d)", for what the adapters are
to show).

## Phase 4e: Wi-Fi

Phase 4e on branch `phase-4e-wifi` (ADR 0032): Wi-Fi on the board.
`platform/esp32_t5s3/adp_net.c` is `port_net` over ESP-IDF's station, with a task of its own
that owns the driver -- `up()` and `down()` only record and wake it, ESP-IDF's events reach it
through a queue, and the port shows what it publishes under a spinlock, or the request itself
until the task has acted on it. Its decisions are `adp_net_pure.c`, tested on the host
(`tests/unit/test_adp_net_pure.c`), its numbers `adp_net_limits.h`: a lost link sought at
once, failed attempts after 1 s doubling to 30 s, an attempt without an address given up at
30 s; refused credentials are counted ("is the password right?") and never given up -- after
a power cut the access point and the device start together -- so `NET_FAILED` is only a
radio that will not start. All-channel scan by signal, WPA2 at least, WPA3 SAE, DHCP told the
device id `hac-<MAC>`; the signal read every 10 s. Credentials: `CONFIG_HAC_WIFI_SSID` and
`_PASSWORD` in `components/hac_platform/Kconfig`, set only in the gitignored
`apps/firmware_esp32/sdkconfig.credentials` (`.example` committed), which
`cmake/credentials_idf.cmake` layers last over every build of the firmware and the test app,
refusing to configure while it and the sdkconfig disagree; empty means no station is set up
and the linker drops the Wi-Fi stack. The driver keeps no copy (`nvs_enable = 0`, RAM
storage); NVS is opened, never erased, for the PHY's calibration data. Start order: the
station set up in `app_main` after the rail, the log's release, the card and touch; the radio
started by the event loop's new first-frame hook, once the boot's full refresh is over -- the
RF calibration neither in `PWR_EN`'s inrush nor in a panel drive. Buffers stay in internal
RAM (`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` off: the octal PSRAM is what did not ride out
dips); lwIP pinned to core 0 beside the Wi-Fi task, core 1 left to the event loop and
EPDiy's row output; no SoftAP. Measured in the build, with a network against without:
+51,140 bytes of static internal RAM (30,184 of it Wi-Fi code in IRAM), image +501 KB to 1.2
MB. Console: `wifi`, and `vbat` -- GPIO14's ADC2 read beside Wi-Fi, for the open item. Test
app: the `port_net` contract against the station, IGNORED without credentials. No reporter
yet: the screen shows nothing of the link (the diagnostics screen says `Wi-Fi off`). Verified
on the host (unit, ASan); the firmware, its BSEC variant and the test app in both variants
build from regenerated sdkconfigs, and the firmware with a dummy overlay. On the board,
2026-10-21 (ELF `4734936f1...`, two boots): no brownout, the radio started 40-60 ms after the
first frame, the link up 6.7-6.9 s after `up()` at the first attempt, EPDiy's draw times
unchanged to the millisecond, GPIO14's ADC2 read 32 of 32 beside the link; internal RAM 56.7
KB free with the link up, 42.7 KB at the least -- Wi-Fi's run-time share 68 KB, above the
estimate. So, the same day: the Wi-Fi IRAM optimisations off (17,564 bytes of static internal
RAM back; `adp_net.c` refuses an sdkconfig with them on), and a shutdown handler so that a
`restart` no longer logs a lost link -- both seen on the board (ELF `8baab9290...`): 74.2 KB
free with the link up, 60.2 KB at the least, the link as fast as before, `restart` silent. Still
owed (`board_notes.md`, open item "Wi-Fi on the board"): many boots, recovery, the glass by eye,
a day's BSEC and heating.
The test app passed on the board (`11 Tests 0 Failures`, the `port_net` contract against the
station) once its runner called at the event loop's priority.

## Phase 4f: time from the network

Phase 4f on branch `phase-4f-sntp` (ADR 0023, amendment "Time from the network"): SNTP.
`apps/firmware_esp32/main/net_time.c` starts ESP-IDF's `esp_netif_sntp` at Wi-Fi's first
address, one server, `CONFIG_HAC_SNTP_SERVER` in `main/Kconfig.projbuild` (`pool.ntp.org`),
an answer an hour (`NET_TIME_SYNC_INTERVAL_MS`); lwIP retries by itself, 15 s doubling to
150 s. lwIP's answer arrives on lwIP's task in `sntp_sync_time()`, ESP-IDF's weak function,
which `net_time.c` replaces: the server's time held to 2026-2099 (`wall_clock_believable_ms()`;
lwIP as built checks little, `SNTP_CHECK_RESPONSE` 0), set with `settimeofday()` or refused,
left in a mailbox and the event loop woken -- nothing else runs there. The rest is the event
loop's, through a new step hook with a deadline (`event_loop_deps_t.step`): the `synced` line,
the source to `sntp`, and `rtc_sync.c`'s steps. The RTC is measured by its own tick: its alarm
sets AF and pulls the open-drain INT low at the tick into the armed minute (datasheet Rev. 11.1,
8.6.5), and `platform/esp32_t5s3/board_rtc_int.c` stamps each falling edge on IO9 with
`esp_timer` in an interrupt -- the measurement, independent of any task's load. Per answer:
arm for the next minute, the edge's offset and the drift since the last write logged (`rtc
against sntp`) before the write; the write -- stopped, the second written, started so that the
first tick falls on that second's end, the loop woken 30 ms early and spinning, a missed moment
re-planned up to 3 times, stamped either side (`rtc written`); arm again, and the next edge
says where it landed (`rtc landed`), the mark for the next drift -- measured, never predicted.
The delay from a start to the first tick is learned: the datasheet's 508 ms until measured.
Driver: `pcf8563_stop()`, `_write_time()`, `_start()`, `_alarm_at_minute()`, `_alarm_off()`.
Numbers in `wall_clock_limits.h`. `time` shows `TIME_SNTP` lines (sync phase, INT's edges and
level, the learned delay, offset, drift, landing); `time_set` and the new `rtc_stop` (STOP
set: a boot finds no time) stop a sync and forget the mark. No port, no core change, no task.
Host: `platform/host/i2c_models/pcf8563_model.c`, a PCF8563 that keeps time and raises its
alarm on INT, from the datasheet; `tests/unit/test_rtc_sync.c` steps the sync against it as the
event loop would -- offsets to 2 ms, landings on the second, the board's late first tick learned,
drift over an hour and a day within 1.5 ppm, a held loop re-planned, a loop always late measured,
no INT edge, no valid RTC, no wall time, a hung bus; four mutations caught. A first version
with a task of its own that polled the RTC ran on the board on 2026-10-21 (ELF `9fb8fd2b5...`):
the RTC 12.9 s behind since the `time_set` of 10-16, **-29 ppm**; the write landed **481 ms
behind** -- this chip's first tick came about 0.989 s after a start, not 0.508 (its marking is
to be read: a look-alike?); the task cost 8.4 KB of internal RAM. Hence the design above.
Measured in the build against `main` with the same network: static internal RAM +1,736 bytes
(1,251 lwIP's DNS client, linked for the server's name), image +20,864; without a network no
SNTP and no lwIP, 336 bytes of `net_time`'s state. Verified on the host (unit, ASan); the
firmware, its BSEC variant and the test app in both variants build, and a no-network image.
On the board, 2026-10-22 (ELF `59c002862...`, one sync): INT on IO9 works, both edges
stamped; the offset -554 ms ±2; the write on time (`stopped_ms=21 rearms=0`); the landing
`residual_ms=-492 first_tick_ms=1000 learned=true` -- this chip first ticks a whole second
after a start (the 989 of the polling version was its own error); -21 ppm over the hour since
the first version's write; 72,503 bytes free with the link up. One `E gpio: ... GPIO isr
service already installed` line at every boot, the touch adapter's second install: since then
the shared GPIO ISR service is installed once (`platform/esp32_t5s3/board_gpio_isr.c`, on
app_main before either asks) -- the line gone since. A night of hourly syncs, 2026-10-22 (ELF
`ec5d8a60f...`, 9.4 hours, the last three syncs from the card's log): **the RTC loses 20.8
ppm** (±2.0 hour to hour, ~54 s a month -- the ±20 ppm ESTIMATE holds); each write lands
within ±12 ms with the learned delay, which varies 986-1,000 ms from start to start (not the
±1-2 ms first claimed); on time throughout, no warning. A power cut of 6.5 hours the same day
cost the RTC 2.6 s beyond its drift, VL clear -- the cell's slower oscillator or a moment's
stop, not yet told apart. The card's log of that night also gave ADR 0026's delta its first
board figures: about 190 redraws a day, 135 for IAQ, 8 full, 13 late BSEC calls, against
921-1,568, 884-1,494, 44-74 and 167-292 before. Still owed (`board_notes.md`, open item "Time from the network
on the board (phase 4f)"): a day and another temperature, a cold boot after `rtc_stop`, the
chip's marking, the autumn change; a default delay of ~995 ms is the owner's to choose.

## Phase 4g: MQTT on the board

Phase 4g on branch `phase-4g-board-mqtt` (ADR 0033): MQTT on the board.
`platform/esp32_t5s3/adp_mqtt.c` is `port_telemetry` over esp-mqtt (ESP-IDF 5.5's, Apache-2.0).
Its source showed what its header did not: every call into a client takes the client's lock,
`esp_mqtt_client_enqueue()` included, and esp-mqtt's task holds that lock while it waits for the
network -- the name lookup, the TCP handshake, the CONNACK, a write into a dead link, up to
its network timeout each. So the event loop calls none of it: `publish()` and `subscribe()`
copy into a ring of 16 slots in PSRAM, `connect()` and `disconnect()` record what is asked,
and a task of the adapter's own (`hac_mqtt`, 6 KB, priority 4, core 0) alone calls esp-mqtt --
`esp_mqtt_client_enqueue()` with `store` set, never `esp_mqtt_client_publish()`;
`subscribe_single()`; a client made, started, stopped and destroyed per session, its
reconnection off, its outbox bounded at 4 KB (QoS 1 waits there for PUBACK, internal RAM), so
nothing of one session is resent in the next. The ring's indices move under a spinlock, a slot
is filled and emptied outside it. esp-mqtt's events (on its task, pinned to core 0 by
`sdkconfig.defaults`) set the session's state and fill an inbox of 8, and wake the loop
(`event_loop_post_network()`); clients are numbered, and an event from one let go changes
nothing. With `port_net` given, `connect()` needs the link and a session whose network went is
over at the next call. Decisions in `adp_mqtt_pure.c`, tested on the host
(`tests/unit/test_adp_mqtt_pure.c`: the URI, the rings, a message in pieces cut at 256, the
session and what the task does next); numbers in `adp_mqtt_limits.h`. Plain MQTT on the LAN:
`mqtts://` refused, esp-mqtt's TLS and websocket transports off (`adp_mqtt.c` refuses an
sdkconfig with them); the ADR has what TLS would cost (an Mbed TLS session in internal RAM) and
what the owner accepts without it (the password in clear text on the LAN). Configuration:
`CONFIG_HAC_MQTT_BROKER_URI`, `_USER`, `_PASSWORD`, `_TOPIC_PREFIX` (`homeair`) in
`components/hac_platform/Kconfig`, set in `sdkconfig.credentials`, checked by
`cmake/credentials_idf.cmake` with the network's; empty broker, no MQTT and nothing of it
linked. `main.c`'s `start_telemetry()`: device id from the MAC, the discovery's device "Home
Air Monitor", model "LILYGO T5 4.7" e-Paper S3", hardware version the silkscreen's, software
version the app description's; the reporter goes to the event loop, so the status bar and the
diagnostics screen show the board's link (ADR 0031). The event loop logs `published in the
hour` (state, heartbeats, discovery, sessions, lost, refused) -- the card keeps INFO. Console
`mqtt`: state, broker, user, published, acknowledged, refused, discarded, queued messages and
bytes, esp-mqtt's outbox, attempts and failures, the event loop's longest call into the port,
both stacks. Test app: the `port_telemetry` contract against the owner's broker, over the
station the `port_net` case shares (`tests/contract/esp32/test_station.c`), client
`contract-<MAC>` under `hac-contract/board-<MAC>`, the drop exercised by taking the station
down, `stall` not exercised, run on core 1 at the event loop's priority; IGNORED without a
broker. Weighed and not made: a port change for "the attempt is over" (ADR 0030's amendment).
Measured in the build, network and broker against network alone: static internal RAM +3,904
bytes, image +124,500 (1.36 MB, 33 % of the partition) -- 54 KB of it Mbed TLS's TLS layer,
linked by esp-tls under the plain TCP transport and never run. Verified on the host (unit,
ASan); the firmware, its BSEC variant and the test app in both variants build from
regenerated sdkconfigs, and the firmware and the test app with a dummy broker. On the board,
2026-10-22 (ELF `6211314dd...`, BSEC; a mosquitto 2.0.21 on a Raspberry Pi Zero W with users
and an ACL, `192.168.1.141`): the first session at the first attempt, `online` and nine
configs; MQTT costs about 10 KB of internal RAM with a session (51,799 free), under the
estimate; the event loop's longest call into the port 138-204 us; stacks with margin
(esp-mqtt's 4,700 free, the adapter's 3,256); a broker restart recovered in 15 s, 10 of them
the reporter's connect timeout on an attempt esp-mqtt knew had failed -- the weighed port
change's first board figure; a `restart` left the will (`status` offline, then online 12 s
later). Still owed (`board_notes.md`, open item "MQTT on the board (phase 4g)"): Home
Assistant on that broker, its restart, Wi-Fi gone for an hour, a day unattended with HA's
long-term statistics -- requirements 16's acceptance. The test app passed on the board
(`11 Tests 0 Failures`, 45 `port_telemetry` checks, its drop and will exercised by taking the
station down) once its runner waited for the station to stop before asking it up again.

## Changes of screen, and the vendor's full refresh

On branch `ui-screen-change-full-refresh` (ADR 0034), at the owner's request after watching the
board: a change of screen -- a tap, or the diagnostics screen's timeout -- is a full refresh,
always, held by neither the partial-refresh budget nor the panel's minimum full-refresh interval
(a guard, not a measurement); a whole new screen drawn partially kept the old one's outlines and
read badly. It resets the budget; a tap now costs about 3.3 s to the new screen and a late BSEC
call. `UPDATE_POLICY_MOST_PARTIALS_PER_BUDGET` stays, binding nothing at the sensors' pace. And the
diagnostics screen's title no longer carries the bar's link word -- the MQTT line says the same --
nor compares the held link, so its network lines are all as of the drawing and a redraw is never
due for something it does not draw. Verified on the host; not yet seen on the board
(`board_notes.md`, open item "A change of screen as a full refresh").

On the same branch (ADR 0035), after the owner compared LILYGO's firmware on the panel -- about
2 s, eight quick flashes, no trace -- with ours: a full refresh is now the vendor's sequence,
through EPDiy. Its clear (`BOARD_EPD_CLEAR_*`: 4 cycles of 4 pushes towards black and 4 towards
white, rows driven 50 us, from LilyGo-EPD47's `epd_clear()` -- numbers only, that code is GPL-3.0)
is a loop over EPDiy's `epd_push_pixels()` in `adp_display.c`, replacing EPDiy's 66-push
`epd_clear()` -- 1,214 ms on the board against 2,456 -- then `MODE_EPDIY_WHITE_TO_GL16`, the
vendor's fifteen darkening frames: a full refresh about 1.8 s, a change of screen 1.85 s, against
3.4 s before. Partial refreshes no longer use GL16: GL16 re-drives an unchanged grey (L -> L,
towards black and back) in every row and column a partial touches, and the static greys beside a
changed digit went lighter in patches -- with GL16 after the clear too, less. They use a mode of
this project's, "through white" (`platform/esp32_t5s3/epd_white_path.c`, pure, tested on the host,
added to EPDiy's waveform at boot under type `0x12`): a changed pixel whitened in GL16's lightening
phases and darkened in WHITE_TO_GL16's, an unchanged one never driven -- every grey by one path
(ADR 0035, both amendments). Seen on the board 2026-10-22: the owner likes it -- no serious
artifact, only the expected trace around a vanished black digit; partial draws as long as GL16's to
the millisecond, a change of screen 1,844-1,865 ms. Still to see: a day of it, greys a partial
redraws often, ghosting against the budget (`board_notes.md`, open item "The vendor's full
refresh").

## The card as a USB disk, and firmware from the card

On branch `usb-msc-mode` (ADR 0036), at the owner's request: the card as a USB disk. The
board's USB-C is the S3's own USB, whose one internal PHY serves USB-Serial-JTAG -- console,
log, esptool's COM17 -- or USB-OTG, never both. `usb_disk` at the console, or the button (IO21,
its first use) held 2 s, lends the card: the card's task writes the ring's log lines out, closes
the files, `adp_sd_lend()` unmounts FATFS and brings the card up for its sectors alone, and 300
ms after the console's answer `platform/esp32_t5s3/usb_disk.c` takes the PHY for USB-OTG
(`usb_new_phy()`) and starts TinyUSB's mass storage over the whole card, writable; the card's
task runs `tud_task_ext()` in place of its own wait, so the card keeps one owner. It ends --
`usb_disk_pure.c`, tested on the host -- when the host ejects (SCSI START STOP UNIT, LoEj), the
button is pressed, no host configures it in 30 s, a host is gone 3 s, the bus is suspended 10 s,
or the card fails; then `tusb_deinit()`, the PHY back to USB-Serial-JTAG without a reset, the
card mounted loudly, new `_N` files. Meanwhile rows are dropped and counted and the log stays in
its ring; the screen says nothing. Not TinyUSB with a CDC port all the time: that would lose the
ROM's and the panic handler's output, JTAG and esptool's reset. TinyUSB directly
(`espressif/tinyusb` 0.21.0~2, MIT, pinned), not `esp_tinyusb`, whose mass storage owns FATFS
and may format; this project's own `tusb_config.h`. The PHY's selection is in an RTC register
a software reset keeps: a reboot while lent comes back with no early log on COM17 until the
console starts; RST always recovers. Measured in the build against `main`: static internal RAM
+5,536 bytes, image +25,556. Firmware through the disk is not built: ADR 0036's "For later" has
what it needs (the OTA slots exist; a rollback bootloader; `ota_data_initial.bin` in every
esptool flash once an update ran). Verified on the host; the firmware, its BSEC variant, the
test app and the slideshow build. On the board, 2026-10-23: a session by the button, the PC
reading 2.8 MB, the PHY back and the card mounted, no reset; with YAT attached, YAT reopening
COM17 afterwards resets the chip (a host-asked USB reset the S3 cannot refuse), often followed
by the known brownout at `PWR_EN`'s rise -- close YAT first (`board_notes.md`, open item "The
card as a USB disk on the board", with what is still to see).

On the same branch (ADR 0037), at the owner's request: firmware from the card. `home_air_monitor.bin`
-- the build's own image -- in the card's root is found at every mount (boot, `sd_mount`, the
minute's, after a USB disk session), written into the OTA slot not running
(`apps/firmware_esp32/main/fw_update.c`, erased as it is written), verified by ESP-IDF, deleted,
made the boot slot, and the board restarts into it. **No version check**: any image of this
project for this chip that fits installs, older ones too; another project's, not an image, or one
that fails verification is renamed `.rejected` (`fw_image.c`, pure, tested on the host). Rollback:
`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, so a **new bootloader**; the new image confirms itself at
its first frame, one that resets before that is rolled back. From now on every esptool flash
carries `ota_data_initial.bin` at 0xf000 (as `flash_args` does): after an update the board boots
`ota_1`, and an app written to 0x20000 alone would never boot. Versions stay `git describe` (no
tags yet; ADR 0037 proposes `vMAJOR.MINOR.PATCH` tags at merges). Console `fw`. Measured in the
build: image +18,436 bytes, static internal RAM +392, bootloader 21,024 bytes. Verified on the
host; the firmware and its BSEC variant build from regenerated sdkconfigs. On the board,
2026-10-23: an update through the USB disk installed in 19.4 s (5-10 estimated), restarted and
confirmed itself at its first frame; the slideshow's image was refused and renamed; an image from
esptool reads `valid`, not `flashed` -- the bootloader writes `otadata` itself; the card's task
fell to 1,304 bytes of stack after the refusal (`board_notes.md`, open item "Firmware from the
card on the board"). The same day the access point went twice: the bar's word followed each change
a minute late, a WPA3 PMKID the restarted access point no longer knew cost a backoff step at each
return, and the broker reset every CONNECT for two minutes after the first (open items "Wi-Fi on
the board" and "MQTT on the board").

## The diagnostics screen a developer's, and the update's progress

On branch `usb-card-updates-and-live-diagnostics` (ADR 0038), at the owner's request after watching an outage:
the diagnostics screen is a developer's. Its content redraws are partial without a count limit
(`update_policy_evaluate_partial_content()`: past the budget and former bound too, then one per
sensor cycle -- at once since its amendment, below); entering and returning home stay full and
start the budget over (ADR 0034). It goes home after five minutes untouched, not one, and its
network lines redraw as they change -- the Wi-Fi's and the session's states, the address, `sent`,
`last`, the refusals -- then all but the signal. Verified on the host (`test_update_policy`,
`test_screen_controller`, `test_diagnostics_view`, `simulator_link_flapping`, `simulator_taps`);
the owner confirmed the BSEC firmware works on the board on 2026-10-23, without a detailed log.

Firmware updates now have a modal progress screen and touch lock (ADR 0039): the card's
updater reports stages and byte counts, waiting for the pump's display attempt
before the next flash operation. The pump starts before the card. Entry is full; progress
is partial at ten-percent milestones and stage changes. Errors unlock touch and return
home by tap or after ten seconds. Host tests and the BSEC build pass; the owner confirmed
the update screen and touch lock work on the board with build `b358b13` on 2026-10-23.
No detailed log or timing accompanied that confirmation. Its first installation uses
the old updater; copy an image again after installing it to exercise the screen.

## The battery gauge, and the diagnostics screen live

Ahead of phase 5, branch `phase-5-battery-gauge` (ADR 0040), at the owner's request: a percentage
in the status bar, so that a real cell can be run down and timed. `core/app/battery_gauge.c`: a
table of voltages the composition passes in (`board_battery.c`, an ESTIMATE), the median of five
bursts 12 s apart, a two-point step; above 4.4 V or below 2.5 V not a cell, and the bar keeps its
`n/a` -- USB alone, by the schematic. `update_policy` redraws past 5 points, reason `battery`. A
hook on the event loop and a plain function, no port; `battery: sample` once a minute for the card's
log; `vbat` over the same reader. No MQTT key, no cut-off, the simulator's bar still `n/a`. Verified
on the host; the firmware, the test app and the slideshow build. What to measure and solder before
phase 5's plan is rewritten: `docs/hardware/phase-5-bench-plan.md`. On the board, 2026-11-08: the
first image overflowed the main task's stack (ESP-IDF's 3,584 bytes) in EPDiy's init, an inline
set-up having grown app_main's frame by 128 bytes, and the bootloader rolled it back; the second
logged 72 bytes to spare, so the main task has 6,144 since -- freed when app_main returns, about
2 s in -- 2,608 bytes to spare on the board (2026-11-09). The gauge on a cell alone: 4,230 to
3,940 mV in 54 minutes,
ADC2 never refused beside Wi-Fi and MQTT; with USB it reads the charger's voltage. The card's 24
days (`board_notes.md`): sixteen unattended without a crash, a watchdog or a Wi-Fi loss, the RTC's
drift -20.85 ppm, and one power cut that cost the RTC 24 minutes with VL clear.

On the same branch (ADR 0041), at the owner's request: the diagnostics screen shows the devices
beside the sensors that no sensor manager drives -- a `touch` and an `rtc` line under the sources,
in their columns: state (`starting`, `running`, `asleep`, `missing`, `no time`), failures since
boot, and the touch controller's bus address or the RTC's drift against SNTP. The core keeps the
words (`diag_touch_t`, `diag_rtc_t` in `diag_facts_t`); the board's composition the facts --
`adp_input_health()`, which never waits for the controller's lock, and `wall_clock.c`'s RTC health,
the boot's verdict and every write's (`time_set`, `rtc_stop`, SNTP's). The battery took the last
line's left, `Battery 74 % 3976 mV`; the clock moved to the title's middle, as the three do not fit
one line. The simulator has neither device and draws no line for them. Verified on the host; the
firmware, its BSEC variant, the test app and the slideshow build. Not yet seen on the board.

On the same branch, ADR 0038 amended at the owner's request: the diagnostics screen is live,
nothing saved on it. Its content redraws go out at once, no longer held to a sensor cycle
(`update_policy_evaluate_partial_content()`; on a panel without partials the minimum full-refresh
interval still holds); `diag_view_equal()` compares everything drawn, the Wi-Fi's signal and the
battery's millivolts included; and while it is up `screen_controller_tick()` wakes both loops every
second (`SCREEN_CONTROLLER_LOOK_MS`), so a change another task makes reaches the glass
within a second and a partial refresh. A redraw every 5-10 s or so while it is up; more BSEC late
calls during a visit. Verified on the host. On the board, 2026-11-09 (ELF `b07c2bef5...`, installed
from the card): an 80 s visit made 18 partial redraws, 272-323 ms each -- the signal's digits, `sent`,
the millivolts, the clock's source when SNTP answered -- none making BSEC's call late; the lines by
eye not yet reported (`board_notes.md`, open item "Touch, RTC and battery on the diagnostics
screen").

## The power probe

Ahead of phase 5, branch `phase-5-power-probe` (ADR 0042), at the owner's request: the bench
is one recording. A probe image (`CONFIG_HAC_POWER_PROBE`, overlay `sdkconfig.power_probe`)
runs, at a power-on with the cell connected through a Power Profiler Kit II, the usual
firmware for 5 minutes, then restarts into a program of every state and action the firmware
could use -- awake, sensors measuring, automatic light sleep (`esp_pm`), Wi-Fi in two power
saves, an MQTT session, the rail down, each action alone five times, a report from cold,
ten rail rises, light and deep sleeps, the RTC's CLKOUT off, the touch awake, the card out
-- each marked on four header pins (`board_markers.c`: window, step pulses, panel, radio;
the display, Wi-Fi and MQTT adapters raise the last two) and logged to the card; deep sleeps
carry it on through RTC memory, NVS records its end, and every other boot is the usual
firmware. The rail is lowered by writing the 74HCT4094 itself (`board_power_switched_3v3()`),
EPDiy keeping PWR_EN set. `pcf8563_clkout()`: the RTC's CLKOUT has run at 32.768 kHz since
power-on, never switched off. The bench plan (`docs/hardware/phase-5-bench-plan.md`) was
rewritten around it; the first readings: `Q3` does not bypass the charger, on USB the gauge
cannot tell a full cell from none (G1, two resistors, is the answer), the cells are bare
18650s, the RTC is a BM8563 whose backup cell holds for days. Verified on the host; the
probe image, the firmware, its BSEC variant and the test app build. First run on the
board 2026-12-19 (`board_notes.md`, open item "The power probe on the board"): the usual
firmware 133.8 mA on a cell, about 19 hours; the rail 64 mA of it, the CPU awake 36, the
SCD41's periodic measurement about 13, Wi-Fi 10.6, the touch controller 5; light sleep with
the rail down 2.7 mA; automatic light sleep 35 mA off; a report from cold 325 mC, what 48 s
associated costs. With the rail down, awake or in deep sleep, about 37 mA still flows -- a
back-feed of the rail's domain, read, not proven -- so deep sleep's floor read 39 mA. A second
program (ADR 0042, amendment), run 2026-12-21: the back-feed is the panel's CKV, STH and CKH --
driven low, 32.5 mA less and the rail truly down; deep sleep's floor then about 1.1 mA, light
sleep's 3; the SCD41's periodic measurement 13.4 mA; a battery wake's measurement with the
sensors on the rail 464 mC. And a rail raised after its domain has really been down resets the
chip, 11 times in 12 on the bench: the back-feed had kept it charged. A gentle rise, or bulk
capacitance on `VDD3V3`, comes before any battery mode that lowers the rail; the run looped on
those resets, each a power-on that starts a run (ADR 0042, second amendment). A third program,
run 2026-12-22 after the owner's rework -- 100 uF on `VDD3V3`, the sensors moved there: 30 rises
of a rail really down, not one reset (11 in 12 before); pre-charging it through CKV/STH/CKH gains
nothing and draws ~100 mA through three pads, so not used; a battery wake's measurement with the
rail down 93 mC against 464 with it; deep sleep's floor 0.81 mA, 0.68 with the SCD41 powered
down. A probe run now survives a power-on reset (its record mirrored in NVS), and a fault at the
boot into a step runs that step again (ADR 0042, third amendment).

## Phase 5's plan

Phase 5's plan (`docs/phase-5-plan.md`, 2026-12-22): branches 5a to 5g -- USB sensed and the
rail down when idle; `app_core`; what survives a reboot (`port_storage`, `persisted_state_t`,
BSEC's state, the clock across deep sleep); the battery cycle in the simulator; the battery
mode on the board; low battery and the cut-off; acceptance on a cell -- and the owner's
decisions P1 to P10, all taken as recommended on 2026-12-22, the heartbeat hourly.

## Phase 5a: USB sensed, the rail down when idle

Phase 5a on branch `phase-5a-usb-sense-rail` (ADR 0043): `ports/port_power.h` -- `source()`
(USB, battery, unknown) and `battery_mv()` -- over G1 and the cell's divider on the board
(`adp_power.c`), over `--power usb|battery:<mv>` in the simulator (`adp_power_sim.c`), its contract
on both with eight broken wrappers caught; `core/app/power_status.c` fills the reading's
`power_source` (replacing `charging`), percentage and millivolts. On USB the bar says "USB", and
the battery's percentage takes no part in `update_policy` there. On this unit
(`BOARD_SENSORS_ON_VDD3V3`) the switched rail is down between flushes: the panel's lines held low
as plain GPIOs, their routing kept and given back after the rise and 50 ms, EPDiy never re-run.
CLKOUT off at every boot. Verified on the host (ASan included); the firmware, its BSEC variant,
the probe image and the test app build. On the board, 2026-12-22 (ELF `d099f5fb3...`, five boots,
one recorded on the cell): the source right at every boot, 27 rises of the rail in 11.6 minutes
each matched to a flush, no reset; the usual firmware 78.5 mA on the cell against 133.8 before,
about 32 hours on 2,500 mAh; the test app `12 Tests 0 Failures`, the `port_power` contract
against G1 and the divider; USB pulled and plugged eight times while running, no reset, the glass
unchanged by eye. Found there and fixed: after an unplug the bar showed the charger's 100 % for a
minute, the gauge's median still holding USB's bursts -- a change of source now starts the gauge
over, seen to work on the board. Seen too: the rail's settle held the event loop about 60 ms
longer per redraw, more BSEC late calls; so the rail now rises as a redraw is decided (ADR 0043,
amended: the event loop's `around_redraw` hook, `adp_display_rail_prepare()`), the pump waiting
only a 15 ms inrush and the rest of the settling passing while the frame renders. Seen on the
board the same day: 100 ms from the decision to the flush, against 138 and 81 before phase 5a.
A BSEC call that a redraw makes late is late by 40 ms less, but none is back on time. Most such
calls are the event loop's timing: in 10 of the card's 40, a partial redraw was decided 1-34 ms
before BSEC's call was due. So, at the owner's request, a partial redraw now waits for a sensor due
within `BOARD_EPD_REDRAW_HOLD_MS`, 500 ms in all, before it goes out (ADR 0043, second amendment;
`core/app/redraw_hold.c` since phase 5b, pure, tested on the host); full refreshes, taps and an
update's progress never wait; `held_ms` on the `decision` line. Seen on the board the
same day, 3.3 hours: no BSEC call made late by any of 191 partial refreshes, against 22 of 330
before. And the partial-refresh budget is 10 again, partial refreshes past it stopping at 20
(ADR 0019, amendment): the owner saw the artifacts that a budget of 20 had accepted -- a full
refresh comes by count alone, up to 4.5 hours apart in the card's log. At most 11 partials at the
sensors' pace; about twice the full refreshes, an estimated 40 a day. Seen on the board for 3.2
hours: nine full refreshes for it, eight of them while the room was aired. Still owed
(`board_notes.md`, open items "USB sensed and the rail down" and "The vendor's full refresh"): the
glass by eye with that budget, a day on USB, the heat against a reference.

## How a redraw ends

On branch `event-loop-fixes` (ADR 0044), after a review of the code: a redraw ends in one of
three ways -- on the glass, there already, or failed -- and only a failure is tried again. A
picture the glass shows already is done (`update_policy_already_shown()`), where it used to be
taken for a failure and held taps for up to a minute. After a failed flush the next refresh is
full, since EPDiy takes even a failed frame into its model of the glass. An updated firmware is
confirmed only by a frame that reached the glass (`first_frame_shown`); the radio still starts
after the first redraw whatever came of it (`after_first_frame`). The firmware's event loop has a
host test: `tests/unit/test_event_loop.c`, over a fake FreeRTOS in virtual time
(`tests/support/fake_rtos/`). Verified on the host. On the board the same day (ELF
`c3aa1b648...`, installed from the card) the update confirmed itself once its first frame was on the
glass, the radio started after it, and timing and memory stayed as they were. Neither of the other
two endings has come up there, in that log of 72 s or in the 26,913 redraws of the card's
(`board_notes.md`, open item "How a redraw ends").

## Reliability fixes

On branch `reliability-fixes`, from the same review: an MQTT session has worked once it has
held a minute, so sessions that drop young back off, 5 s doubling to 120 s, where a broker
that took every one and ended it was tried again at once, without end (ADR 0030, amendment of
2026-12-22); the RTC write's 30 ms spin is bounded by the monotonic clock, since SNTP or
`time_set` may set the system time back under it (ADR 0023); a console request that timed out
no longer leaves its answer to the next one, and a line logged while the log's hook goes in no
longer calls a null pointer (ADR 0024); a log line cut at 255 characters ends in `...`; the
simulator and the slideshow refuse a number they cannot read whole
(`platform/host/host_args.c`). The card's task, the log's hook and `adp_log.c` have host tests
(`tests/unit/test_card_writer.c`, `test_log_tee.c`, `test_adp_log.c`). Verified on the host. On
the board the same day (ELF `61826ed57...`, installed from the card) 80 minutes went as before,
the hourly sync's write landing 1 ms from its second; a dropped session is still to see there
(`board_notes.md`, open item "The reliability fixes on the board").

## The watchdog

On branch `firmware-watchdog` (ADR 0045), from the same review: a firmware that hangs restarts.
`apps/firmware_esp32/main/hang_watch.c` tells ESP-IDF's task watchdog to panic and has the event
loop give it a sign of life at every pass, at most 10 s apart; 30 s without one restart the
board, from `app_main()` on, and an update that has not confirmed itself is rolled back by that.
Set at run time, so the images without an event loop keep ESP-IDF's defaults; the card's,
touch, Wi-Fi and MQTT tasks are not watched, on purpose. An update from the card no longer
stops when its progress cannot be shown (ADR 0039 amended), and waits for an event loop that
does not answer once, 15 s. Console `hang` stops the loop on purpose, `hang update` the next
update before its first frame. `fw_update.c` has a host test, `tests/unit/test_fw_update.c`,
beside `test_hang_watch.c`. Verified on the host. On the board, 2026-12-23 (ELF
`c9eef5f88...`): `hang` restarted it 27 s later, and an update that hung before its first frame
was rolled back (`board_notes.md`, open item "A hung firmware restarts").

## One direction between the core's directories

On branch `core-layers` (ADR 0046), from the same review: the directories of `core/` no longer
depend on each other in circles. The framebuffer is in `core/frame/`, below the ports; the sensor
manager in `core/sensing/`, beside the recorder and the reporter that use it; the diagnostics
screen is handed facts of its own types, which `core/app/diagnostics_facts.c` reads out of the
three. `scripts/check_sources.sh` holds every include in `core/` to one order of the directories,
with a fixture. No behaviour changes: the golden frames are untouched, and the simulator's logs
and frames in four scenarios are byte for byte those of before. Verified on the host; the
firmware, its BSEC variant, the test app and the slideshow build. Not run on the board.

## Phase 5b: the loop in the core

Phase 5b on branch `phase-5b-app-core` (ADR 0047): one loop, in the core.
`core/app/app_core.c` does everything that is due -- the sensors, the reading's age, the
reporter, the link's hold, the screens, the redraw and how it ended -- and returns when to call
it again; `event_loop.c` and the simulator's loop only wait. A step takes no event: what happened
waits in its port, and a step too early changes nothing. It logs nothing: an observer tells each
composition, which words it (`loop_log.c`, `sim_log.c`), and hooks do the composition's work
inside a step. Both `main.c` files only compose; what was logic there has modules of its own
(`screen_facts.c`, `boot_report.c`, `boot_clock.c`; `sim_args.c`, `sim_sensors.c`,
`sim_telemetry.c`, `sim_panel.c`). `redraw_hold.c` is in `core/app/`: 500 ms on the board, none in
the simulator. Tests: `tests/unit/test_app_core.c`, and `tests/scenario/test_day.c`, days on a
fake clock. No behaviour changes: the simulator's output and frames, and the board's loop's log,
flushes and MQTT over a fake FreeRTOS, are those of before. `app_core_prepare_sleep()` comes with
5c and 5d. Verified on the host; the firmware, its BSEC variant, the probe and calibration images,
the test app and the slideshow build. On the board, 2026-12-23 (ELF `2435df3c4...`): two hours as
before, the boot's lines the same, `hang` restarted it, the loop's stack 272 bytes freer; taps and
USB pulled and plugged back as before too. Still to see: a day (`board_notes.md`, open item "The
core's loop on the board").

## One list of what the device measures

On branch `quantity-list` (ADR 0048), from the same review: one list of what the device measures,
`quantity_t` in `core/domain/measurement.h`, and a measurement of each by name and by number,
`air_sample_t`. The merge, ageing, both policies' statuses, the recordings, their replay and the
drivers loop over it; what is decided for each quantity is a table by it in the module that
decides. `air_reading_t` is the merged `air` and what the screens say of the device; the signal and
the uptime are the state message's own (`mqtt_state_t`). Adding PM2.5 as a trial took 41 lines in 21
files before and 16 in 8 after; `docs/architecture.md` 4.1 has the steps. No behaviour changes: the
golden frames, every MQTT message and the simulator's output in four scenarios are those of before.
Verified on the host; the firmware, its BSEC variant, the probe and calibration images, the test app
and the slideshow build. On the board, 2026-12-23 (the BSEC image of `e0fe120`, ELF `ac958fcba...`;
the owner's serial log, 82 minutes on USB, which begins 41 s after the boot and so does not name the
version): as before. No reset, no error; 1,914 rows and 68 state messages in the hour, none lost; 35
redraws, the partial ones 100 ms from the decision to the flush. The BME680 read 0.9 C above the
SCD41, more than usual; the BSEC source gives the same numbers with and without the branch, so it is
not the branch's (`board_notes.md`, open item "BSEC on the board").

## Cleanup

On branch `cleanup`, the last of the same review's. What was written twice is written once:
`hal_status_name()` and `refresh_mode_name()` beside their enums, the check of a telemetry
session beside its port, and the life of a file on a medium that may be missing, full or failing
in `core/recording/record_writer.c`, under both the recordings and the log. What nothing called
is gone, `port_display`'s `power` among it. The longest of the firmware's functions are steps
with names (`fw_update.c`) or a table (the console's commands), and `update_policy.c` is told
which kind of redraw it decides on, instead of two flags. What measures the board is in
`apps/firmware_esp32/main/bench/`. Comments say what holds now, `docs/architecture.md` shows the
tree as it is, and `CLAUDE.md` has what the review found as rules for new code, its history being
here. One behaviour changed: a card that fails the first read of an update leaves the file where
it is; it was renamed `.rejected` before, as if it were no firmware.

Verified on the host: the golden frames, every MQTT message and the simulator's output in four
scenarios are those of before, and so are the recordings, the log and the redraw decisions over
random histories. Eight faults put into the new code on purpose went unnoticed at first; there are
tests for them now. The firmware, its BSEC variant, the probe and calibration images, the test app
and the slideshow build.

On the board, 2026-12-23 (the BSEC image of `6056317`, ELF `1e32848a7...`; the card's log and the
owner's serial one, 7 and 46 minutes on USB): as before. The image before it installed it from the
card, then it installed itself again, which is the new `fw_update.c`; both times it confirmed itself
at its first frame. No reset but those asked for and no new warning; 50 redraws, all on the glass,
two taps in 1.9 s. Its log has the words of the image before it, but for the first line, which no
longer names a phase. The card's file has every line of the serial one, except those it reports as
held off and the last ones before a restart. In a third run, of ten minutes, the console's `help`
listed every command, `sd`, `rec`, `fw`, `mqtt`, `vbat` and `i2c_scan` answered, and a mistyped one
was refused. In a fourth, a copy of the image cut short was refused twice, after it was written, and
the board ran on. Not seen: an update that cannot be read.

## The clock's host test, and the board's log

On branch `review-leftovers`, the two points that the review's branches left over.

`net_time.c`, the clock from the network, has its host test (`tests/unit/test_net_time.c`), as the
firmware's other tasks have. The test plays ESP-IDF, the time server and the RTC's interrupt, and
compares the log's lines whole, since months of the card's logs are read by their names. Of 91
faults put into the file on purpose it notices 88; the other three are guards that another guard
doubles. It found nothing wrong with the code, and one thing with its comments: the RTC's alarm is
switched off to let INT go, not so that a later arming sees its edge.

`docs/hardware/board_notes.md` had grown to 294 KB, and every session loads it. The runs are in
`docs/hardware/board_log.md` now, word for word, an entry for each question. The notes are 45 KB of
what holds, written anew from those runs, with a list at the end of what is open, each item naming
its entries. Held against the runs, some of what the notes and the code's comments said was out of
date: where the sensors take their power, what the battery's node reads with USB in, how long a full
refresh takes, how much memory is left. Both say it as it is now. The ADRs and the notes above keep
what they were written with.

Verified on the host. The firmware is unchanged: the BSEC image's code and data, built from this
branch and from `main` before it, are the same to the byte but for the version and the build's time.
So that image's run on the board, under "Cleanup" above, is this branch's too.

## Phase 5c: BSEC every 300 s, and what it has learnt kept

On branch `phase-5c-persisted-state` (ADR 0049, 0050). BSEC runs in ultra-low-power mode on USB too,
the one mode for this sensor's life, so no redraw can make its call late any more. Between two of its
readings, 300 s apart, temperature and humidity keep the BME680's level and move with the SCD41,
which the sensor manager now does for any source slower than another beside it. A measurement that
failed is taken again 5 s later. What BSEC has learnt is saved in NVS every hour and given back after
a restart, with BSEC's own time going on by the wall clock, so that it judges the gap itself; a state
of another configuration, which BSEC would take without a word, is not used.

With that tolerance no sensor needs a redraw to wait for it, so the hold of phase 5a is gone:
`redraw_hold.c`, its 500 ms and the log's `held_ms`.

The plan had more in this branch: `port_storage`, `persisted_state_t`, the battery's two settings
and the monotonic clock across a deep sleep. None has a user before the board sleeps, so they are in
5d and 5e now.

Verified on the host: against Bosch's x86-64 library for simulated days, with restarts, long gaps, a
lost wall clock, damaged and foreign records; the simulator gives the same bytes as before it, since
its sources have one pace. On the owner's recordings the new numbers differ from BSEC's own every 3 s
by 0.04 C and 0.2 % on average, and there would be half the redraws. Faults put into the sensor
manager and the BSEC source on purpose were all noticed but two, both guards against what the library
could not be made to do. The board's first two hours, a restart among them, were as expected
(`board_log.md`, "BSEC every 300 s, its state kept"); an update, a power cut and a day are to come.

## The SCD41's warm-up

On branch `scd41-warmup` (ADR 0015, amended). Found in the first log of phase 5c: after a start the
SCD41's temperature is off by up to a degree and its humidity by 3 %, for minutes, and since that
phase both move the number on the screen. The one warm-up of 60 s is two now: CO2 keeps it,
temperature and humidity wait 8 minutes, measured on 14 recorded starts (`board_log.md`, "The
SCD41's warm-up"). Verified on the host, and on the board after an update from the card; a start
from cold is still to come.

The same log had something else, which phase 5c brought and this branch leaves: BSEC's first reading
after every start is wrong for five minutes, in temperature, humidity and IAQ. Bosch's library does
the same on the host (`board_log.md`, "BSEC every 300 s, its state kept"; ADR 0049, amended). On a
battery, as planned until now, every reading would be such a one.

## BSEC's first reading after a start

On branch `bsec-first-reading` (ADR 0049, amended). The reading that was wrong for five minutes after
every start: temperature and humidity come now from the measurement before the burst that conditions
the heater, and gas resistance and IAQ wait for the second reading. The note above has one thing
wrong: Bosch's library does the same to temperature and humidity, but not to IAQ, which the sensor's
own gas resistance moves (`board_log.md`, "BSEC's first reading after a start").

The host's room now warms the sensor and raises its gas after a burst, as the board does, and with
that the library's accuracy goes the way the board's went: 15 minutes at a fresh start, `medium` and
then `high` after a restart. For the battery mode it was tried on the host that BSEC goes on with its
whole instance kept through a sleep, where its state would start it anew at every wake.

Verified on the host: the tests failed before the change, and nine faults put into it on purpose were
all noticed. On the board, at an update from the card, the first reading was 0.03 C from what the
SCD41's movement since the last one gave. The run showed one thing more: each restart shifts IAQ's
scale, there by 20 points, and fourteen hours later it had not come back.

## Phase 5d, first half: a deep sleep, in the simulator

On branch `phase-5d-sleep-in-the-simulator` (ADR 0051). What a battery's board will need between
two measurements: a place for what outlives the RAM, `port_storage`, over NVS and RTC memory on the
board and a file on the PC; a block with what each module goes on with; the core's word whether the
device may sleep and until when; and a wake that takes it all up again. The sensors' sources go
through a sleep without starting their parts over, BSEC with its whole instance. The picture stays on
the glass while the display's driver forgets it, so the core draws the last frame again before its
first partial refresh.

The simulator sleeps with `--power battery:<mv> --deep-sleep`: the chip's memory is filled with
rubbish and set up again on the virtual clock. A day of 288 sleeps over the real drivers and the
device models gives the same readings, redraws and pictures, bit for bit, as the same day without
one.

Nothing of it runs in the firmware yet but BSEC's hourly record, which moved from `board_nvs.c` to
the new port's adapter, under the same name in NVS. The board does not sleep: that is phase 5e.

Verified on the host: without `--deep-sleep` the simulator gives the same bytes as before the branch,
frames and MQTT messages too. Faults put in on purpose, each kept part forgotten in turn among them,
were noticed, but for two fields of BSEC's source: a count for its log, and a value that no sleep
can come in the middle of. The firmware builds in all
its variants; no run on the board, whose contract suites for storage and sensors have new cases.

## Phase 5d, second half: the battery's policy, in the simulator

On branch `phase-5d-battery-policy` (ADR 0052). What the device does with the few seconds it is awake:
the owner's two settings, the interval and the dynamic mode; the modes of the supply, down to a cell
that is left alone; a measurement a minute while CO2 is on the move; the SCD41's quick looks at
temperature and humidity; a session per report, with the network up for it alone; and one wake for
whatever is due together. The simulator is that device with `--power battery` or `--power profile`,
and prints what a day costs by the energy model, a table of ESTIMATES from the power probe's
recordings.

On the owner's 32 whole recorded days the measurements and what they miss are the plan's. The reports
are not: 107 a day where it had reckoned with some 30, which takes six days off the cell's eight weeks. The
deltas stay as decided, USB's; the ADR has what wider ones would give.

The recordings also found a mistake of the simulator's own: a recording replayed as an SCD41 had no
looks, since its capabilities were set after its calls were.

Verified on the host: on USB the simulator gives the same bytes as before the branch, frames and MQTT
messages too, and the day awake and asleep is still the same to the bit, now with reports in it. Some
140 faults were put into the new code on purpose, and those that nothing noticed at first got a test
or lost the line. The firmware builds in all its variants and does nothing new: it gives the core no
storage, so a battery there is used as USB is until phase 5e. The contract suites for the sensors and
the telemetry have new cases for the board.

## Phase 5e, the part without the board: the battery mode

On branch `phase-5e-battery-on-the-board` (ADR 0053). What 5d has in the simulator, for the board: a
deep sleep with its pads held and three things that end it, a clock that goes on through it, a boot
that knows whether it is a wake and sets up only what that wake needs, light sleep while the SCD41
measures, the card written once before each sleep in the file of the wake before, a join straight to
the last access point, and the owner's two settings at the console. Two of ESP-IDF's checks no longer
run at a wake, and the power probe has a fourth program to say what is left.

Three things were found while it was written. The SCD41 counts single shots for its self-calibration's
week, so another interval than five minutes needs other periods. The RTC's tick is stamped with
esp_timer's time, which is `now_ms()` only until the first sleep. And a sleep in the middle of the
RTC's hourly measurement would have left its alarm holding INT low.

Verified on the host: on USB the simulator gives the same bytes as before the branch; some 90 faults
put into the new code on purpose were noticed, or got a test. The firmware builds in all its variants.
Little of what is new can be seen anywhere but on the board: the pads, the wake sources, light sleep, the
late start of EPDiy and the times. The settings from Home Assistant are left for after that.

On the board, 2026-12-24: the fourth recording has a wake at 0.11 s and 4.7 mC where it was 0.8 s and
44-47, 7.1 with a look, and deep sleep at 0.39-0.42 mA where it had been 0.81. So the dynamic mode is on by
default, and the owner's recorded days come to 60 on a cell by the model. The battery mode's own first run
kept its state through four sleeps and stayed in none: the button's pad has a pull-down of the RTC's, on
by default, which ended each at once. The fix has a test for the board, which passed there twice the same
day, and so did the test app's contracts but for one check of the telemetry's in the second run, whose
message came twice. esp-mqtt had sent it again of its own accord, which it no longer does; found and
verified on a PC, with the board's adapter over esp-mqtt built for ESP-IDF's Linux target. The battery
mode's third run then slept for an hour, 48 wakes and every one as designed, under the PPK2: 1.1 mA in
quiet air, 4.6 with somebody near, whose air moves a single shot's CO2 by more than the policy takes for
still. A redraw, a look and a report cost more than the energy model has.

The same day, by the owner's wish: a battery's reports wait for IAQ to move by 10 and not 5, which takes
the owner's recorded days from 108 reports to 85 and from 60 days on a cell to 64; and the home screen has
a sign while touch works, taken off before a deep sleep. On the host, on USB, the home screen's frames
differ from the ones before the branch in the sign's 48 by 48 pixels alone, the diagnostics screen's in its
line on touch, which the simulator had left empty, and the MQTT messages not at all. Nine faults put into
the sign on purpose were noticed. Both have run on the board since; there the sign was too loud, and is
now an outline in the status bar, whose title gave it the room: "Home Air".

After that hour the owner doubled what a battery takes for CO2 that has moved, 100 ppm for the extra
measurements and for the reports; the screen and USB keep 50. The recorded days have 74 reports and come to
67 days by the model, for CO2 that is off by over 100 ppm in Home Assistant 1.6 % of the time and not 0.7.
On USB the simulator's output and frames are the same bytes as before. Not run on the board yet.

The next image's first ten minutes, with a window open, showed one temperature for five of them and moved
with the SCD41 only from the tenth. A reset no longer stops an SCD41 that is measuring, so after one the
number moves from the first seconds; after a loss of power from the BME680's second reading, at five
minutes, for an error of 0.3 C in still air. On USB the simulator's lines are the same but for the sensor's own; on a
battery the looks begin five minutes sooner after a cold start. The faults put into the new code on
purpose were noticed. Not run on the board yet.

With it, by the owner's wish, the diagnostics screen and the log say what the shown temperature and
humidity do between two of the BME680's readings: wait for the SCD41, stand as just measured, or
follow it. The home screen, the MQTT messages and the recordings are the same bytes.

On a battery the shown temperature and humidity stood for five minutes, though the SCD41 was measured in
between whenever the room changed. They now move with each of its measurements, and none is added: on the
recorded days the temperature's error halves while the room changes, for three reports and five redraws a
day more, two thirds of a day of 67 by the model. Its single shots turned out to read four degrees less
than its periodic measurement, so the two are never compared, and the simulator's SCD41 does the same now.
A fault put into the new code led to an older one: a sensor whose interval was changed during a measurement,
and whose next one was due at once, was never told, so that USB plugged in during a single shot would have
left the SCD41 in single shots, back to back. On USB the simulator gives the same bytes. Not run on the board
yet.

The board, meanwhile, had shown what the change of the day before got wrong: 21.8 C for its first five minutes
where the BME680 had 23.9. An SCD41 that goes on through a reset was taken to have been warm for as long as it
had had its power, and this one had likely been started a minute before. What it owes now counts from the start
of its measurement, which the firmware notes in RTC memory. On USB the board has shown it since: the BME680's
number until the fifth minute, then a window opened followed minute by minute. On a battery it did so too, for
half an hour: there the SCD41 proved slower than the BME680, so that a fast airing leaves the number a degree off
either way for a few minutes. A night of six hours went the same way, 227 wakes without a reset, an error or a
report that failed, at some 1.7 mA by the measured charges. USB plugged in after it left CO2 an error for 13 s,
the bus most likely busy with the touch controller; that is left for a branch of its own. Mended before
that night, and seen so in it: USB pulled out during an airing threw the number back to the BME680's reading
from before it, 1.2 C in one step: it stands where it was now, until the next reading.

## The I2C bus shared fairly (after phase 5e)

A branch of its own, `i2c-bus-race`, for the error that the battery mode's night had left: USB plugged into a
sleeping board, and CO2 an error for 13 s. The touch task had the bus, lost its core to the start of the radio in
the middle of a transfer, and the SCD41's start gave up after 20 ms. Now a read goes in parts of 32 bytes, whoever
waits gets the bus between two of them, all drivers wait 200 ms, and a bus that stays another caller's is `busy`,
which is no sensor's failure (ADR 0011, amended; `board_log.md`, "The SCD41's start that failed at a USB plug").

The plan had been the parts and the longer wait. The adapter's test, the first to run `adp_i2c.c` itself on the
host, showed that parts alone change nothing: the reader takes the bus back before the other task has woken. The
port's contract has gained another caller, on the host and on the board.

The simulator's output on USB and on a battery and the MQTT messages are the same bytes as before. On the board the
contract held with another task on the real bus, and USB plugged into the sleeping board three times left no sensor
failed. Left to see: nothing of this; the stale mark that CO2 has for 5 s after such a plug is the owner's to decide.

## Phase 5f, the part without a cell run down: the cut-off

Begun on the 5e branch while its nights ran on the board. The mode for an empty cell was there since 5d,
and the device slept in it; but it went to sleep with the home screen on the glass, whose last readings would
have stood there for weeks like fresh ones, after a measurement and a report taken from the cell it had just
found empty. Now what is under way ends, nothing begins, one last frame says "Battery empty" and since when
there are no measurements, and only USB brings the device back; the button costs it a boot (ADR 0054).

The state message has the battery's percentage, its millivolts and the power source, with an entity each:
twelve configs a session where there were nine. They publish nothing by themselves. The log names each change
of the mode, and a change of screen says when it was the supply that asked for it, for which the simulator's
"(the diagnostics screen's timeout)" became "(timeout)".

On the host the empty cell is a scenario over the board's own drivers, a run from the command line and two
golden frames; of the faults put in on purpose the one that left the sign of touch on the last frame went
unnoticed, and has a check now. The frames of the other screens are the same bytes.

Two things about what comes after were the owner's. The SCD41 is sent to sleep with the board, a third of what
it draws then, and `init()` wakes a sensor that says nothing, whatever the last boot was. The other, a worn cell
that browns out and forgets that it was empty, waits for the run on a cell.

The test app's first run with it failed, and rightly: by its datasheet the sensor hears only a `wake_up`, but the
board's refuses any command, wakes by it, and answers the next. The driver took that answer for a sensor that
measures by itself, and waited for readings that nobody was taking, as it would have at the USB plug after a
cut-off. It asks twice now, and the host's model wakes as the board's sensor does. The second run passed, and
showed that the other devices' traffic and a scan of the bus leave the sensor asleep, so that a press of the
button does too.

Home Assistant shows the three entities rightly: on USB the battery unknown, 4,230 mV and `usb`, and with USB
pulled out 98 %, 4,182 mV and `battery`.

From a bench supply at 3.25 V the cut-off came when the simulator has it, and the button changed nothing on the
glass. But the board drew 1.6 mA in it, and not 0.27: under about 3.3 V its regulator, most likely, takes the rest
itself, which empties what is left of a cell in days. So the cell is empty at 3.5 V now, and low at 3.6, where it
had been 3.3 and 3.5. A second run had the cut-off at the new limit, at 0.27 mA, and a multimeter beside it: the
gauge was right within 4 mV, and the bench supply gave some 50 less than its setting. Not seen yet: a cell run down.

## A day on the battery

The battery mode's first whole day, 29 hours from the evening of 2026-12-25, with people about and seven airings:
1,102 wakes without a reset, an error or a report that failed. Nothing in the code changed; what it showed is in
`board_log.md`, "The battery mode on the board", and what it leaves to decide in `board_notes.md`.

Moving the shown temperature and humidity between two readings of the BME680 was worth it: at the first reading
of an airing the screen was 0.1 to 1.9 C off, where standing still it would have been 1.1 to 2.6. The 100 ppm
for CO2 that has moved did what it was chosen for, a fifth of the measurements and not half.

But the day cost some 2.3 mA by the charges known, where the recorded days the policy was chosen by come to 1.7:
it had more than twice their redraws, for CO2 above all, and a third more reports, most of them as soon as the policy lets
one follow another. The owner leaves those as they are for now. IAQ came out worse in the first reading of an
airing, and its accuracy fell to `low` for eight hours of the day.

Home Assistant has only part of that day. It runs on a PC that slept through most of it, and a state the broker has
replaced is gone: only the card has them all.

## Phase 5 reviewed

A review of 5a to 5f as merged, on 2026-12-25, and of its own findings once more. The battery mode held where it
had been looked at; what it got wrong was at its edges.

A panel that has died made a wake of every try to draw, one a minute: on the host a day of 1,445 redraws, and a
cell empty in two weeks for a glass that shows nothing. Now the tries slow down to one an hour on a battery, and
begin anew when somebody comes, by the button or with USB (ADR 0044, amended). The same panel under an update
installed from the card would have kept the board awake until the cell was flat and past its cut-off, waiting for
the frame that confirms the update; now it sleeps with the update unconfirmed. A card's task that could not be
made kept it awake for good as well, as if it were busy; it no longer does.

The button, held while a short wake was measuring, was left out of the sleep that followed: the longer somebody
pressed because nothing happened, the less did. It ends that sleep at once now, one time for a press. Held for
two seconds with USB out it lent the card to nobody for half a minute; now it says so and leaves the card alone
(ADR 0053, 0036, amended).

On a battery the log's sample lines were a wake late: each wake began with the readings of the one before, as if
they were new, and slept before the minute that would have brought its own. Now there each reading has one line,
as it comes; on USB it is the minute's, as before.

The energy model still had the power probe's charges, though the battery firmware had been recorded since. With
its own the owner's recorded days come to 49 and not 67, 56 without the looks (ADR 0052). Nothing about the
device changed with that: the days were always so many.

On USB the simulator's output, its frames and the MQTT messages are the same bytes, and on a battery all but the
charges. Each decision has a test on the host that failed without it; how `main.c` wires them was only read and
built. On the board since 2026-12-26, an hour and fifty minutes on a cell: the button, the log's lines and the
ordinary cycle as they should be (`board_log.md`, "The battery mode on the board"). A panel that dies was not
brought about, and stays with the host's tests.

## Phase 6 decided on paper: the home screen, the units, the languages

Documents only, 2026-12-25 to 27, at the owner's request ahead of the phase: `docs/phase-6-ui.md` has what was
decided, the mocks, what the code has for it and what it lacks, and an order of work.

Two trials on a copy of the tree said how flexible the screen is. White on black took six macros and broke the
golden frames alone. Temperature as the headline took two lines, and left CO2's "Moderate" standing beside it
with no test that minds: there is no layout to speak of, only the one screen.

The mocks changed the plan more than the talk did. The first had no place for an old reading's mark where the
temperature is large; so every reading now has the same four places in every layout. Units with decimals and that
mark took 8 px from the small numbers, and a long word for the air would take 13 px from CO2's.

On USB the bar can show about how full the cell is after all: the charger's voltage creeps up as it fills, by
four charges in the card's logs. Those logs also have a cell that was empty in three hours, four times, some 0.4 Ah
where every figure in days takes 2.5 (`board_log.md`, "The battery gauge on the board").

## Phase 5e, its rest: the settings from Home Assistant

The interval between measurements and the dynamic mode, as a number and a switch in Home Assistant (ADR 0055). A
command waits at the broker until the device's next session, and the device answers it with its state and takes
it off the broker.

Three things came up on the way. The console kept its own copy of the settings from the boot, so a change there
would have undone Home Assistant's; it hands over the one it changes now. What the broker keeps for a
subscription comes before its acknowledgement of anything published later, which MQTT does not promise and
a report's end depends on: `port_telemetry` promises it now, and its contract checks it. And mosquitto drops the
two new configs under the boards' ACL as it was, and acknowledges them: found by trying the ACL on a private
broker, before the board could be puzzled by it.

On the host, and with the simulator on a battery against mosquitto, a command left at the broker is taken at the
next report, answered, cleared, and the measurements go on at the new pace. The state message is some 30 bytes
longer, and a session's start has eighteen messages where it had fifteen. On USB the board
and a Home Assistant did all of it on 2026-12-27, and so did a command left for a battery's report, the same afternoon:
taken once, stored, cleared, and the measurements every ten minutes from then on (`board_log.md`, "The battery mode on
the board"). That run also had a report that failed, and what it says of a broker that does not answer is in
the open items.

## Phase 6, step 1: a theme and a layout

The home screen as it was, drawn from two tables: `theme_ordinary`, its inks, typefaces and marks, and
`home_layout_co2_large`, which reading stands where (ADR 0056). The view model lost its inks, and the word for how
good the air is became a part of its own reading. Nothing that is seen has changed: the ten golden frames, 800
frames of four simulator runs with their logs, and the MQTT messages are the same bytes.

The new test draws every layout in every theme and holds each reading to its place, whatever it says. It was seen to
fail for a cell too narrow, a rule through a place, a stale number as black as a fresh one, and for the fault that
the trials had found, CO2's word beside another headline.

## Phase 6, step 2: redraws by what the layout shows

`update_policy_evaluate()` is given the layout and compares only the quantities that it shows (ADR 0056's
amendment). Before, gas resistance changing its status beside a valid IAQ was a redraw that found its picture on
the glass: no flush, but a rise of the switched rail, 5 mC. A layout without pressure would have redrawn for the
weather all the same.

Nothing that is seen has changed, and in the four simulator runs nothing that is logged either: they have no gas
resistance that comes or goes beside an IAQ. The new cases of `test_update_policy.c` were seen to fail for a policy
that compares everything, for one that takes no notice of IAQ's place passing to gas resistance, and for a delta
bound to the wrong quantity. On the board such a redraw has not been seen yet (`board_notes.md`, open items, "A
redraw that draws the same picture"), and now there is one reason less for it.

## Phase 6, step 3: the home screen in icons

The screen that the mocks promised (ADR 0057): states as icons, the unit beside the name, the time and four icons
in the bar, no footer, and numbers of 200 and 88 px. Behind it text in UTF-8, fonts of any runs of characters, and a
generator for a theme's icons. The other two layouts, the units and the menu are the next step; the screen
is in English still, and a tap anywhere still opens the diagnostics.

What came up on the way:

- **The first frame on a battery** is drawn before the reporter's first step, and showed a crossed-out cloud, a
  device without telemetry. The first correction was wrong, and the test written for it said so.
- **A session per report needed two words more** than a kept one. "Online" was said of a device asleep, and "no broker"
  of a broker that had answered and was then lost.
- **CO2's word was judged on the raw number**, IAQ's on the rounded one: 799.6 ppm read "800" beside "Good". Both are
  judged as the screen shows them now.
- **The owner's look at the frames** found what the mocks had hidden: the "!" had grown into the cloud's outline, and
  so had the tick; the battery's bars kept 2 px from the wall above and 3 at the side, and square corners in a round
  one. All the icons were looked at again, eight times as large, and three pixels are now kept between any two parts.
- **A fifth icon**, what the device is to a PC, the owner's wish: a memory stick while the card is lent, USB on the
  serial port. ADR 0036 had left it for later.
- **The first evening on the panel**, 2026-12-27, changed three icons: the battery and Wi-Fi took a phone's shapes, and
  the drive became a memory stick. In the shorter battery the percentage's white outline left splinters of the bars, so
  the full part is one black piece and the digits are knocked out of it. Filled by fifths it cut a "68" into a "63", so
  it is filled by quarters, whose ends pass beside and between two digits.
- **The 16 px font is the same but for two characters**, "?" and "K", which take one pixel less: the generator's
  canvas had cut the old ones. The slideshow's captions are in it.

On the host: thirteen golden frames of the home screen, ten of them new pictures and three new readings; every other
screen's are the same bytes, and so are the MQTT messages. In four simulator runs, 882 redraws, there is not one
more or one fewer, nor another reason for any. The panel is driven 7 to 10 % longer for them, some 0.04 s a
redraw: larger digits have more rows, and the time, now at the top, is far from what changes with it. On the board
the first run had 42 refreshes and no error, and the owner accepted the second image by eye (`board_log.md`, "The home
screen in icons"); what an evening does not show is in `board_notes.md`, open items, under the same name.

## Phase 6, step 4: two more layouts, units, and the menu

What the home screen shows is chosen on the device (ADR 0058): "Home Air" opens a menu with a line for the layout and
one for each unit, every choice is one tap, and the diagnostics screen opens from its last line and from nowhere else.
The theme and the language get their lines with the steps that bring them.

What came up on the way:

- **A board as sold would have forgotten its look at each restart.** The core got its storage only together with the
  room for a deep sleep's state, which a board that never sleeps does not give. The two are apart now.
- **A tap made while the panel was driven** was taken for one on the screen that came after it. It had been so since
  phase 3g and hardly mattered, with two screens and a tap anywhere; in a menu it would have chosen something that
  nobody had seen. A tap counts for the screen that was on the glass when the finger came down.
- **"mmHg" touched the frame of its option** at 110 px, which the golden frame showed and no test did: options are
  130 px wide, and a test holds every word to its frame.
- **What a menu does on a battery** was the owner's question at the first image on the board. Left alone, it went home
  with the sign that touch works, and five seconds later a second redraw took that off; closed by a tap, it left the
  same five seconds for another, by accident. The first is one redraw now, and the second ten seconds by rule.
- **Each choice has a key of its own in the flash**, not a record of all of them: the theme and the language are still
  to come, and an older firmware is to read what it knows.

On the host: the thirteen golden frames of the home screen are the same bytes, and there are seven new ones, two
layouts, each with and without trouble, other units, and the menu before and after a choice. A simulator run without
a tap logs and publishes the same as before the core had its storage. Twenty-five faults were put in on purpose, and each was
found. On the board on 2026-12-27, by its log: `board_log.md`, "The menu, on USB and on a battery".

## Phase 5e, its rest: one pace on a battery

The interval and the dynamic mode, settings since 5d and in Home Assistant since the day before, are gone (ADR 0059). A
battery's device measures CO2 every five minutes and looks at temperature and humidity twice between two
measurements. The owner asked what 200 s, 10 and 15 minutes would give; played through the 32 recorded days, ten
minutes were worth four days of a cell's 49, fifteen one more, and each cost the reading some of its truth. That did
not pay for what the settings took: a letterbox at the broker, two entities, a record in flash, a console command,
and the SCD41's self-calibration told of each change.

- **It began as the revert of ADR 0055's commit**, and went on by hand through 5d's and 5e's part of the settings: some
  thousand lines fewer.
- **Looks that are always on found a gap**: the wake for one was made whether or not the source could look. Only the
  dynamic mode, off, had hidden it from the tests whose sources cannot.
- **The self-calibration's periods hold for five minutes alone**, and the pace is now a constant of the core. The
  composition compares the two when it is built, so that nobody changes the one without the other.

On the host the golden frames are the same bytes, and the MQTT messages but for `interval`, `dynamic` and the two
configs. A session's start is fifteen messages again. On the board the same night: 24 minutes on a battery at the new
pace, an opened window among them (`board_log.md`, "The battery mode on the board").

## Phase 6, before its fifth step: what the cloud says, and what a report carries

Three small things that a battery's evening on the glass had shown, one after the other (ADR 0052 and 0057, amended):

- **A report follows a CO2 measurement.** One that had been held for its four minutes went out at the next wake,
  whatever that was for, and one in ten carried CO2 100 to 200 s old. It now waits for the measurement, five minutes
  at the most, and the first one on a battery does not.
- **Three dots in the cloud** say that a number on the screen is newer than the last report's. The tick had stood
  beside numbers that Home Assistant did not have. A session on USB is drawn with the tick too: it says the same,
  and the full cloud went.
- **A broker that does not answer is asked once more**, 6 s for each attempt, over the network that the report has
  joined already. It had cost the rest of the 30 s with the radio on, and then nothing until the next report.

What came up on the way:

- **The step has to know, before it draws, whether a report will follow**, or each report would be two redraws, the
  dots and the tick. `reporter_sends()` asks the reporter's own rule, the one that begins a report.
- **A flag that a sleep forgets costs a redraw at each wake**, and no flush shows it: the frame is the same as the
  one on the glass, so the count of flushes stays right. The test counts the redraws begun.

On the host, over the owner's 32 recorded days: 77 reports a day before and 76 after, none with CO2 older than 15 s
where one in ten had been, Home Assistant as near to the room as it was; 119 redraws a day and 134 with the dots, and
1.74 mA and 1.76. A simulator run on USB logs and publishes the same bytes but for what the panel is driven for. The
home screen's golden frames change in the cloud's 40 x 26 px and nowhere else. On the board the same night, on USB and
18 minutes on a battery with the broker stopped on the way: `board_log.md`, "The battery mode on the board".

## Phase 6, step 5: three styles

The owner drew the home screen anew, on mocks at the panel's size, and chose three looks: cards on grey, lines on white,
and a list beside the large readings. Each has the same two layouts, Air and Climate, and the menu a line for each choice
(ADR 0060). It came before the languages, which it makes room for.

- **The themes' table was the wrong half.** What the three looks share is what a theme had for its own, greys and
  icons; what they differ in is sizes, and a size belongs to a place. So a style in a layout is one table, six of
  them, and the first look with its fonts and icons is gone.
- **Nine languages measured before one is spoken.** `font_gen` measures the drafts in the fonts that are used, and the
  test stretches each reading to the widest. Several places of the mocks were too narrow for a word of one
  language or another, and at first a size gave way in some of them.
- **Then the owner asked where the type had become smaller, and why.** The answer was one layout and one space: CO2
  alone large, with four readings in a row under it, and the one that French puts before a "!". Without the two every
  size is the mocks' or larger. In Climate a face took the word's place, and the numbers beside it grew by a fifth.
- **The mocks' greys were chosen by a table that no longer held.** A probe on the panel, two photographs of it, and the
  units and the stale numbers would have been black (ADR 0013, amended). It was flashed before anything else for that
  reason, and changed five numbers in one header.
- **The menu's pictures are drawn from the same six tables**, and so follow the layout chosen above them. The owner's
  patch for the menu had them drawn by hand.
- **Cards fill nearly the whole frame twice**, and `gfx_hline()` put down one pixel at a time. It fills whole bytes
  now, the same pixels.
- **An afternoon on the panel changed what the mocks could not show**: the units and the lines a grey darker, for thin
  signs look lighter than patches; "%" bolder than the units beside it. The bar is 72 px high and not 80, with everything
  in its middle, its icons of one height and the title and the time larger beside them. The battery, a black box among
  outlines, looked the largest at any height until white parted its charge from its line. And the cards came first, as
  the default and as A on the menu. The numbers of `look_style` could still change places, for no release had stored
  one. The menu, which opens from the home screen, went over to Roboto last.

On the host, over the owner's 32 recorded days, as before to the digit: 134 redraws a day, 13 of them full, 76 reports,
1.76 mA. The simulator's log, on USB and on a battery, differs from the one before in the rows that a flush covers and
the time it takes, and in nothing else; the MQTT messages are the same bytes. All the home screen's and the menu's golden
frames are new, 25 of them, with each style in each layout. The image with BSEC grew by 44 KB to 1.50 MB: Roboto's
88 came, and among what went is DejaVu Sans in 40, which only the menu's title still had there.

### The bar's icons evened out, and a flex pulled out (branch `phase-6-bar-icons`)

Equal heights were not enough: on the panel the hand looked smaller than its neighbours and Wi-Fi fat. Measured, the
hand's line was 4 px beside the cloud's 5, with half as much ink again in the cloud, and Wi-Fi's arcs 9. The hand has
the cloud's line now, and a smaller wave leaves it more of the 44 px. Wi-Fi has three arcs about its dot, which the
owner asked for, 6 px each and 6 of white between any two: a pixel more than the cloud's line, for the 2 px of an arc
that the signal does not reach to be told from it. So it has a fourth level: the two limits stay, for the board's own
signal is mostly -60 dBm and a limit there would have changed the icon from one redraw to the next, and the third is at
the weak end, where a link is about to go. That thin line is in place of a hollow arc: three of those were a ripple of
lines. The same branch settles what the board's log could not say of the third image of ADR 0060: the touch panel's flex
had come out of its socket.

**Then the thin line went too, for a grey** (ADR 0057, amended 2026-12-29). An icon crossed out was as dark as one that
works, or nearly, with a line more, and Wi-Fi with a weak signal a drawing of its own. Now the cloud and Wi-Fi are always
drawn whole in a light grey, and over it in black what there is: the arcs that the signal reaches, or the line across. The
generator no longer cuts a white margin around that line, and the pictures of "not known" are gone, for the grey one
alone says it. With that the signs came to one width, 58 px, and stand evenly, so every line across has one slant; the
hand is drawn anew as an outline like the cloud's, the arrow before the time as a ring about the bar's middle, and one half
of the bolt is the other turned about, where one side had come out ragged. Tests hold each of these: the width and the
spacing, black that grows with the signal over a whole that does not change, what is off mostly grey, and the bolt.

**And the owner drew the rest of the bar**, on a page with every point and radius. The hand has four strokes about its
tip and is not crossed out: it turns grey with the menu's stripes, for on a battery it is off nearly always and nothing
is wrong. USB's trident has curved arms, and the memory stick is an outline. The battery's line is 5 px as its neighbours'
are, its digits and bolt a little smaller, and what is charged is round at both ends at every step, where it had been a full one
cut off. On the host the new bar was the page's pictures to the pixel, and the cloud's and Wi-Fi's pictures the bytes they had
been. A curve at one bit is as good as its place on the grid: the trident's lower arm came out a pixel thinner in every
other row than the upper, for it began on the shaft's middle, half a pixel off the line about which the arms mirror.

**On the glass the owner saw two things more**, the same night. The menu's middle stripe was heavier than the other two: 5 px
between two of 4, for a line of 4.6 px falls on four rows or five by where it begins. All three are 5 px now, as the bar's
other lines, and a test holds them alike. And a hand that is asleep was not told from one that is broken: the core knew
which, and gave the screen one bit of it. The hand has three states now, and the line across is the fault's (ADR 0025,
amended). It stays through the sleeps of a battery, whose wakes do not ask the controller.

Then the cloud: a thorn stood inside it beside the tick. The cloud was three circles, and its white the same three a line's
width smaller, which meet in a point where the line should bend. Both edges go round there now, about one middle.

The owner's page of the bar is in the repository as `docs/status-bar/`, in English and as the bar is, without the steps to it.

## Phase 6, step 6: ten languages

Branch `phase-6-languages`, 2026-12-29, ADR 0061. English, German, Spanish, French, Italian, Lithuanian, Polish, Belarusian,
Russian and Ukrainian, chosen on a page of their own that a line of the menu opens. The words are
drafts but for the English ones and the Russian ones for the air: there is a document for whoever reads them, with the
screens in each language. On the board since that morning, where three of them were chosen in its first 90 s and the owner
found everything working (`board_log.md`, "The languages on the board").

Laying that document out, just before the branch, drew all ten for the first time, and so found what no width in a
table had said:

- **German's "28.12. 14:07" was a byte too long** for `VM_UPDATED_TEXT_MAX` and lost its last digit, a time that is wrong
  and looks right.
- **The numbers' fonts had no comma, the time's no "/", and the units' no Cyrillic**, and each showed as an empty box.
- **The comma of the largest number came down to the edge of the card under it.** Roboto hangs its tail 28 px below the
  line at 172. The generator raises it now by a twenty-fourth of the size, in the digits' fonts alone.

So the generator no longer has drafts of its own: it reads the table that the screens draw from, and the header of the
widest texts, which stood for languages that were not there, went. `test_home_layouts` draws the languages themselves.
Each language has the renders in which it can differ, its words, names, units and widest numbers, and what is the same in
all is looked at once: 16 s where it was 6, and not ten times as long.

The menu has a sixth line, and "Diagnostics" went down for it. That moved the tests' taps, and one of them, meant for a
reading in the middle of the home screen, had come to lie on the new line.

On the host: every English frame of the home screen, the update, the empty cell and the diagnostics screen is the bytes
it was. The menu's two changed by the new line, and eight are new. The code was broken on purpose in eighteen ways, and
each fails a test; the point in a comma's place failed only a golden frame, so the view model has a test of it now. The
image without BSEC grew by 52 KB to 1.51 MB.

**A picture before each line of the menu**, the owner's wish once the languages were on the board: panes for the layout, a
palette for the style, the home screen's own thermometer and gauge for the units, the globe moved to its line's beginning, a
pulse for the diagnostics. The longest name, "Температура", keeps its 20 px of white before the options because these begin
12 px further right and are 157 px wide, not 160; the longest word on one, "Powietrze", has 6 px at either side. The menu's
three golden frames changed and no other. The test asks for a picture before each name, no two alike and each the same in
every language.

**One way back**, by the owner's description, the same day. They did not like the arrow back in the menu's title, and the title
was the deeper trouble: it said "Home Air" on every page, and led home from the languages too, which "back" does not say. So
each page has its own name in one header with an angle, all of the header leads one level back, and the diagnostics
screen, which was left by a tap anywhere, has the header too and can be touched under it. For the 27 px that the header is higher
there, its thirteen lines moved 2 px closer together each; the menu's are 77 px high, not 79. The menu says the firmware's
version, which the log, the console and Home Assistant knew and the glass did not. It is a commit's hash, for the
repository has no tag; one of the form v0.6.0 would show by itself. The home screen's title is "Pavetra" since that day, a
working name; Home Assistant, the USB disk and the repository keep "Home Air Monitor".

On the host: the nine golden frames of the menu, the languages and the diagnostics changed, and the home screen's in their
title alone. Seventeen faults put in on purpose are each found, one of them by a golden frame alone.

**The bar's icons in the menu**, the owner's wish once they had seen that on the glass. The version had been at the right of
the menu's header, and gave its place to the five icons of the home screen, which are drawn by one module now and stand where
they stood. The version went to the line of the diagnostics, under the language's name, and to that screen's header, where
the clock's state was. The menu, which had been redrawn for a choice alone, is redrawn for an icon too, by the home screen's
own rule.

Once they had seen that, two more. The version is black: a grey for it had been 11, 10 and 9 in one day, each too light. And
the clock, which had lost its place to the version and found none at the foot, beside the battery and the recorder, has a
line of its own: the owner saw the room for it in gas resistance, whose line said what IAQ's did, and the two share one now, as
on the home screen. A third was undone within minutes of being on the board: the icons alone to answer a finger, and not
the names beside them.

On the host: the same nine frames, and not one of the home screen's, which so shows that moving its icons changed nothing.
Twenty-eight faults put in on purpose are each found.

**Pages under the menu**, the owner's question that evening: what is still to come needs lines, and the menu had none left. Of
three drawings -- pages by subject, the lines on pages turned to the left and right, and scrolled -- they took the first. The
layout, the style and the units moved to a page "Screen", and the menu has four lines with room for two more: that page, the
languages, the firmware's version, the diagnostics. By the owner too: one header with the bar's icons on every page, so the
diagnostics screen gave up the version, which has the menu's line to itself; and only what says so to lead somewhere, the
angle with the page's name, and of a line what is right of its name. The whole header and the icons alone had both been tried
that day.

The header is one function now, and one test holds four pages in ten languages to it, column by column. The first draft had
a finger on the header's icons choose a language: the line under a finger was counted from the first one down, and what is
above it came to the first one too. The version's font went, for the menu's own has all of ASCII now. The Polish
"Oprogramowanie" is too long for a line's name, and "Firmware" stands there until a native speaker has read it.

More once the owner had seen it: beside "Screen" what the page is for, "Layout, style, units", and not what is chosen there;
beside the diagnostics, which had nothing, "Sensors, network, battery"; and the firmware's line at the foot, where it is to
stay whatever is added. With the first the Russian for the layout became the owner's own word, "Компоновка", on the page too.
A sheet of the menu in all ten showed the Belarusian "Дыягностыка" and what stands beside it 10 px apart, read as one: in a
language with so long a name the whole column begins further right.

On the host: the menu's two golden frames and the diagnostics' four changed, the page "Screen" has three, and not one of the
home screen's or of the languages' changed. Thirty-five faults put in on purpose are each found, two of them only after a test was
written for it: a version too long for its line, and a tap on a page whose new language the panel had failed to draw.

**Buttons, and even letters**, the owner's drawing of that evening, made to scale before a line of it was written. What leads
somewhere has a frame with round corners: the stripes on the home screen, a house in their place on every page behind it, the
way back to the menu beside that, the menu's lines, the options. The page's name is in the middle and leads nowhere, as
"Pavetra" does not any more. The bar's icons left the pages again, a day after they had come: nobody reads them there, and
nothing but a finger redraws the menu now. Of three houses the owner chose the one in a single line, its wall open
at the door.

`button.c` draws them all, so the corners that the owner then wanted of the options too were there already. Three copies of the
function that draws an icon became `icon.c`. Laid over the drawings, with the letters as they were then, the menu in ten languages, the way back and the home
screen came out the same bit for bit; seven of forty page names stand 1 px left of theirs, where half a pixel is rounded.

They saw as well that "t" and "r" of "Pavetra" were thicker than its other letters, and that the two rings of "%" were
crooked, each in its own way. Both were so, and both were rounding: an upright 5.4 px wide was five pixels in one place and six in another. It was
so in nearly every font under 50 px, and worst in the menu's at 32, whose capitals had five and small letters four. The generator
evens them out now (ADR 0057, amended). It also measures a glyph by what is drawn of it, and not by the grey around that, so
whatever is placed by its ink moved by a pixel or two. So every golden frame with letters changed; each was compared by
where it differs, and nine of them were looked at. Twenty-two faults put in the buttons on purpose are each found, and with
the glyphs of before the new tests of the fonts fail 73 times. The owner asked of the degree's ring too before it was
committed: it was crooked in all six sizes of the units, and is drawn as the percent's are.

**Every picture gone over, and one typeface**, by a review of the screens that the owner wrote down the same day, with masks
and frames of what was meant. The icons had been drawn once each and shrunk, and at 34 px a wall came out a pixel thicker than
the other: the thermometer, the gauge, the wind, the leaf, the drop and the molecule are drawn for each of their two sides now,
and what is to be even is turned over from one half (ADR 0057, amended). With two bars on USB the charge ended within the bolt, which
looked broken; that state alone has a picture of its own. The diagnostics screen, the update's and the empty battery's left
DejaVu Sans for Roboto (ADR 0060, amended), the update's bar has round corners, and the empty cell is the bar's battery drawn
large, 205 px wide where it was 274. In the menu the small cards are outlines alone.

What was compared with the review's: of the fifteen frames of the three service screens eleven were the same pixel for pixel, and
the diagnostics' four differed by 4 to 16 pixels, in points and colons, which the review had left uneven at 30/440. The home
screen's differed by 0 to 410, along slanted edges. Of the 107 states of the battery the one meant to change did. Of 48 golden frames 46
changed, the two of the languages did not, and a simulator's two hours with telemetry and four on a battery print what they
did, line for line.

`tests/support/pictures.c` finds the shapes and the holes of a mask, and `test_home_icons.c` holds the icons to theirs. With the
pictures, the fonts and the screens of before, the new tests fail in every one of their parts but three, which asked for what was
so already; those were seen to fail on masks spoilt on purpose and on lines 3 px closer together.

On the board the same evening the owner missed the light that the drop had had, and took the palette for a biscuit that somebody had
bitten: a round bay cut out of a ring leaves two corners, and three paints look like raisins. They were shown both, before a line was
changed, beside two other palettes. The drop has its light again, an even arc, its outline untouched; the palette is one
line all round, drawn in for the thumb, with four paints.

**The diagnostics as one table**, by the owner that evening: each column at one x from the sensors to the power, the card with its
type, its size and what is free of it, and the power as such (ADR 0041, amended). The clock lost the line that it had got that
morning. A card lent to a PC says so now. A test holds every line's four beginnings by pixels, and forty faults put in on
purpose, in the columns, the words and the card's task, are each found, two of them only after a test was written for it: a dash
out of its column, and the millivolts drawn over the percentage.

All of it together the image is some 10 KB smaller, with BSEC and without, 1.50 MB without: DejaVu Sans is no longer in it, which
had been more than Roboto's two new fonts are.

**What a second review found**, of the same evening's commit. The masks, the fonts and the frames were as they should be, and two
things of the new diagnostics were not. A network's name shortened at its spaces drew its signal over the address: the name was
measured by its ink, and the pen goes on past spaces. So did one as wide as its room, by a pixel. The signal begins a gap before
the last column at the latest now. And from 100 GB a card's size was rounded twice, to tenths and to whole GB, one value in
twenty a GB too high. Neither was to be seen on the owner's board, for its card has 16 GB. The search in the hourglass's test
stays within the picture.

**The review's pictures, pixel for pixel**, 2026-12-30. What it had asked for in numbers was so, and 28 of its 58 masks were still
not its own: lines and arcs that say the same fall otherwise by a part of a pixel. The owner asked why, and wanted them as
they had been drawn. For most of them another end of an arc or an eighth of a pixel did it, found by trying: the curl of CO2's
sign begins at 141 degrees and not at 140. Rings, the hourglass's glass and the two large zeros wanted only to be made
even in another way, and the dash the ends of a half circle. Twenty-two pixels no line gave, ten of them beside the bolt; those are
named one by one.

One picture is not the review's to the last row: with two bars on USB its charge ended a row above the other steps', 3 px of white
under it where they have 2. The owner had it drawn as they are.

Of the review's 48 frames 20 are the device's now, bit for bit. The others differ by what was decided after it: 21 by the drop's
light, the one on USB by the charge's row as well, three by the palette, four by the diagnostics as one table.

## Phase 6, step 7: the history of the readings

Branch `phase-6-graphs`, 2026-12-30 (ADR 0062; ADR 0046 and 0058, amended). The owner's wish: a line for the sensors in the menu, behind it
the five readings, behind each its settings and its graph, and the same graph at a tap on the reading at home; the last hour, eight hours,
day or week; the lowest, the mean and the highest; kept in the internal flash. They were shown three screens at the panel's size, over a week
that the board had recorded, and took the first, to open on the last hour. The line that named the sensor's part went at their word.

What it brought, from the flash up: `port_flash` with its contract, a ring of records over raw sectors, a series of 840 columns made in
one pass, the graph's marks at round numbers of the chosen unit, and four pages more. The units moved from the page "Screen" to
those of temperature and pressure. The partition table has the room for a crash's report too, so that it changes once.

Two things that the drawings did not show were settled by the code. A mean of the records would have been a mean of USB's, which are
five times as many as a battery's: it is of the time. And a column of a week is twelve minutes, so that it keeps its least and
its most, or an airing would fall between two of them.

**What was compared.** A day of deep sleeps over the real drivers leaves the same history, byte for byte, as the same day awake. The home screen's
golden frames did not change; those of the menu and of its page "Screen" did, which have a line more and two lines fewer, and
nine are new. The image is 14 KB larger with BSEC, 1.56 MB.

**Twenty-eight faults put in on purpose**: twenty-one were found at once. Four showed a test that was missing -- the margin beside the last period's
button, a finger that is nearer to one reading by the straight line and to another by the sum of its two distances, a record that did not wait for the
wake's second sensor, and a line drawn into the axis -- and have one now. One showed code that nothing needed, a guard against two times that
meet: they cannot, and a test over a week of quarter hours, with the clocks set back in it, says so instead. Two change nothing that
can be told from outside: which of two equally near readings a finger is on, and a comparison that the next one makes too.

On the board the ring goes on after a restart, and `port_flash`'s contract passes there. What a finger opens is still to be seen, and so is a night on a
battery (`docs/hardware/board_notes.md`, open items).

## Phase 6, step 8: the report of a crash

Branch `phase-6-crash-report`, 2026-12-30 (ADR 0063; ADR 0045 and 0062, noted there). What requirements 16 asked for as crash
diagnostics: ESP-IDF writes the stacks of all tasks to the flash at a panic, the watchdog's among them, and the next boot copies them to
a file in the card's `crash/`, logs what they say and clears them. The console got `crash` for it.

Most of the work was in who does what. A read of the flash by the driver stops both cores, and the card is mounted while the first
frame is drawn: so the card's task maps the partition and does not read it. An erasure stops them for longer: so the event loop's
task does that, between two redraws. One sector is erased and not the megabyte.

**Twenty-six faults put in on purpose** in what decides, two in the card's task and one in the event loop's: each is found by the
test that it belongs to. Two things only the board could say, and both were fixed the same hour with a test each: ESP-IDF's
summary wants the partition for itself, and its words after a hang are of two lines, with registers beside them that mean nothing.

On the board crashes and hangs, with the card in and out, on USB and on a battery, left seven files, and each decodes to its
task and its line. It costs 4 KB of internal RAM, of which 23 KB are left at the least.

## Phase 6, step 9: a month, steps back, and the card on the screen

Branch `phase-6-card-and-periods`, 2026-12-30, three commits (ADR 0062, amended; ADR 0064; ADR 0023, 0024, 0036, 0053, 0057, 0058 and 0061, noted
there).

**What a graph opens on.** The owner asked which stretches of time are worth a button. The answer came from 62 days of the board's own
recordings, and not from taste: an hour, eight, a day and a week each show what their neighbours hide, the hour that every graph had opened on
showed something one time in five, and the weather takes a month, which the ring had room for. So there is a fifth button, and a graph opens
on eight hours, the pressure's on a week. A band of grey about the curve for how sure it is was worked out as well and put off by the owner, and
so were the limits of CO2 and yesterday's curve.

**Steps back.** Two arrows in the header move the graph by its own length, as far back as there are records. A stretch of the past stands still.

**The bar and the card**, by a plan of the owner's with its pictures. The name went from the home screen and the date is there always,
on USB with the seconds. The card has a sign in the bar, a line in the menu and a page with one button. It is ejected there after a second question,
and stays out through deep sleeps until somebody connects it.

Most of the work was in saying of a card only what is true of it. "It can be taken out" waits for the files to be closed and the card unmounted, whose
failures nobody had looked at before; a card pulled out is "lost" and not "none", though the next look finds none; and what was known of one card is
not shown for the next. The facts are in one struct that the card's task alone writes, where there had been six words, each read by itself.

**What was compared.** The sign's change moves its own pixels and no others. The home screen's golden frames changed in the bar alone; eight
of the card's page are new. **Thirty-one faults put in on purpose** in what decides about the card and the time: twenty-seven were
found at once. One showed a line that nothing needed; two showed tests that let a fault through, a request that an unrelated count
wiped out and a button that was read before it was drawn; one changes nothing that can be told from outside, a comparison that the next one makes too.

The image is 49 KB larger with BSEC, 1.62 MB: 55 words in ten languages, two fonts more and other letters in five, and the signs.

## Phase 6, step 10: the network's settings on the device

Branch `phase-6-network-settings`, 2026-12-30 (ADR 0065; ADR 0032, 0033, 0036, 0042 and 0063, noted there). The Wi-Fi network and the broker,
with their passwords, moved from the image to the board's flash, and are given at the console: `wifi_set`, `mqtt_set`. It is the first half of the
phase plan's "network and broker kept on the device"; the other is a page on the device's own access point.

The overlay `sdkconfig.credentials` is gone with its check, and so are five Kconfig symbols and every comparison with an empty constant that
let the linker drop the network. No build has a secret in it any more: the five values of the owner's old overlay, looked for in the new image, its ELF and
its `sdkconfig`, are in none, and all five are in the ELF of the build before.

Most of the work was in where a password must not turn up. The console's editor echoes and remembers a line, so the password is read past it. The
script that types for the console logs what it sends, and the monitor under it repeats each command through a formatter that eats brackets: the
script's own test found the password in the log, with two characters missing, so that a search for it had found nothing.

**Nineteen faults put in on purpose** in what decides: fifteen were found at once, one more under the address sanitizer alone. One showed a test that was
missing, that no log line has the password, and it is there now. Two showed code that did nothing, the wiping of buffers whose copies stay in a queue.

On the board the same day: given at the console, kept through a restart, two other images, deep sleeps and an update from the card, and the test app's
contracts of the network and the broker passed over them. That update was `v0.6.0`, the repository's first tag.

The image is 5 KB larger with BSEC, 1.63 MB, and takes 1.6 KB more of the internal RAM.

## Phase 6, step 11: the network set up from a phone

Branch `phase-6-access-point`, 2026-12-30 to 31 (ADR 0066; ADR 0032, 0058 and 0065, noted there). The menu has a line "Network", behind it a page that says what is kept and how it goes, and
from there the set-up: the board is an access point for as long, with a code for the phone's camera, and serves one page with a form.

**What is new in the core**: a QR encoder of the one or two sizes that are needed, held to codes from another encoder; the page in HTML, in the language of the screens; what is said of a
network that is not joined, for which the adapter's reasons became four states. 38 words in ten languages, drafts as the others are. The menu's lines are 66 px high for the seventh.

**What is new on the board** is five modules beside `main.c`, of which three have nothing of ESP-IDF, and a second thing that `adp_net` can be. No task was added but the web server's own.

**The memory was measured before anything was built, without a phone, and the answer was wrong.** The first phone found 1.3 KB left, and the second time 0.3: a white page, and a
recording that stopped. Espressif's table for this chip had the remedy, a Wi-Fi driver with a third of the buffers, and it gave every other state 11.8 KB as well, more than five steps of this
phase had taken. What a peer brings with it has to be there when it is measured.

**Fifty-three faults put in on purpose** in what decides on the board's side: fifty-one were found. Two showed cases that no test had, a name in a DNS question that is one octet too long and a
percent sign at the very end of a form, and both have one now. The address sanitizer's build refused a conversion that no other had looked at.

The test app has a new case, the access point opened and closed four times under a link, which has to be back each time. It was, eight times. Of the 18 tests one failed in the second
run, the SCD41's contract right after the firmware, an open item since the history of the readings.

The image is 122 KB larger with BSEC, 1.75 MB.

*Not seen*: an iPhone, a phone without WPA3, two at once, and the set-up on a battery.

## Phase 6, step 12: firmware over the network

Branch `phase-6-firmware-over-network`, 2026-12-31 (ADR 0067; ADR 0029, 0030, 0033, 0037, 0039, 0058 and 0059, noted there). A script signs a release on the PC and offers it through the
broker; the board shows it on a page of its own behind the menu's last line, and Home Assistant as an `update` with its button; whoever asks for it at either has it fetched, checked and started.

**What is new in the core** is knowing an offer: which version is newer, the line that says it, and in the reporter two more subscriptions and a message of the firmware's own. The page is the
menu's seventh. Nine words more in ten languages, drafts as the others are.

**What is new on the board** is one task that lives as long as an update, and one that is not there: the installer was the card's, and is now given its source from outside, so that the network's
part is a hundred lines of waiting and asking. The signature's check is not the event loop's, which has 3 KB of its stack to spare.

**The order of clearing and doing** took more thought than the rest. Home Assistant's command is kept by the broker for a board that sleeps, and a command that is kept is given again at every session: it is therefore cleared
first, whatever comes of it, and carried out in the session that has seen it cleared.

**The first version did not work on the board**, though every test of it passed: it wrote the image as it came, and a flash that is being erased keeps the radio from receiving. The owner asked whether that was wise while it was failing. A whole image
is now fetched into PSRAM in six seconds and installed from there as the card's is. No model on the host has this in it: what a peripheral does to another is the board's to tell.

**Seventy-six faults put in on purpose** in what decides: seventy were found at once. The six others were cases that no test had, and have one now: a command heard before its offer, one that
cannot be cleared yet, one taken back while the session was away, an offer that comes with the broker's last answer, one heard in a report that failed, which the next report has to say, and an offer
cut short, read past its end, which the address sanitizer alone finds.

**`v0.6.2` was the first release to come over the network**, the same day. Its screen numbered both the checking and the fetching 1 / 4, which the owner noticed: an update over the network now begins with the fetching, and the
checking is the card's alone. The source of an image says which of the two is its first stage.

The image is 27 KB larger with BSEC, 1.78 MB, and takes 1.4 KB more of the internal RAM.

## Phase 6, after step 12: the fetching has a bar

Branch `phase-6-fetching-progress`, 2026-12-31 (ADR 0039 and 0067, noted there). The owner wished to see how far a download is, which until then stood at 0 % until the writing began. It has a percentage and a bar now, a
word more in each language, and the writing begins its own.

**It could not have had one before**: the image was asked for in one call, and ESP-IDF's client comes back only with all that it is asked for. So the limit of two minutes had never held on the board either, and a server that gave a little every
few seconds would have kept the update's screen for as long as it liked. The model of the client in the tests gave whatever it had, as a socket does; it now does as the client's source says, and the test of the limit failed until the code was mended.

On the board the same day: `v0.6.4` came with five steps of the bar, which cost 2.6 s beside the 5.6 of the fetching.

**The fonts' generator had been broken by the step before**, which gave it no group for a new word, and nobody had run it, for the word needed no new character. It has the word now.

## Phase 6, step 13: the menu in tiles

Branch `phase-6-menu-tiles`, 2026-12-31 (ADR 0034, 0058 and 0062, amended; ADR 0025, 0038, 0057, 0060, 0061, 0064, 0066 and 0067, noted there). The owner had every screen of the menu drawn first, in
ten languages, with a plan of how it is to behave, and this builds it: tiles that say how a thing is in place of lines that said what is to be found; a second page; a way back in the header, any step
of which is one tap; six pictures of the home screen in place of a layout and a style; the readings and their units on one page; and the graphs' header, scale and steps.

**From page to page the glass is refreshed by a partial one**, for as many pages as somebody turns. It was also what was known least: a page differs from another nearly everywhere, which no
partial refresh on this panel had been asked for yet. By the simulator's model a page takes 1.1 s and not 1.8. What it leaves on the glass no model says.

**In one thing the plan was older than the code.** It has the firmware's tile grey, with nothing behind it, for it was drawn before firmware came over the network. The first build kept the grey for as long as nothing newer is offered; the owner
had it lead to its page always, and with that every tile leads somewhere.
Where the plan's figures and its pictures differed, by 3 px in one place and one in another, the pictures were taken.

**Every page was held against the plan's pictures**, pixel by pixel in ten languages where the data could be made the same, and by eye where not. The graph's titles and lines were held to 500 stretches worked out for the plan apart from
this code, twenty of which stay as a table in the tests.

**Seventeen faults put in on purpose**: sixteen were found. The seventeenth let the lowest ring of a graph come nearer to its axis than it may, and has a test now.

The golden test of the menu had shown a card with "922 MB" free since the card was on the screen: the test multiplied in 32 bits. The firmware does not.

The image is 3.4 KB larger with BSEC, 1.78 MB, and 1.0 KB less of the internal RAM is free, most of it for the menu's two views: what the glass has and what it should have.

**On the board the same day** a page takes 1.2 s from a tap, where home and back take 1.9 to 2.0, and the owner's first visit had 85 partial refreshes in a row. They leave traces, stripes on the
graphs above all, which do not hinder the reading, by the owner's eye: their number stays without a bound.

*Not seen*: an offer on the firmware's tile.

## Phase 6, after step 13: a day of pressure, and CO2 on a battery looked into

Branch `phase-6-battery-look`, 2027-01-01 (ADR 0034 and 0062, noted there). The pressure's graph opens on a day, the owner's choice, where it opened on a week.

**The owner saw that CO2 is rougher on a battery** and asked whether something is wrong. Nothing is: a single shot of the SCD41 scatters by some 30 ppm, where the periodic mode of USB gives a smoothed value with 6 to 9, and the other
readings are as even as on USB. What was guessed in December, the breath of people nearby, is hardly in it. `board_log.md`, "CO2 on a battery, and why it is less smooth", has the figures and what averaging would cost; nothing was built for it.

**A statement of the step before is taken back**: partial refreshes from page to page do leave traces on the glass. The commit and the pull request of step 13 still say that they do not.

It is `v0.6.5`, and the board has it since the same day, over the network and from the menu's tile.
