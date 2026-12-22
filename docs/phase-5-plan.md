# Phase 5: power and the battery mode

Written 2026-12-22, after the power probe's three runs (`docs/adr/0042-the-power-probe.md`,
`docs/hardware/phase-5-bench-plan.md`, `board_notes.md`'s open item "The power probe on the
board"). `docs/architecture.md` section 10 gives phase 5 as `power_policy`,
`persisted_state_t`, `adp_power` and cold-boot emulation in the simulator. This file breaks
that into branches, each ending on the board, and lists the decisions it needs. The
requirements it answers are 11 ("Power and energy consumption") and the fourth phase of 16:
"Power profile documented and optimized".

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
  SCD41 idles at 0.13 mA). Light sleep's is 2.9-3.1 mA. Deep sleep wins between wakes.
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
| Deep sleep's floor, the SCD41 idle | 0.81 mA |
| A measurement every 300 s, 93 mC | 0.31 mA |
| A heartbeat report every hour, 325 mC | 0.09 mA |
| Reports at once for changes, and the SCD41's bursts (a few events a day) | 0.03-0.08 mA |
| The card written at every wake, 11 mC | 0.04 mA |
| Redraws, some 50-100 a day: rise, partial, EPDiy's start after deep sleep (not measured) | 0.03-0.17 mA |
| The wake itself: ROM, bootloader, a lean start (not measured) | about 0.1 mA? |
| **Total** | **1.4-1.7 mA: 7-9 weeks; 1.25 mA, 10 weeks, with the SCD41 powered down and quiet air** |

The floor and the measurements are now three quarters of it. Reports less often than
hourly would gain days, not weeks.

The wake's own cost is the one term no recording has. Every probe boot ran EPDiy's init,
so it is measured first in 5e.

## The shape of the battery mode

