# 54. The cut-off, and the battery in Home Assistant

Date: 2026-12-25

## Status

Accepted, phase 5f (`docs/phase-5-plan.md`, whose decision P7 it carries out). Verified on the host and
in the simulator; the battery's three entities in Home Assistant, on USB and on a cell; and the cut-off on the
board from a bench supply, under the old limit and the new one. No cell has been run down to it yet: the open items of
`docs/hardware/board_notes.md`. The SCD41's sleep is the owner's decision of the same day, and so is the
limit, 3.5 V where it had been 3.3: the first of those runs had shown what the board draws under it.

## Context

Nothing on the board protects a cell from over-discharge, and the owner's are bare 18650s
(`board_notes.md`, "The battery path"). ADR 0052 has the mode for it: 3.3 V or less for ten minutes was
critical, which only USB ends, and the device sleeps in it without a timer.

That sleep began with whatever was on the glass. E-paper keeps its picture without power, so the home
screen would have stood there for weeks with the readings of the last wake, which nobody could tell
from fresh ones. The core would also still have taken the wake's measurement and sent its report, from a
cell it had just found empty. And Home Assistant could not warn anybody: the state message had no battery.

## Decision

**The cell is empty at 3.5 V** (the owner's, 2026-12-25), and low at 3.6. It was 3.3, the cell's own limit.
But asleep the board draws 0.27 mA only while the cell has some 3.35 V, and 1.6 under about 3.3: most likely
its LDO, whose input is no longer above its 3.3 V output (`board_log.md`, "The cut-off on a bench supply"). So a
cut-off at 3.3 would have begun where the sleep gets six times as dear. 3.5 leaves some nine days before that.

**An empty cell is left alone, in one order.** What is under way ends: a measurement is collected, since
the sleep waits for it anyway, and a report closes its session with its goodbye, so that no will is
published. Nothing new begins. Then the last frame is drawn, after the radio and not beside it, and the
sleep after it has no timer.

**The last frame is a screen of its own** (`core/ui/screen_battery_empty.c`): an empty cell, "Battery
empty", "Connect USB to charge", and since when there have been no measurements, with the date, for it
may stand there for weeks. It has no reading at all. It takes the home screen's place in
`screen_controller` for as long as the cell is empty, it is drawn once, with a full refresh, and it answers
no touch; the sign that touch works (ADR 0025) is not on it.

**A panel that fails does not hold the sleep up.** Any other screen that did not get to the glass
keeps the device awake for three tries (`APP_CORE_FRAME_TRIES`; ADR 0044, amended), 3 s and three
flushes, and so it does here. The last frame has three of its own, whatever failed before it. Then the
device sleeps without it, and the next wake tries again.

**The button starts nothing.** It wakes the chip, which finds the cell empty as it was and goes back to
sleep: no minute awake (`battery_rest_awake_until()`), no measurement, no redraw. It costs a boot.

**A cell that recovers does not end it**, as ADR 0052 has it: at rest a cell rises by tens of millivolts.
USB does, at once: a whole boot, the home screen with a full refresh, the measurements and the network.

**The SCD41 goes to sleep too** (the owner's, 2026-12-25), by its own `power_down`: 0.13 mA of the 0.4 that the
board draws asleep (`board_log.md`, "The power probe on the board"). P5 rules that out between two
measurements, for the self-calibration's sake; here there are to be no more.

- It is an optional member of a sensor's port, `power_down()`. The core asks for it at this sleep and at no
  other, once every source has been suspended, so that what a measurement still has to end ends first.
- **No reset wakes the sensor**, which keeps its supply on this board. So `init()` finds it out by itself and
  depends on nothing remembered. By the datasheet only a `wake_up` brings it back. The board's own is woken
  by any command, which it refuses, and answers the next (`board_log.md`, "What the SCD41 does where its
  datasheet is silent"). So a sensor that refuses to say who it is is asked again; one that refuses twice and
  does not measure by itself is sent the `wake_up`.
- The button's boot leaves it asleep: it sends the sensor no command, and neither the other devices' traffic nor
  the boot's scan of the bus wakes it, as the board has shown.
- Its first measurement after that is discarded, as Sensirion asks (Sensor Operation Guide, version 1, Table 1):
  the driver's warm-up does it, a minute for CO2 and four for temperature and humidity.
- A sensor that refuses is left idle and does not hold the sleep up. The button's next wake tries again.

**No last report says goodbye.** The radio draws the most of all that the device does, and a cell this
empty is where that can sag the supply into a brownout, whose reset would lose the mode. Home Assistant
has been told of the battery every hour while it was low, and shows the entities unavailable three
heartbeats after the last report.

**The state message has the supply** (ADR 0029, amended): `battery` in whole percent, `battery_mv`,
`power_source`.

- `battery` is `null` on USB, where the node reads the charger and not the cell (ADR 0043), as the screen
  shows no percentage there. `battery_mv` is what the node reads on either supply.
- `power_source` is `usb`, `battery`, or `null` for a board that cannot tell.
- Each has an entity of its own among the diagnostics, `battery` with Home Assistant's battery class, by
  which an alert at a low battery finds it. `power_source` exists only on a board that senses USB.
- **They ride along and publish nothing by themselves.** A battery's report is an hour away at most, and a
  percent does not hurry. A change of the supply is reported already (ADR 0052).

**The log says when the mode changes**, and what the cell read then: `battery: power mode mode=critical
median_mv=...`, through `app_observer_t`. A change of screen names the supply as what asked for it.

## Considered

- **Measuring on, more rarely.** It buys hours, and the last percent of a cell is what the cut-off is for.
- **The last readings on the last frame**, marked as old. The date alone would tell them from fresh ones,
  and who looks from across the room reads the number.

## Consequences

- **The cut-off delays the harm and does not prevent it.** Asleep like this the board draws 0.27 mA, 6.4 mAh a
  day, until the cell is under about 3.3 V, and then 1.6 mA, 38 mAh a day (measured, 2026-12-25). Nothing can
  disconnect the cell. By the gauge's table that is some nine days, and then some two until the cell is
  damaged (ESTIMATES; 5g's discharge gives the curve). The frame asks for USB because it means it.
- **It costs about two days of some fifty** against 3.3 V, and by the gauge's table the device stops with 3 %
  left. The table is an estimate; 5g's has its 0 % at the cut-off.
- **After USB is plugged in CO2 is a minute away**, where an idle sensor had it in seconds.
- **The self-calibration loses what the sensor had not written to its EEPROM yet**: up to its last 48 single
  shots, four hours of them at the usual pace (the same guide, 4.3.2). A loss of power costs the same.
- **A firmware from before this** that is installed while the sensor sleeps wakes it without knowing, takes it
  for one that measures, and has no CO2 for some minutes, until it has started the sensor over (by its
  code; not tried).
- **A reset forgets that the cell is empty**: the mode is in RTC memory with everything else. The device
  then measures and reports as from a power-on until the gauge has read 3.5 V or less for its ten minutes
  again (602 s on the board). The RST button does that, and so does a brownout: a cell so worn that the radio pulls it
  down to the detector's 2.44 V could go round in that for as long as it has anything left. A boot after a
  brownout on a battery that already reads low could take the cell for empty at once. Not built: the
  owner waits for the run on a cell, which shows how far it sags (2026-12-25).
- `PERSISTED_STATE_VERSION` is 4: a state stored in the critical mode now says which screen is on the glass.

## How it is known

- `tests/unit/test_app_core.c`: the order of the last things, the frame that fails, the button, USB.
  `test_screen_controller.c`: the screen's place among the others, an update under way included.
- `tests/scenario/test_battery_day.c`: a cell that runs empty over the board's own drivers, left alone for
  a day, the button pressed in the middle of it, and USB.
- `tests/unit/test_scd4x_source.c`: the sensor asleep and woken over its model, what is refused meanwhile, the
  first measurement after it. `tests/contract/port_sensor_contract.c`: the same of any source that has a
  `power_down()`, on the board's own SCD41 too, in the test app. Its first run there, 2026-12-25, is what
  showed how the sensor wakes, and that the driver took it for one that measures; its second passed.
- `tests/contract/esp32/test_scd41_asleep.c`, on the board: that it sleeps on while the bus serves the others and
  through a scan's probe, and how soon a command wakes it.
- `tests/golden/test_golden_screen_battery_empty.c`: the frame, with a time and without.
- `tests/cli/simulator_battery.cmake`: the same from the command line, over a profile of the voltage.
