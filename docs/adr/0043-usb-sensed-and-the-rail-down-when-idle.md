# ADR 0043: USB sensed, and the rail down when idle

Status: accepted, 2026-12-22. Phase 5a (`docs/phase-5-plan.md`).

Amended 2026-12-27 by ADR 0057: on USB the bar shows a bolt in the battery and about
how full the cell is, in quarters, and no longer the word "USB". A change of the quarters
redraws, four times a charge at the most.

## Context

The power probe's three runs (ADR 0042) left the firmware three things to do
before any battery mode:

- **The board can tell USB from a cell** through G1, the owner's divider from
  VBUS to IO10, but nothing read it except the probe's boot line. The status
  bar showed a percentage from the cell's divider, which on USB reads the
  charger's float, 4.22 V, with a cell or without: "Battery 100 %" on a board
  with no battery. And `air_reading_t.charging` was a field nothing set and
  nothing drew, which `update_policy` compared anyway (the open item on it).
- **The switched rail costs 58-64 mA** and, since the owner's rework (two
  100 uF across `C2`, the sensors moved to `VDD3V3`), carries only the panel.
  The probe's third run raised it 30 times after it was really down, with no
  reset. It can be down whenever the panel is not driven, on USB too: that
  takes about 0.2 W off the board beside the sensors (requirements 12's
  self-heating).
- **The RTC's CLKOUT** has run since the chip's power-on into `R38`, 10 kOhm on
  `VDD3V3`, about 165 uA (the schematic, read 2026-12-22).

## Decision

**`ports/port_power.h`, two calls for now.** `source()` says USB, the battery,
or UNKNOWN for a board that cannot tell; it never waits. `battery_mv()` reads
the battery's node: HAL_OK and the millivolts; HAL_ERR_BUSY when Wi-Fi holds
ADC2; HAL_ERR_NOT_READY without a converter. The sleeps architecture 5.6
sketches come in 5e, into the same port and contract.

- **On the board:** `platform/esp32_t5s3/adp_power.c`, with IO10 as a digital
  input (G1 is the pull-down) and the cell's divider through `board_battery.c`'s
  burst.
- **On the host:** `platform/host/adp_power_sim.c`, a source and millivolts the
  simulator's `--power usb|battery:<mv>` or a test sets.
- **The contract,** `tests/contract/port_power_contract.c`: on the host with
  eight broken wrappers caught; on the board in the test app, where nobody
  unplugs USB, so the supply's changes are reported as not exercised.

Two board facts, both 1 on this unit, guard what follows:
`BOARD_USB_SENSE_FITTED` (G1) and `BOARD_SENSORS_ON_VDD3V3` (the rework). The
plan's P10: a v2.4 without them keeps today's behaviour.

**`core/app/power_status.c` fills the reading's three power fields.**
`power_source`, which replaces `charging`, and the gauge's percentage and
millivolts (ADR 0040), read through the port when the gauge is due. The
firmware's battery hook and the simulator's loop call it after each poll.
The hook also logs a change of source at once, and the minute's
`battery: sample` line gains `source=`.

A change of source starts the gauge over, so that the same step reads the cell.
The gauge's median would otherwise hold for most of a minute the bursts read on
the other supply. On USB that is the charger's float, about 4.22 V, which a cell
just unplugged does not hold. Seen on the board on 2026-12-22: after an unplug
the bar showed "Battery 100 %" and stepped down a minute later.

**On USB the bar says "USB"** in the battery's place, and the diagnostics
screen "USB" and the node's millivolts.

- **What `update_policy` compares.** It compares the source as a status: a
  plug or an unplug redraws. It compares the battery's percentage, status and
  accuracy only between two frames that both draw it. On USB a charging cell
  moves the gauge with nothing on the glass to show it, and a redraw for that
  would find an empty diff and spend the loop's backoff (the old open item on
  `charging`, closed).
- **Golden frames:** new `screen_home_usb` and `screen_diagnostics_usb`. The
  others are unchanged, since a reading without a port is UNKNOWN.

**The rail down between flushes** (`adp_display_rail_idle_off()`), in the usual
firmware on a board with `BOARD_SENSORS_ON_VDD3V3`.

- **After each drive:**
  - the panel's data bus and its CKV, STH and CKH are taken from EPDiy's
    peripherals as plain GPIOs and driven low, their GPIO-matrix routing and
    output enables kept;
  - then `PWR_EN` is cleared through `board_power_switched_3v3()`.
- **Before the next drive:**
  - `PWR_EN` is raised with the lines still low, the rise the third run
    counted clean;
  - `BOARD_SWITCHED_3V3_SETTLE_MS` (50 ms) is waited, long enough for the
    boost's outputs, which charge in about 10 ms;
  - the routing is written back, each line's enable through the set and clear
    registers, so nothing other tasks changed meanwhile is undone. EPDiy runs
    no init: its own copy of the register still has `PWR_EN` set, and its
    `epd_poweron()` finds the rail already up.
- **The PSRAM hold.** The composition's hook holds the log off PSRAM through
  the rise (`log_tee_hold()`), phase 3f's rule. The rework made the dip small,
  and the rule costs nothing to keep.
- **Where it is not enabled.** The power probe and the calibration image step
  the rail themselves and never enable this.

**CLKOUT off at every boot**, one register after the RTC is read. The chip's own
power-on turns it back on.

## Consequences

