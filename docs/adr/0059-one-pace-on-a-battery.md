# 59. One pace on a battery

Date: 2026-12-28

## Status

Accepted, phase 5e (`docs/phase-5-plan.md`). Supersedes ADR 0055, the battery's settings from Home Assistant, and
the paragraph "Two settings of the owner's" of ADR 0052. Verified on the host, and seen on the
board on 2026-12-28 (`docs/hardware/board_log.md`, "The battery mode on the board").

## Context

A battery's device had two settings: the interval between two measurements, 1 to 10 minutes, and the dynamic mode,
the looks at temperature and humidity between two of them. They could be set at the console and from Home Assistant.
Once both had been seen working, the owner asked which values were worth offering, and the 32 recorded days of ADR
0052 were played through the simulator at each. Averages of a day; the days a cell lasts are ESTIMATES, on 2,060
usable mAh:

| CO2 every | Looks | mA | Days, the worst and the best | Wakes | CO2 measured | CO2 off by over 100 ppm |
|---|---|---|---|---|---|---|
| 100 s | not in time | 2.38 | 36, 33 to 39 | 867 | 868 | 0.10 % of the time |
| 200 s | yes | 1.91 | 45, 40 to 50 | 867 | 453 | 0.15 % |
| 200 s | no | 1.82 | 47, 41 to 52 | 583 | 439 | 0.26 % |
| **5 minutes** | **yes** | **1.74** | **49, 42 to 56** | 867 | 326 | **0.18 %** |
| 5 minutes | no | 1.54 | 56, 48 to 64 | 295 | 296 | 0.46 % |
| 10 minutes | yes | 1.63 | 53, 45 to 60 | 869 | 211 | 0.36 % |
| 10 minutes | no | 1.40 | 61, 53 to 71 | 300 | 157 | 1.53 % |
| 15 minutes | yes | 1.60 | 54, 46 to 61 | 872 | 177 | 0.53 % |
| 15 minutes | no | 1.36 | 63, 54 to 74 | 303 | 112 | 2.93 % |

- **Longer gains little.** With the looks, ten minutes are worth four days of 49, and fifteen one more. BSEC wakes
  the board every 300 s whatever the setting, and the deep sleep, the redraws and the reports cost the same.
- **Shorter gains little too**, and wears the SCD41: the memory of its self-calibration is made for a shot every
  five minutes and lasts proportionally less at more (Sensirion's operation guide, 4.2.4), two thirds of the
  sensor's life at 200 s.
- **Without the looks CO2 is off for longer.** At five minutes they cost seven days, and take the time in which the
  screen is off by over 100 ppm from 6.7 minutes a day to 2.6.
- **At any other interval the self-calibration's periods have to be rewritten**, and fresh air for less than the
  interval may go unnoticed by it (the same guide, 4.2.2).

And the two settings cost code: a letterbox at the broker that the device empties, a subscription and a promise of
`port_telemetry` for it, two entities, a record in flash, a console command, and the SCD41's periods.

## Decision

**A battery's device measures every five minutes and looks twice between two measurements, always.** The pace is a
constant, `DUTY_CYCLE_BATTERY_MS` (`core/app/duty_cycle.h`), one for every source: the interval that both makers
design for. The extras of ADR 0052 stay as they are, CO2's minute among them. A low battery still has no looks.

**The settings go, and all that was there for them**: the record in flash, `--interval` and `--dynamic` of the
simulator, `settings` at the console, the number and the switch in Home Assistant with their commands, `interval` and
`dynamic` in the state message, and `settled()`'s promise about what the broker kept. ADR 0055 stays as the record
of how a command reaches a device that sleeps, for the day when something else needs one.

**The SCD41 keeps the factory's self-calibration periods**, which are made for single shots five minutes apart, and
the driver writes none. `main.c` refuses to build when the battery's pace is not
`SCD4X_CALIBRATION_INTERVAL_MS`: whoever changes the one is told of the other.

**A source without `look()` is not woken for a look.** With the dynamic mode off for such a device the question
had not come up.

The layout and the units (ADR 0058) are another matter and stay: they are chosen on the device.

### Not taken

- **Five and ten minutes as a choice of two**, or a switch for the looks alone. All of the code above would have
  stayed, for four days or seven of a cell.
- **The interval as a Kconfig symbol.** Nobody would set it, and the self-calibration would have to follow it.

## Consequences

- **The 61 days of ten minutes without looks are not to be had** any more, nor a slower pace for a week away from
  home. What still lengthens a cell's life is the time between two reports and the redraws' deltas (`board_notes.md`,
  open items, "What a battery redraws and reports for").
- A device that was set to something else goes to five minutes with this firmware. Its old record stays in the
  flash, read by nobody.
- **An SCD41 whose periods an earlier firmware changed keeps them** in its RAM until its next `reinit` or loss of
  power, and a sensor that a reset finds measuring is not started over (ADR 0015). On USB the earlier firmware had
  put the factory's back, so it is only a device updated on a battery that may carry them on.
- **Home Assistant keeps the two old entities** until their configs are taken off the broker, once for each device: an
  empty retained message to `homeassistant/number/<device id>/interval/config` and to
  `homeassistant/switch/<device id>/dynamic/config`. The firmware does not do it: it would be code for one evening.
- The mosquitto ACL's `homeassistant/+/%c/#` could be `homeassistant/sensor/%c/#` again. It does no harm. *Since 2026-12-31 it is
  needed again*: the firmware's entity is an `update` (ADR 0067).