- **Every wake is a cold boot.** Deep sleep loses the CPU, PSRAM and EPDiy's buffers;
  RTC slow memory (8 KB) is kept. What the next wake needs goes into `persisted_state_t`:
  - the sensor manager's schedule and last readings;
  - `update_policy`'s frame on the glass and its budget;
  - the reporter's last state and whether discovery went out;
  - the link's hold;
  - the battery gauge;
  - BSEC's state (180 bytes);
  - the Wi-Fi channel and BSSID.

  `app_core_prepare_sleep()` serialises them (architecture 4.2 and 6.1, ADR 0030's "not
  yet").
- **A wake does only what is due.**
  1. The sensors are measured with the rail down: the SCD41 single shot, the BME68x as
     BSEC's ULP mode asks, every 300 s (`bme680_iaq_33v_300s_4d` is in the archive).
  2. `update_policy` decides whether the glass needs the new reading. Only if it does are
     the rail and EPDiy started.
  3. A report is due every N minutes, or at once on a change past the deltas.
  4. Then deep sleep, until the earliest of the next measurement, report and BSEC call.
- **A partial refresh after deep sleep needs the frame on the glass,** which PSRAM lost.
  The core renders the persisted last-drawn reading into EPDiy's back buffer first, then
  the new one, and the difference stays a partial refresh. Without this, every
  battery-mode redraw would be a full refresh at 50-70 mC.
- **The pace adapts** (the owner's idea, 2026-12-22): after a CO2 reading that moved
  past its delta, the SCD41 alone is measured every 60 s until two readings in a row
  hold still, then every 300 s again. An event of 20 minutes costs some 2 C, about 0.02
  mA a day for each such event (ESTIMATE). BSEC keeps its 300 s whatever the pace. The
  SCD41's ASC counts measurements, not hours, so bursts shorten its period a little:
  its datasheet is to be read before the burst's length is fixed.
- **What wakes it:** the timer; the button (IO21, an RTC GPIO, pulled up: `ext0`, low);
  USB plugged in (IO10 through G1, an RTC GPIO: `ext1`, high). The touch controller
  cannot wake deep sleep: GPIO47 is not an RTC GPIO. On a battery it sleeps, and the
  button opens a minute in which the screen answers taps.
- **On USB the board runs continuously as today, with three changes:**
  - the rail down between redraws, for the heat as much as the current;
  - CLKOUT off;
  - no automatic light sleep while a host holds the console.

  Plugging USB in wakes the board into this mode; unplugging it starts the battery cycle.
- **MQTT on a battery** is a session per report: connect, the state, discovery only when
  it is needed, then disconnect cleanly. The will is then never published. Home
  Assistant's `expire_after` follows the report interval (about three of them), so values
  go stale if the device stops.
- **The card** is written at every wake: 11 mC from cold, 0.04 mA at 300 s. That is
  simpler than buffering rows in RTC memory and worth the cost.

## Decisions it needs (the owner's)

**Decided 2026-12-22**: every recommendation below, with P2 a heartbeat every hour.

| # | Decision | Recommendation |
|---|---|---|
| P1 | The wake interval on a battery | **300 s**: BSEC's ULP period, and the interval the SCD41's automatic self-calibration (ASC) in single shot assumes. Every wake measures both sensors; the screen and Home Assistant see a reading at most 5 minutes old. Shorter is possible for the SCD41 alone (BSEC's ULP stays at 300 s), at 93 mC a measurement: about 6 weeks at 120 s, 4.5 at 60 s (ESTIMATES) |
| P2 | The report interval on a battery | **At once for a change past the deltas or a status change; otherwise a heartbeat every hour** (the owner's idea and choice, 2026-12-22). Stable air then costs one join an hour. `expire_after` follows the heartbeat, about three hours |
| P3 | The rail on USB | **Down between redraws**: less heat by the sensors, about 0.2 W, and the rises at a USB pace prove it daily |
| P4 | The touch controller on a battery | **Asleep**; the button wakes the screen for a minute of taps |
| P5 | The SCD41 between shots | **`power_down`** (0.13 mA, 16 % of the floor), unless its datasheet asks to discard the first reading after `wake_up`: that would cost 57 mC a wake, more than it saves |
| P6 | Redraw deltas on a battery | **Those of USB**: at most one redraw a wake, about 0.15 mA even at every wake |
| P7 | The cut-off | **About 3.3 V**, the cell's own limit: a last frame ("charge me"), then deep sleep with only USB and the button to wake it |
| P8 | The autonomy to aim for (the bench plan's decision 8) | **6 weeks or more** at P1 and P2, measured, not modelled |
| P9 | Addresses | **DHCP first**, the lease's time measured in 5e; a static address for the board is the owner's option if joins stay long |
| P10 | A board without the rework | **Refused by configuration**: `BOARD_SENSORS_ON_VDD3V3` in `board_config.h`, the rail kept up without it, as today |

## The branches

Each lands through a pull request, verified on the host first and then on the board,
like phase 4's. The order puts what USB benefits from first, and the refactor before what
it serves.

### 5a: USB sensed, the rail down when idle

**Built 2026-12-22** (ADR 0043), branch `phase-5a-usb-sense-rail`; the board's day on
USB is still to come (`board_notes.md`, open item "USB sensed and the rail down").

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

- **`ports/port_storage.h`** (architecture 5.6):
  - `kv_*` over NVS on the board and a JSON file on the host;
  - `retained_*` over RTC slow memory and a file;
  - a contract on both.
- **`persisted_state_t`** with its version and check; `app_core`'s serialisation and
  restore.
- **BSEC's state across reboots**, the open item since phase 3d: kept in RTC memory
  across sleeps, and in NVS every few hours across a loss of power, weighing flash wear
  against calibration lost. That is useful on USB at once: IAQ's accuracy no longer
  restarts at every update.
- **`now_ms()` across a deep sleep** (two open items in `board_notes.md`): on the
  board, from the RTC timer, which runs through deep sleep, not `esp_timer`, which
  restarts. The `port_clock` contract gains the case.
- **On the board:**
  - `restart` and an update keep IAQ's accuracy;
  - a deep sleep keeps the monotonic clock, measured against SNTP and the BM8563.

### 5d: the battery cycle, in the simulator

- **`core/app/power_policy.c`.** The modes are USB, battery, low and critical; the wake
  plan, the earliest of what is due; and `allow_sleep`.
- **`app_core_prepare_sleep()`,** and the simulator's deep sleep as architecture 7.3 has
  it: the core destroyed, the clock advanced, the core rebuilt from the retained block.
- **`--power battery` and a battery profile** (`scenarios/battery_drain.csv`).
- **The energy model's figures** in one table of ESTIMATES, each naming its recording.
  The simulator prints the charge spent and the autonomy predicted.
- **Scenario tests for a day on a battery:**
  - 288 wakes, 96 reports;
  - redraws bounded, none full unless due;
  - the predicted mAh a day;
  - nothing lost across the sleeps: the frame on the glass, BSEC's state, the
    reporter's discovery.
- **On the board:** nothing yet; this is the model the board is then held to.

### 5e: the battery mode on the board

- **`adp_power`'s sleeps:** deep sleep with the timer, `ext0` on the button and `ext1`
  on IO10; the 74HC4094's lines and the panel's held through it.
- **A lean wake path** in `main.c`: no EPDiy, no Wi-Fi and no touch unless due; the bus
  up with the rail down; the card written at each wake.
- **The frame on the glass re-rendered** before a partial refresh (above).
- **BSEC in ULP mode on a battery** and LP mode on USB. Switching between them, and
  whether its calibration survives the switch, is read in Bosch's integration guide
  first: a spike before the code.
- **The SCD41 in single shot,** with `power_down` if P5 says so.
- **A fast join:**
  - the channel and BSSID from the retained block;
  - the lease's time measured;
  - attempts bounded per wake, so a missing access point costs one bounded try and the
    next report waits.
- **The reporter's battery session:** discovery when needed, a clean disconnect,
  `expire_after` from the mode.
- **The button's interactive minute;** USB plugged in returns to the continuous mode.
- **On the board:**
  - a PPK2 recording of the battery firmware for an hour, the marker lines kept in a
    debug build, against 5d's prediction term by term (the wake's own cost first);
  - then a day on the cell with the card: wakes, reports, redraws and IAQ's accuracy
    with BSEC in ULP.

### 5f: low battery and the cut-off

- **Thresholds on the gauge:** low (reports hourly), and critical at P7 (a last frame,
  then deep sleep without a timer).
- **Home Assistant gains `battery`, `battery_mv` and `power_source`** in the state and
  their discovery (ADR 0029 has none yet).
- **On the board:** the cut-off seen on a cell run down, and its behaviour on the next
  USB plug.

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
- **BSEC across mode switches.** If a switch between ULP and LP loses calibration, a USB
  plug costs IAQ's accuracy; the spike in 5e decides it.
- **Joins that go wrong.** The access point's restart cost 65 s and refused PMKIDs on
  2026-10-23. On a battery that must cost one bounded attempt, not a minute of radio.
- **RTC memory's 8 KB.** It must hold `persisted_state_t`, the Wi-Fi cache and BSEC's
  state, and the build checks the size.
- **One unit's rework.** Another board, without it, resets at every rise of the rail.
  P10's flag keeps such a board on today's behaviour.
