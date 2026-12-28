# Phase 5: power and the battery mode

Written 2026-12-22, after the power probe's three runs (`docs/adr/0042-the-power-probe.md`,
`docs/hardware/phase-5-bench-plan.md`, `board_log.md`'s "The power probe on the board").
`docs/architecture.md` section 10 gives phase 5 as `power_policy`, `persisted_state_t`,
`adp_power` and cold-boot emulation in the simulator. This file breaks that into branches,
each ending on the board, and lists the decisions it needs. The requirements it answers are
11 ("Power and energy consumption") and the fourth phase of 16: "Power profile documented
and optimized".

**Amended 2026-12-22**, after 5a landed (PR #32), with the owner's decisions of that day: a
measuring interval that can be set, a dynamic mode, and the makers' recommendations taken as
requirements ("What the makers require" below). The last one changes how BSEC and the SCD41
are run, on USB too.

**Amended 2026-12-23**, with 5c: what has no user until the board sleeps -- `port_storage`,
`persisted_state_t`, the two settings, `now_ms()` across a deep sleep -- moved from 5c to the
branches that use it, by the rule "nothing without a caller" (`CLAUDE.md`, "Code rules").

**Amended 2026-12-23**, after Sensirion's documents were read for P5: the SCD41 stays powered and
idle between two shots, never `power_down` ("The SCD41 between two shots" below).

**Amended 2026-12-24**: 5d lands in two halves, the sleep first and the battery's policy after it.

**Amended 2026-12-28**: a battery's device has no settings any more (ADR 0059). It measures every 5 minutes, with
the looks always on. What this file says of the interval, of the dynamic mode as a choice and of their way from Home
Assistant is how it was until then; what holds is marked where it stands.

## Where it starts

What the bench established, all on this unit:

- **Today's firmware on a cell: 133.8 mA, about 19 hours.** The switched rail is 58-64 mA
  of it, the CPU awake about 36, the SCD41's periodic measurement 13.4, Wi-Fi in modem
  sleep 10.6 and the touch controller 5.
- **The board's rework** (the owner, 2026-12-22; `board_notes.md`, "Capacitance on the
  3.3 V rails"): two 100 uF across `C2` on `VDD3V3`, and the sensors' supply moved from
  the switched rail to `VDD3V3`. Since then the rail carries only the panel: it can be
  down whenever the panel is not driven.
- **A rail really lowered comes back without a reset**: 30 rises in 30, and every boot's
  own rise, after the rework. Before it, 11 resets in 12. Lowering it means driving the
  panel's CKV, STH and CKH low first, or 32.5 mA back-feeds the rail's domain through
  them. Pre-charging through those lines is not used: it draws about 100 mA and changes
  nothing.
- **Deep sleep's floor: 0.81 mA**, or 0.68 mA with the SCD41 sent `power_down` (the
  SCD41 idles at 0.13 mA). **0.39-0.42 in the recording of 2026-12-24**; some 0.33 of the
  first was likely the RTC's INT, held low. Light sleep's is 2.9-3.1 mA. Deep sleep wins between wakes.
- **A battery wake's measurement with the rail down: 93 mC** (5.7 s at 16 mA), against
  464 mC with the rail up. The SCD41's own burst is about 57 mC of it.
- **A report from cold: 325 mC.** That is radio up, join, an MQTT session, a state,
  radio down, about 7 s. It equals 48 s of staying associated, so every report joins.