- **Every redraw now waits for the rise:** about 50 ms, and some 5 mC on a
  cell (the third run). On USB the energy is nothing; the latency is a tenth
  of a partial refresh's.
  - **Measured on the board, 2026-12-22:** from the decision to the flush's
    start, 140 ms against 80 before, a median over 86 partial redraws. The wait
    is on the event loop's task, so a BSEC call due in it comes late more often:
    7 of about 20 partials in a visit to the diagnostics screen.
  - **Amended the same day: the rail rises as the redraw is decided.** The
    event loop's redraw hook (`event_loop_deps_t.around_redraw`) calls
    `adp_display_rail_prepare()` before rendering and
    `adp_display_rail_release()` after.
    - What the pump waits now is only `BOARD_SWITCHED_3V3_INRUSH_MS`, 15 ms
      (an ESTIMATE). Through it the log stays off PSRAM and the frame is not
      rendered into the framebuffer, which is in PSRAM too: phase 3f's rule.
    - The rest of the 50 ms passes while the frame renders, about 80 ms. The
      flush waits only for what is left of it, normally nothing.
    - A redraw that finds nothing to flush lowers the rail again. Its lines
      were never handed back, so only `PWR_EN` changes.
    - Every other flush raises and settles the rail itself, as before.
    - Seen on the board the same day: from the decision to the flush 100 ms,
      against 138 with the settle on the flush and 81 before this ADR. The 15
      ms wait takes two of the scheduler's 10 ms ticks, so the rail now costs
      some 20 ms a redraw where the settle cost about 58.
    - What it does not do: a BSEC call that a redraw makes late is late by some
      40 ms less, but no call that was late is now on time. Most such calls
      come from the event loop's timing, not the rail (`board_notes.md`, open
      item "USB sensed and the rail down").
- **The blue LED** (`LED7`, on the switched rail) now lights only while the
  panel is driven. A board that looks dark between redraws is working.
- **Rises at USB's pace,** some 200-400 a day by the card's logs of redraws,
  each one the rise that used to reset the chip. The adapter logs its count at
  the first rise and every hundredth after. A day on USB with the card is the
  board check (`board_notes.md`, open item "USB sensed and the rail down").
- **What a redraw costs on USB:** the rail is down about 99 % of the time.
  The board on USB should draw some 60 mA less and warm the sensors less. No
  instrument here measures USB's current; the temperature is the
  recordings' to show, against a reference beside the board.
- **The gauge on USB** still samples and logs, and its percentage is in the
  reading for the minute's line, but nothing draws it, and MQTT carries no
  battery yet (5f).
- **A board without G1** shows the gauge's percentage as before. One without
  the rework keeps the rail up as before.

## Second amendment, 2026-12-22: a partial redraw lets a due sensor go first

**Withdrawn 2026-12-23**: a redraw waits for no sensor any more. The reason was BSEC's
187 ms. Since ADR 0049 BSEC tolerates 18.75 s, and the SCD41's reading never needed the
wait: it keeps until it is read. `core/app/redraw_hold.c`, `BOARD_EPD_REDRAW_HOLD_MS` and
the log's `held_ms` are gone. What follows is how it was.

The early rise made late BSEC calls shorter, not fewer. The card's log of that
day has 40 of them. Partial redraws made 24, each decided shortly before the
call was due, and the call waited for the panel. In 10 of the 24 the loop had
woken for that very call and was 1-34 ms early, because its wait is rounded
down to the scheduler's ticks.

The owner chose that a partial redraw waits for such a sensor:

- **The rule.** A partial redraw due now waits while the next sensor deadline
  falls within `BOARD_EPD_REDRAW_HOLD_MS`, 500 ms (a CHOICE), of the moment it
  first became due. The 500 ms bounds the whole wait: a second sensor inside
  the same window is waited for too, one past it is not.
- **What never waits:** full refreshes, so every change of screen by a tap or
  the timeout; the first frame; a firmware update's progress, whose writer is
  waiting for the acknowledgement.
- **Where it is.** The decision is `apps/firmware_esp32/main/redraw_hold.c`,
  pure and tested on the host. The event loop applies it, because the reason
  for it is the event loop's: the flush runs on the task that polls the
  sensors. `core/` and `update_policy` are unchanged, and so is the simulator.
  **Since ADR 0047** it is `core/app/redraw_hold.c`, applied by the core's loop,
  and the board's composition says how long: 500 ms, none in the simulator.
- **Which sensor it is, the loop does not know.** The sensor manager gives the
  earliest deadline of all sources, so a redraw also waits for the SCD41,
  whose timing does not need it. The frame then carries the newer value.
- **The cost** is a redraw up to half a second later. A model of the two
  sensors' schedules with decisions at random moments (an ESTIMATE) holds one
  partial in three, 95 ms on average over all of them. In the same model the
  share of partials that make BSEC's call late falls from 12 % to under 1 %:
  what is left is a call due just past the window of a redraw that waited for
  something else.
- **In the log,** `held_ms` on each `decision` line, 0 when it did not wait.

Seen on the board the same day, 3.3 hours: no BSEC call made late by any of 191
partial refreshes, against 22 of 330 before; one in five waited, 48 ms on
average over all of them, under the model's estimate (`board_notes.md`, open
item "USB sensed and the rail down").

## Not decided here

The battery mode itself, deep sleep and the port's sleeps (5e); battery and
power source in Home Assistant (5f). **Since**: ADR 0051 to 0054.

A full refresh still makes BSEC's call late when one falls inside its 1.9 s.
Waiting the same half second would not clear it. The flush off the event
loop's task would (ADR 0020, "Timing"); nothing yet shows it is needed.