- **A full refresh: 49-70 mC. A partial: 12 mC. A rise of the rail: about 5 mC.**
- **Automatic light sleep while awake saves 35 mA.** With a USB host attached it would
  cost the console: the S3's USB-Serial-JTAG does not run in light sleep
  (ESP-IDF's `USJ_NO_AUTO_LS_ON_CONNECTION`).
- **The battery has no protection**: the cells are bare 18650s and the board has no
  cut-off, so only the firmware's protects them.

### The energy model, an ESTIMATE

A wake every 300 s, a heartbeat report every hour and one at once for each change past
the deltas (P2, decided), a 2,500 mAh cell, 2,000-2,125 mAh of it usable (85 %, less a
few percent of self-discharge over two months):

| Term | Average |
|---|---|
| Deep sleep's floor, the SCD41 idle | 0.42 mA |
| CO2 measured every 300 s, 88 mC | 0.29 mA |
| ... and the BME680 with it, 44 mC | 0.15 mA |
| A heartbeat report every hour, 475 mC | 0.13 mA |
| Reports at once for changes, some 50 a day | 0.27 mA |
| Redraws, 100 partial and 10 full a day, 122 and 253 mC | 0.17 mA |
| The card written at every wake that measures, 11 mC | 0.04 mA |
| The wake itself, 17.2 mC, the board laid down again included | 0.06 mA |
| ... with the looks, two more wakes in 300 s and 2.4 mC a look | 0.13 mA more |
| **Total** | **1.5 mA, 1.7 with the looks: 8 and 7 weeks** |

The charges are the battery firmware's own, 2026-12-24 (`board_log.md`, "The battery mode on the board"), and
`test_energy_model.c` holds the simulator's model to this table. Before that recording it had the power
probe's, and came to 10-13 weeks. By the simulator over the owner's recordings (ADR 0052): **56 days, 49 with
the looks**. The floor and the reports are a quarter of it each, the measurements a little more.

The wake's cost is read from the third probe recording: the first 0.8-0.85 s of two boots
after a deep sleep. Two parts of it are ESP-IDF's and need not run at every wake: the
image's validation (about 0.32 s; `CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP`) and the
PSRAM's memory test (about 0.44 s; `CONFIG_SPIRAM_MEMTEST`). Without them a wake is 0.11 s and
4.7 mC, 7.1 with a look (the fourth recording, 2026-12-24).

## The shape of the battery mode

- **Every wake is a cold boot.** Deep sleep loses the CPU, PSRAM and EPDiy's buffers;
  RTC slow memory (8 KB) is kept. What the next wake needs goes into `persisted_state_t`:
  - the sensor manager's schedule and last readings;
  - `update_policy`'s frame on the glass and its budget;
  - the reporter's last state and whether discovery went out;
  - the link's hold;
  - the battery gauge;
  - BSEC's whole instance (1,296 bytes), not its state ("BSEC across the sleeps", 5e);
  - the SCD41's: that it is idle, warmed up and set;
  - the Wi-Fi channel and BSSID.

  `app_core_prepare_sleep()` serialises them (architecture 4.2 and 6.1, ADR 0030's "not
  yet").
- **A wake does only what is due.**
  1. The sensors are measured with the rail down: the SCD41 single shot at the interval
     set, the BME68x as BSEC's ULP mode asks, every 300 s whatever the interval
     (`bme680_iaq_33v_300s_4d` is in the archive).
  2. `update_policy` decides whether the glass needs the new reading. Only if it does are
     the rail and EPDiy started.
  3. A report is due every N minutes, or at once on a change past the deltas.
  4. Then deep sleep, until the earliest of the next measurement, report and BSEC call.
- **A partial refresh after deep sleep needs the frame on the glass,** which PSRAM lost.
  The core renders the persisted last-drawn reading into EPDiy's back buffer first, then
  the new one, and the difference stays a partial refresh. Without this, every
  battery-mode redraw would be a full refresh at 50-70 mC.
- **The pace adapts** (the owner's idea, 2026-12-22): after a CO2 reading that moved
  past its delta -- twice the display's since 2026-12-24, 100 ppm --, the SCD41 alone is
  measured every 60 s until two readings in a row hold still, then every 300 s again. An event of 20 minutes costs some 2 C, about 0.02
  mA a day for each such event (ESTIMATE). BSEC keeps its 300 s whatever the pace. This
  pace is always on; the dynamic mode (below) adds to it. The SCD41's self-calibration
  counts measurements, not hours, so its period is set for the pace ("What the makers
  require").
- **What wakes it:** the timer; the button (IO21, an RTC GPIO, pulled up: `ext0`, low);
  USB plugged in (IO10 through G1, an RTC GPIO: `ext1`, high). The touch controller
  cannot wake deep sleep: GPIO47 is not an RTC GPIO. On a battery it sleeps, and the
  button opens a minute in which the screen answers taps.
- **On USB the board runs continuously as today, with three changes:**
  - the rail down between redraws, for the heat as much as the current;
  - CLKOUT off;
  - no automatic light sleep while a host holds the console.

  Plugging USB in wakes the board into this mode; unplugging it starts the battery cycle.
- **Two settings, for the battery only** ("The interval and the dynamic mode" below), until 2026-12-28: the
  interval between full measurements, and the dynamic mode, on or off. On USB the board
  measures all the time and neither applied.
- **MQTT on a battery** is a session per report: connect, the state, discovery only when
  it is needed, then disconnect cleanly. The will is then never published. Home
  Assistant's `expire_after` follows the report interval (about three of them), so values
  go stale if the device stops.
- **The card** is written at every wake: 11 mC from cold, 0.04 mA at 300 s. That is
  simpler than buffering rows in RTC memory and worth the cost.

## The interval and the dynamic mode

**No longer settings** (the owner's, 2026-12-28, ADR 0059): 5 minutes, and the dynamic mode always on. By the recorded
days ten minutes were worth four days of a cell, and shorter ones wore the SCD41's self-calibration.

Decided 2026-12-22 (the owner's idea): how live the readings are, against how long the cell
lasts, is the owner's to set.

- **The interval between full measurements: 1 to 10 minutes, 5 by default.** 5 minutes is
  the interval both makers design for. Values on BSEC's 300 s grid (100 s, 150 s, 5 and 10
  minutes) share their wakes with it; any other adds wakes of its own. At 10 minutes the
  board still wakes every 5 for BSEC, only without the SCD41's shot.
- **The dynamic mode: on or off.** Between full measurements the board wakes for two cheap
  looks, every 100 s, at temperature and humidity alone. If either has moved past its
  threshold since the last full measurement -- **0.1 C or 0.5 % RH** -- a full measurement
  follows at once.
- **The look is the SCD41's own** `measure_single_shot_rht_only`: 50 ms, against 5 s for
  CO2. Not the BME680's, which BSEC alone configures (below). Its reading is compared with
  the SCD41's own last one, never with the BME680's.
- **On by default**, since 5e's recording confirmed the lean wake (2026-12-24): 7.1 mC with a look.
  The looks triple the number of wakes, so a wake's own cost decides whether they are cheap.

Simulated on the owner's recordings, 34 whole days from 2026-11-01 to 12-18 (analysed
locally, never committed). The days of life are ESTIMATES of that time, on 2,060 mAh usable; ADR 0052
has them by the code that runs and the charges as measured since:

| Mode | Full measurements a day | CO2 off by over 100 ppm | Days: lean wake / today's boot |
|---|---|---|---|
| Every 5 minutes | 288 | 0.64 % of the time | 56 / 52 |
| ... with the CO2 pace | up to 320 or so | 0.41-0.45 % | 55 / 50 |
| **... with the looks, every 100 s** | 341 | **0.20 %** | **52 / 42** |
| ... with the looks, every 60 s | | 0.10-0.17 % | 48-51 / 35-37 |
| ... with the looks, every 150 s | | about 0.3 % | 54 / 46 |
| Every 10 minutes (BSEC's own wakes not counted) | 144 | 1.90 % | 63 / 58 |

What a look cannot see: CO2 that rises with the temperature and the humidity still. The CO2
pace and the next full measurement catch it, at most one interval late.

Both settings were kept by `port_storage` (5d) and changed from the console first; then from
Home Assistant, as a retained command that the board picked up at its next report -- within an
hour on a battery (P2; ADR 0055).

## What the makers require

Decided 2026-12-22 by the owner: a sensor maker's recommendation is a requirement of this
firmware's logic, not an option to weigh (`CLAUDE.md`, "Working rules"). What that means here;
the column on the right says what is still to do.

| Requirement | Whose | Where it lives | Today, and what is to do |
|---|---|---|---|
| One BSEC mode for a sensor's life | Bosch, BSEC integration guide | the configuration `cmake/bsec.cmake` links | ULP (300 s) since 5c, on USB as on a battery, never to be changed again (ADR 0049) |
| BSEC called on time, within 6.25 % of the period | the same | `bme68x_bsec_source.c`, the event loop's pace | Kept since 5c: the tolerance is 18.75 s, a full refresh takes 1.9. `test_bme68x_bsec_source.c` holds a loop held by refreshes to it |
| Only BSEC configures the BME680 it reads | the same | `bme68x_bsec_source.c` | Kept: no other code measures it. The looks use the SCD41 |
| BSEC's state saved and given back | the same | `bme68x_bsec_source.c`, over NVS on the board | Kept since 5c: every hour, and at the first start after a restart (ADR 0050) |
| The SCD41 powered and idle between single shots: self-calibration is not supported if its power is cut or it is sent `power_down` | Sensirion, operation guide 4.3, datasheet 3.11 | `scd4x_source.c`, the board's wiring | Its supply stays on in deep sleep on this unit, by the rework. `power_down` is sent only after the cut-off, when no shot is to follow (P5, ADR 0054) |
| The first measurement after a `wake_up` discarded | Sensirion, operation guide, Table 1 | `scd4x_source.c`, `scd4x_limits.h` | Kept since 5f, the only one to send it: the warm-up withholds it, a minute for CO2 |
| Single shots every 5 minutes, or the self-calibration's periods scaled | Sensirion, operation guide 4.2.2 | `scd4x_source.c` | Kept: every 5 minutes, and `main.c` does not build at another pace (ADR 0059). In periodic mode they need no scaling |
| The self-calibration sees fresh air (400 ppm by default) once in its period, for 3 minutes or more, and for longer than the interval between shots | Sensirion, operation guide 2.2.1, 4.2.2 | the room | On these recordings the lowest CO2 in 31 hours is 559 ppm in the median, in 156 hours 428: long enough at the standard period, not at a shortened one |
| The self-calibration's memory lasts the sensor's life at a shot every 5 minutes, and proportionally less at more | Sensirion, operation guide 4.2.4 | `DUTY_CYCLE_BATTERY_MS` | At 341 shots a day it lasts 0.84 of that; at one a minute, a fifth. One reason why the interval is no setting (ADR 0059) |
| The temperature offset is found in the mode it is used in | Sensirion, datasheet 3.7.1 | `scd4x_source.c` | The sensor's own 4 C, in both modes. **Not met in single shot**: there it reads 4.0-4.4 C less than the BME680 (measured 2026-12-24), which the screen shows only while the BME680 fails |
| Single shots at least 5 s apart; the commands' own times | Sensirion | `scd4x_limits.h`, the vendor's code | Kept, held by the host model |
| Partial refreshes not for long without a full one | LILYGO | `update_policy`, ADR 0019 | Kept: 10, 20 at most |
| A cell not discharged below its limit | the cell's maker | `power_policy`, `app_core.c` | Since 5f the device sleeps at 3.5 V until USB comes, drawing 0.27 mA, and 1.6 once the cell is under about 3.3 V (ADR 0054). Not seen on a cell yet, and nothing disconnects one |

Two consequences worth stating:

- **On USB, IAQ is new every 5 minutes instead of every 3 s**, and its calibration starts
  over once, when the mode changes: a state from one configuration does not fit another.
  The gain is that no redraw can make a call late any more. Done in 5c.
- **On USB, temperature and humidity between BSEC's calls come from the SCD41**, which
  measures every 5 s. The two sensors read 0.3-0.6 C apart, so the screen must not alternate
  between them: the BME680 gives the level and the SCD41 the movement (5c, ADR 0049).

### The SCD41 between two shots

Read 2026-12-23 in Sensirion's SCD4x datasheet (v1.7, April 2025) and its Sensor Operation Guide
(version 1, October 2026).

- **It stays powered and idle.** With `power_down` its self-calibration is not supported, and
  the first measurement after each `wake_up` must be discarded. At a shot every 5 minutes that
  second shot costs 57 mC, against the 39 mC (0.13 mA) that sleeping saves. The model above
  has the SCD41 idle already, so the autonomy does not change.
- **A wake takes it up as it is, without `init()`.** The driver's `init()` stops the periodic
  measurement and sends `reinit`, which reloads the settings from the sensor's EEPROM: the
  self-calibration's periods and the pressure, both only in its RAM, would have to be written
  again at every wake. And its readings are `VAL_WARMUP` for the minute after, so a battery would
  never show CO2. `init()` is for a loss of power and a failure. A change from USB to battery
  needs only the periodic measurement stopped (500 ms).
- **After a start its temperature and humidity are off for minutes** in periodic mode, by 1 C and
  3 % at first, as its warmth settles; the driver withholds them for 4 (`SCD4X_RHT_WARMUP_MS`),
  so that the screen's number moves with them from BSEC's second reading (ADR 0049, amended).
  A change between USB and battery changes its warmth too, without an `init()`. It must not reach
  the screen: there temperature and humidity move with the SCD41 again only once it has
  settled in the new mode, from a reading of the BME680's in that mode (ADR 0049, third amendment).
- **The self-calibration's scaling.** Both periods (44 hours at first, 156 after, multiples of
  4) count every single shot as 5 minutes. At one pace of 5 minutes they stay the factory's (ADR 0059); the
  shots beside it, some 53 a day, make the 156 hours some 132, and are left so (ADR 0053).
- **Whether a look counts as a shot, neither document says.** Taken as not counting, since it
  measures no CO2 (an ASSUMPTION). If it did, the period set for 6.5 days would pass in 2.4 in the
  dynamic mode, and the lowest CO2 of two days is seldom fresh air. To be asked of Sensirion
  before 5e.

## Decisions it needs (the owner's)

**Decided 2026-12-22**: every recommendation below, with P2 a heartbeat every hour; P1 since
then the default of a setting ("The interval and the dynamic mode").

| # | Decision | Recommendation |
|---|---|---|
| P1 | The wake interval on a battery | **300 s**: BSEC's ULP period, and the interval the SCD41's automatic self-calibration (ASC) in single shot assumes. Every wake measures both sensors; the screen and Home Assistant see a reading at most 5 minutes old. Shorter is possible for the SCD41 alone (BSEC's ULP stays at 300 s), at 93 mC a measurement: about 6 weeks at 120 s, 4.5 at 60 s (ESTIMATES) |
| P2 | The report interval on a battery | **At once for a change past the deltas or a status change; otherwise a heartbeat every hour** (the owner's idea and choice, 2026-12-22). Stable air then costs one join an hour. `expire_after` follows the heartbeat, about three hours. CO2's and IAQ's deltas are twice USB's (the owner's, 2026-12-24) |
| P3 | The rail on USB | **Down between redraws**: less heat by the sensors, about 0.2 W, and the rises at a USB pace prove it daily |
| P4 | The touch controller on a battery | **Asleep**; the button wakes the screen for a minute of taps |
| P5 | The SCD41 between shots | **Idle, always powered** (settled 2026-12-23; `power_down` before that, unless its datasheet asked to discard the first reading after `wake_up`). It does, and self-calibration is not supported with it ("The SCD41 between two shots"). After the cut-off, with no shot to follow, it is sent `power_down` (the owner's, 2026-12-25) |
| P6 | Redraw deltas on a battery | **Those of USB**: at most one redraw a wake, about 0.15 mA even at every wake |
| P7 | The cut-off | **3.5 V** (the owner's, 2026-12-25; about 3.3, the cell's own limit, until the board was seen to draw six times as much asleep under that): a last frame ("charge me"), then deep sleep with only USB and the button to wake it |
| P8 | The autonomy to aim for (the bench plan's decision 8) | **6 weeks or more** at P1 and P2, measured, not modelled |
| P9 | Addresses | **DHCP first**, the lease's time measured in 5e; a static address for the board is the owner's option if joins stay long |
| P10 | A board without the rework | **Refused by configuration**: `BOARD_SENSORS_ON_VDD3V3` in `board_config.h`, the rail kept up without it, as today |

## The branches

Each lands through a pull request, verified on the host first and then on the board,
like phase 4's. The order puts what USB benefits from first, and the refactor before what
it serves.

### 5a: USB sensed, the rail down when idle

**Landed 2026-12-22** (ADR 0043, PR #32). The board still owes a whole day on USB, the heat
against a reference thermometer, and the glass by eye with the budget of 10
(`board_log.md`, "USB sensed and the rail down").

- **`ports/port_power.h`.** `source()` (USB or battery, from G1) and `battery()` (the
  gauge's millivolts and percentage) for now. Its board implementation is `adp_power.c`
  over IO10 and the gauge's reader; the host's is `adp_power_sim.c`, a source and a
  voltage a script changes. A contract suite runs on both.
- **The status bar.** On USB a plug mark, and no percentage the charger's 4.22 V would
  fake. On a cell, the percentage as now (ADR 0040).
- **The rail down between flushes,** in the display adapter: the panel's lines low, then
  `PWR_EN` low; raised before the next flush, with its settling time. This needs
  `BOARD_SENSORS_ON_VDD3V3`, true on this unit by the rework.
- **CLKOUT off at boot,** one register (decision 12).
- **On the board:**
  - a day on USB with the card: no brownout among some 400 rises (`previous reset`
    lines, the adapter's count);
  - a partial refresh's latency with the rise in it;
  - the BME68x's temperature against the SCD41's and a reference, before and after
    (requirements 12's self-heating).

### 5b: `app_core`

Built 2026-12-23 (ADR 0047), verified on the host and for two hours on the board; the day
there is to come. It departs from architecture 6.1 in one thing: a step takes no event, since
what happened waits in its port.

- **What moves.** The orchestration both loops repeat goes into `core/app/app_core.c`:
  the sensor manager, the screen controller, `update_policy`, the reporter, the link's
  hold, the gauge and the recorder's watch. It is event in, actions and the next deadline
  out (architecture 6.1).
- **What stays.** `event_loop.c` and the simulator's loop keep only waiting and
  composition.
- **No change in behaviour:**
  - the simulator's CLI tests and golden frames unchanged, redraw logs byte for byte;
  - a host test of the core's loop. The firmware's has had one since ADR 0044
    (`tests/unit/test_event_loop.c`), whose cases go where the code goes;
  - `tests/scenario/` begins here.
- **On the board:** a day as before, the card's log alike.

### 5c: what survives a reboot

Built 2026-12-23 (ADR 0049, 0050), verified on the host and for an evening on the board, two
restarts and an update among it; a power cut and a day there are to come. It is what USB benefits
from already. What only a sleeping board needs has moved to 5d and 5e.

- **BSEC in ULP mode**, on USB as on a battery: the configuration, the source's period and its
  tolerance.
- **Temperature and humidity between its calls**: the sensor manager knows a slow source, whose
  value moves with another one's readings until its next.
- **BSEC's state across restarts**, in NVS every hour, with BSEC's own time going on by the wall
  clock. IAQ's accuracy no longer starts over at every update.
- **On the board:**
  - no `BSEC called late` line at any redraw, full ones included, and IAQ's accuracy back
    to `high` in ULP;
  - `restart` and an update keep IAQ's accuracy: both seen 2026-12-23, and `high` with them.
- **Corrected 2026-12-24**: BSEC's first reading after a start was 0.5 C low, 2.5 % high and its
  IAQ far too good, for five minutes (ADR 0049, amended). Seen right on the board at an update the
  same night.

### 5d: the battery cycle, in the simulator

**The first half**, built 2026-12-24 (ADR 0051), verified on the host:

- **`ports/port_storage.h`** (architecture 5.6):
  - `kv_*` over NVS on the board and a file on the host;
  - `retained_*` over RTC slow memory and a file;
  - a contract on both.
- **`persisted_state_t`** with its version and check, 4,240 bytes.
- **`app_core_prepare_sleep()`,** and the simulator's deep sleep as architecture 7.3 has it: what
  the chip has in its RAM wiped, the clock advanced, the core set up again from the retained block.
  A day of 288 such sleeps over the real drivers gives the bits of a day without one.
- **The sources through a sleep** (`port_sensor`'s `suspend()` and `resume()`), BSEC's instance and
  the SCD41's warm-up among what they keep; and **the frame on the glass drawn again** before a
  partial refresh. Both were 5e's here; the simulator needed them first.

**The second half**, built 2026-12-24 (ADR 0052), verified on the host and on the owner's
recordings:

- **The two settings** and their defaults in `core/config/`, stored with `kv_*`, set in the simulator
  by `--interval` and `--dynamic`. The console's commands went to 5e: before the board has a battery
  mode they would change nothing.
- **`core/app/power_policy.c`.** The modes are USB, battery, low and critical; the CO2 pace; and
  the dynamic mode's looks and thresholds. `core/app/duty_cycle.c` carries it out: the wake plan,
  the earliest of what is due.
- **The reporter's battery session**, from 5e: discovery when needed, a clean disconnect,
  `expire_after` from the mode, 30 s at most and growing waits after a failure. Without it there is
  no battery's day to count. `port_telemetry` says when nothing is on its way (`settled()`).
- **The SCD41's looks**: an optional call of `port_sensor`, `look()`, over
  `measure_single_shot_rht_only`, which the host's SCD41 model has too; and `set_interval()`, from
  which its driver chooses the periodic measurement or single shots.
- **`--power battery` and a battery profile** (`scenarios/battery_drain.csv`).
- **The energy model's figures** in one table of ESTIMATES, each naming its recording.
  The simulator prints the charge spent and the autonomy predicted.
- **Scenario tests for a day on a battery:**
  - 288 wakes and about 24 reports in still air; 864 wakes with the dynamic mode;
  - an event the looks catch, and one only the next full measurement does;
  - redraws bounded, none full unless due;
  - the predicted mAh a day;
  - nothing lost across the sleeps: the reporter's discovery now too.
- **The owner's recordings replayed** through the policy, locally: the table above from the
  code that will run, not from a script beside it. It holds for the measurements. **The reports were
  underestimated**: 107 a day by USB's deltas, half of them IAQ's, 0.4 mA where the model above has
  0.12-0.17, and so 49 days with a lean wake and 46 with the looks (63 and 60 since the fourth
  recording). ADR 0052 has what wider deltas would give. The owner doubled IAQ's on 2026-12-24: 85 a
  day, and 68 and 64 days; then CO2's, with what the extra measurements take for a move: 74, and 72 and
  67 days. By the charges measured since, 56 and 49.
- **On the board:** nothing yet; this is the model the board is then held to.

### 5e: the battery mode on the board

**The part that needs no board**, built 2026-12-24 (ADR 0053), tested on the host as far as a host
can:

- **The lean wake**: ESP-IDF's two options above, and the power probe's fourth program, which
  measures a bare wake and one with a look.
- **The board's deep sleep** (`platform/esp32_t5s3/board_sleep.c`): the timer, `ext0` on the button
  and `ext1` on IO10; the 74HC4094's lines and the panel's held through it.
- **A lean wake path** in `main.c`: no touch and no console; EPDiy at the first redraw, the Wi-Fi
  driver at the first report, the card once before the sleep; the SCD41's 5 s in light sleep.
- **`now_ms()` across a deep sleep** from the RTC timer. The `port_clock` contract has no case of
  it, which this plan had asked for: a contract does not live through a boot.
- **The card's recordings go on through a sleep**, in the same file.
- **The SCD41's self-calibration** set for the interval, and again when it changes; until 2026-12-28.
- **The fast join**: the last access point's channel and BSSID from RTC memory, and a scan if that
  fails. Attempts are bounded by the reporter's session (30 s, ADR 0052).
- **The network left to the reporter** on a battery.
- **The settings from the console**, which says what an interval under 5 minutes costs the SCD41; until 2026-12-28.
- **The button's interactive minute**, with a sign on the glass while touch works; USB plugged in
  returns to the continuous mode.
- **The settings from Home Assistant** (2026-12-27, ADR 0055): a number and a switch, whose commands the
  broker keeps until the device's next session. Seen on the board, on USB and on a battery, the same day, and removed
  the next: ten minutes gained too little for what they cost (ADR 0059).

**Still to build**, after the first run on the board:

- **The marker lines** of the power probe in a debug build of the battery firmware, for the recording
  below.
- **The CPU's sleep while a report is under way**: awake for its 7 s now. The recording says whether
  ESP-IDF's automatic light sleep is worth its cost there.

**On the board**, in this order:

1. The fourth recording (`docs/hardware/phase-5-bench-plan.md`): **done 2026-12-24**, 7.1 mC a wake with
   a look, so the dynamic mode is on by default.
2. The battery firmware on USB for an evening: nothing changed there.
3. The battery firmware on the cell for an hour with the card: **done 2026-12-24**, 72 minutes and 48 wakes,
   after a first try whose every sleep the button's pad ended at once, and a night of six hours, 227 wakes, on
   2026-12-25 (`board_log.md`, "The battery mode on the board").
4. A PPK2 recording of it for an hour against 5d's prediction, term by term: **done with 3**. A wake, a redraw
   and a report cost more than predicted, and the model has their charges since.
5. A day on the cell with the card: wakes, reports, redraws and IAQ's accuracy with BSEC in ULP; the
   SCD41's temperature against the BME680's in this mode, and at a change between USB and battery;
   `now_ms()` against SNTP and the BM8563; the time the lease takes. **Done 2026-12-26**, 29 hours with
   people about (`board_log.md`, "The battery mode on the board"): some 2.3 mA by the charges known, most
   of it more redraws and reports than the recorded days had.

### 5f: low battery and the cut-off

**The part that needs no cell run down**, built 2026-12-25 (ADR 0054), tested on the host:

- **Thresholds on the gauge:** low (reports hourly) and critical at P7, which 5d had, and now what
  critical does: what is under way ends, a last frame of its own, then deep sleep without a timer. The
  button changes nothing in it, and USB brings everything back.
- **The SCD41 is sent `power_down` in it** (the owner's, 2026-12-25), and woken by the next start.
- **Home Assistant has `battery`, `battery_mv` and `power_source`** in the state and their
  discovery (ADR 0029, amended).

**Waits for the run on a cell** (the owner's, 2026-12-25): a brownout's boot on a low battery taken for an
empty cell at once.

**On the board:** the three entities in Home Assistant, right on USB and on a cell, 2026-12-25; the
cut-off from a bench supply the same day, whose sleep draws six times as much under about 3.3 V as above, for
which P7 went up to 3.5, seen there too. Left: the cut-off seen on a cell run down, and its behaviour on the next USB plug.

### 5g: acceptance

- **A full cell run down to the cut-off** with the final firmware, the log's millivolts
  once a minute: the bench plan's discharge run, moved here.
- **What it gives:** the autonomy against the model, the gauge's table (`board_battery.c`'s
  ESTIMATE replaced) and the cut-off's voltage.
- **The result:** requirements 16's "Power profile documented and optimized".

## Considered, not planned: measuring on the ULP

The S3's ULP-RISC-V coprocessor could take the measurements while the main cores sleep
and wake them only when a reading moves. It is not planned, for three reasons:

1. **The sensors cost the energy, not the core.** An SCD41 single shot is about 57 mC
   whoever starts it. Continuous CO2 is the periodic mode's 13.4 mA, eight times the whole
   budget; even a shot every 30 s is 1.9 mA.
2. **BSEC runs only on the main core** (Bosch's Xtensa library), and its ULP mode needs
   a call every 300 s for IAQ. So the main core wakes every 5 minutes anyway.
3. **The bus is out of the ULP's reach.** The RTC I2C controller reaches only GPIO0-3
   (ESP-IDF's `ulp_riscv_i2c.h`), which here are the panel's strobe and data lines. The
   ULP would have to bit-bang GPIO17/18.

What the ULP could save is the main core's share of a measurement: about 34 mC waiting
in light sleep, and the wake's own cost, together perhaps 0.1-0.2 mA (ESTIMATE). If 5e
measures the wake as costly, the cheaper step is first a deep sleep through the SCD41's
5 s, then a deep-sleep wake stub (code in RTC fast memory that checks and sleeps again
without a boot), and only then the ULP.

## Risks

- **The internal RC slow clock.** The module has no 32 kHz crystal (`RTC_CLK_SRC_INT_RC`;
  GPIO15/16 are the card's), so deep sleep's timer drifts by up to some percent. BSEC's
  timing tolerance and the reports' pace need the wakes' times measured, and corrected
  from the BM8563 (20.8 ppm) if they drift.
- **EPDiy's init at a redraw wake.** About 1 MB of PSRAM and its LUT every time, cost not
  measured. If it is large, redraws on a battery may need to be rarer than P6.
- **The self-calibration's baseline.** The SCD41 takes the lowest CO2 of a period for outdoor
  air. A room not aired for a week, or periods scaled wrongly, would shift every reading
  after it by the difference; 5e checks the first week's lowest values. An airing shorter than
  the interval between two shots can pass unseen.
- **Joins that go wrong.** The access point's restart cost 65 s and refused PMKIDs on
  2026-10-23. On a battery that must cost one bounded attempt, not a minute of radio.
- **RTC memory's 8 KB.** It must hold `persisted_state_t`, the Wi-Fi cache and BSEC's
  state, and the build checks the size.
- **One unit's rework.** Another board, without it, resets at every rise of the rail.
  P10's flag keeps such a board on today's behaviour.
