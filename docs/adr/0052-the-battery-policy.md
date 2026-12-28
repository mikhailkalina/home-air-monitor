# 52. The battery's policy

Date: 2026-12-24

## Status

Accepted, phase 5d, second half (`docs/phase-5-plan.md`, whose decisions P1, P2, P6 and P7
it carries out). Verified on the host, in the simulator and on the owner's recordings; the board runs
by it since phase 5e (ADR 0053). Its first hour there, 2026-12-24, kept the pace below, but with
somebody near the device most of its measurements were extra ones, and a wake, a redraw and a report cost
more than the model had (`docs/hardware/board_log.md`, "The battery mode on the board"). After it the owner
doubled what counts as CO2 that has moved, for the extras and for the reports. The model has had that
hour's charges since 2026-12-25, and the days in the tables below are by them.

**Amended 2026-12-28 by ADR 0059**: the two settings are gone. CO2 is measured every 5 minutes, and the looks, the
"dynamic mode" below, are always on, but for a low battery. The tables keep the other intervals, as what was weighed.

**Amended 2026-12-28**: a report follows a CO2 measurement, and a broker that does not answer is asked once more
("A report follows a CO2 measurement" and "A second attempt at the broker" below).

## Context

A battery's day is a few seconds awake every five minutes. What the device does in them --
which sensor it asks, whether it draws, whether it joins the network -- decides whether a
cell lasts six weeks or six days. ADR 0051 made the sleep possible; this decides what the
device wakes for, what it does then, and how that is known to be affordable before a board
has tried it.

## Decision

**Two modules, one that decides and one that does.** `core/app/power_policy.c` is pure: from
the supply it makes a mode, and from the last readings what is wanted between two regular
measurements. `core/app/duty_cycle.c` carries that out on the sensor manager and says when to
wake.

| Mode | When | Sensors | Reports |
|---|---|---|---|
| USB | USB is sensed, or the supply is unknown | the composition's intervals | one session, kept |
| battery | no USB | CO2 and the BME680 every 300 s, the extras below | one session each: for a change, or the hour |
| low | 3.6 V or less, until 0.1 V more | the same without looks | for a status, or the hour |
| critical | 3.5 V or less for ten minutes | none | none: a last frame, and it sleeps until USB comes (ADR 0054) |

3.5 V is P7's, 3.3 until 2026-12-25 (ADR 0054). 3.6 V, 3.5 until then, is an ESTIMATE until a cell has been run
down (5g). The ten minutes keep
a report's current, which sags a cell for seconds, from ending its life early; the gauge's
median of five comes before them, so at a wake in five minutes an empty cell is left alone
some 25 minutes after, about 1 mAh later.

**Two settings of the owner's** (until ADR 0059), in `core/config/settings.h`, kept by `port_storage`: the
interval between full measurements, 1 to 10 minutes, 5 by default, and the dynamic mode, on by
default since 5e measured what a wake costs (2026-12-24, ADR 0053). The simulator sets them with
`--interval` and `--dynamic on|off`, the board's console with `settings`.

**The extras.** After CO2 has moved by more than 100 ppm from one measurement to the next, the
SCD41 alone is measured every minute until two readings in a row hold still. It was 50, the
display's delta, until the first hour on the board: beside a person half of a single shot's steps
pass 50 with nothing going on, and each began the minutes anew. In the dynamic
mode the SCD41 takes a look at temperature and humidity 100 s and 200 s after a measurement
(`measure_single_shot_rht_only`, 50 ms), and if either has moved by 0.1 C or 0.5 % since the
last full one, a measurement follows at once. An extra closer than half its own wait to the
next regular measurement is left out.

**A look is an optional call of `port_sensor`**, `look()`, not a mode of the driver: it comes
between two measurements, starts nothing and ends nothing. `set_interval()`, optional too,
tells a source how often it will be asked. From it the SCD41's driver chooses between its
periodic mode and single shots, which is the sensor's own business and no composition's.

**One wake for all that is due within ten seconds.** A wake cost as much as half a measurement then,
and is still a boot now. The
BSEC source has its own times, which may not be moved; so the CO2 source's are moved towards
them, by a tenth of its interval at most each time, until one wake serves both.

**A wake shows and sends what it measured.** While a reading is seconds away, neither a redraw
nor a report begins: it would carry the reading the device went to sleep with, and be followed
by another. Then the redraw comes first and the report after it, since the panel and the radio
each draw the most the cell gives. A tap or an update from the card waits for nothing.

**A session per report.** The reporter brings the network up itself, connects, says `online`,
whatever discovery is owed and the state, once; waits until the broker has all of it; says
goodbye, so that the will is not published; and takes the network down.

- **`port_telemetry` gained `settled()`**: nothing accepted is still on its way. `publish()`
  returning `HAL_OK` says only that the adapter's queue took it, and the radio must not go off
  over a queue.
- **30 s at most**, 7 of which the board needs, and 6 for each of two attempts at the broker ("A second attempt at
  the broker" below). What fails is owed whole, and tried again
  after 5 minutes, 10, 20, 40, then every hour: a night without Wi-Fi costs some twelve
  attempts.
- **Discovery** goes out in the first report, when the supply changes -- `expire_after` is
  three heartbeats, and the heartbeat is another -- and once a day. Home Assistant's birth is
  not listened for: nobody is there to hear it.
- **The heartbeat goes out up to 150 s early**, so that the wake nearest to the hour takes it.
- **The screen shows how the last report went**, at once: there is no minute to hold it for
  (ADR 0031), and no state between two reports. Since ADR 0057 one that the broker has is
  `LINK_SENT` and no longer `LINK_ONLINE`, and a session that did not get so far `LINK_FAILED`.

**The deltas are USB's**, for the redraws (P6) and for the reports, but for CO2's and IAQ's in the reports,
which are twice as large: 100 ppm and 10. The reports' have a price, below.

**`--power battery` in the simulator now sleeps** whenever it may, as the board will;
`--deep-sleep` is gone, since a battery that stays awake is nobody's device.
`--power profile:<file>` plays a supply that changes (`scenarios/battery_drain.csv`).

## A report follows a CO2 measurement

Amended 2026-12-28. A report that was due but held by the least time between two of them went out at the
first wake after it, a look among them, which measures no CO2; and awake after a press of the button, whenever
the four minutes were over. In 31 hours on the board, 2026-12-25 and 26, 13 of 136 reports went out so, with
CO2 100 to 200 s old and the next measurement as near; two of them were more than 100 ppm off, and Home
Assistant had to wait four minutes more to hear of it. Two on the evening of the 26th began 15 s before the
end of a measurement.

**On a battery a report goes out only after a CO2 measurement**: `duty_cycle_co2_awaited_ms()` says until when
to wait, `reporter_wait_until()` holds the report. It is for a change, the hour and the next try after a
failure alike.

- **What will not come is not waited for**: no CO2 source, one that fails, or a next measurement more than 5
  minutes away.
- **The first report on a battery waits for nothing**: until it is there Home Assistant goes by USB's
  `expire_after`, 3 minutes.
- **A reading is the wake's own for 15 s**, by its own time, which goes through a sleep: a wake gathers what
  is due within ten seconds and may redraw the whole panel before it reports.
- **It adds no wake**: the wait's end is the measurement's time, for which the device wakes anyway.
- **What is left as it is**: a measurement that comes half a minute after a report, 5 times in those 136, by
  31 to 77 ppm. To wait for it would hold up every other report.

On the owner's 32 recorded days, before and after: CO2 older than 15 s went from one report in ten to none;
77 reports a day and 76; 1.74 mA and 1.73; Home Assistant more than 100 ppm off 1.54 % of the time in
both. What a held report loses by waiting it gains by what it then carries.

## A second attempt at the broker

Amended 2026-12-28. A broker that did not answer cost a report its whole 30 s with the radio on, though esp-mqtt gives
up after 5: on the board, once in 44 reports, 18 s of radio for nothing, some 1.4 C by an ESTIMATE. The next report
then had to join the network again, which is most of what one costs.

**The broker has 6 s to answer. If it does not, the reporter lets go, waits a second and asks once more over the same
network**; after the second time the report has failed as before, and the next is 5 minutes away, then 10, 20, 40, an
hour.

- **Only for a broker that did not answer or refused.** A session that was there and broke is a failure at once:
  how much of the report arrived is not known, and the next one says all of it.
- **6 s is what the measurements leave room for**: the first attempt of 264 sessions on the board took 2.7 s at the
  most and 0.23 as a rule. It is more than esp-mqtt's own 5, so its client is idle when it is stopped.
- **The pause is a deadline of the step's**, not a wait in the core. It is there for the adapter, which stops the old
  client first and starts the next one after it; what the broker still says to the old one counts for nothing
  (`adp_mqtt_pure.h`).
- **30 s stay the bound of the whole report**, whatever its network left of them.
- **The screen is told once**, how the report ended. The log has both attempts.
- **On USB nothing changes**: there the session is sought for as long as it takes, at growing waits (ADR 0030).

A broker that is away costs 13 s of radio after the join at each try, where it was the rest of the 30: seen on the
board the same day. It costs as much when the broker's host refuses the connection at once, for the port says only
that there is no session.

## What it costs

`platform/host/energy_model.h` has the charge of each thing a battery's device does, one table,
measured but for two terms: the battery firmware's own wakes on the board, 2026-12-24, by a Power
Profiler. The simulator and the scenario tests count what happened and print the mAh by term and the
days a cell would last. The model of the plan and this code agree term by term (`test_energy_model.c`).

**The owner's recordings**, 32 whole days from 2026-11-01 to 12-18, played through the
simulator: the code that will run, not a script beside it. They are private and were analysed
on the owner's machine alone. Averages of a day; the days a cell lasts are ESTIMATES, on 2,060
usable mAh:

| Settings | Wakes | CO2 measured | CO2 off by over 100 ppm | Redraws, full among them | Reports | mA | Days, the worst and the best |
|---|---|---|---|---|---|---|---|
| every 5 minutes | 296 | 297 | 0.46 % of the time | 110, 10 | 73 | 1.5 | 56, 48 to 63 |
| **... and the looks, the default** | 867 | 326 | 0.18 % | 119, 11 | 77 | 1.7 | 49, 42 to 56 |
| every 10 minutes | 301 | 158 | 1.53 % | 111, 11 | 74 | 1.4 | 61, 53 to 70 |
| ... and the looks | 869 | 211 | 0.36 % | 121, 12 | 77 | 1.6 | 53, 45 to 60 |
| every 2 minutes | 867 | 723 | 0.13 % | 128, 12 | 78 | 2.2 | 39, 35 to 42 |

The last two were added on 2026-12-27, when Home Assistant could set them (ADR 0055); the others came out as
before. Under two and a half minutes the dynamic mode changes nothing: the next measurement is always closer than
a look and half its wait.

Of the default's 42 mAh a day the sensors take 12, the reports and the deep sleep 10 each, the redraws and
the wakes 4 each, the card 1. By the power probe's charges, before the firmware had been recorded, the
same days had come to 72, 67 and 82: a wake was 4.7 mC of a bare boot where the firmware's is 17, a partial
redraw 17 where it is 122, a report 325 where it is 475.

With 50 ppm for the extras and for the reports, as it was for some hours of 2026-12-24, the same days had
318, 344 and 186 measurements of CO2 and 83, 85 and 82 reports. With IAQ's delta for the reports at USB's
5, as it was before that, they had 107 or 108 reports.

The measurements and what they miss were the plan's at 50 ppm, whose own simulation had 0.41-0.45 %, 341
shots and 0.20 %. The reports are not: the plan reckoned with the hour's 24 and a few events,
and the recordings had 107, 0.6 mA in all, half of them for IAQ and a quarter for CO2.
So the deltas were looked at again.

**Wider deltas for the reports were tried on the same days**, with the looks on. What Home
Assistant shows, against the air. The days here are from the reports' counts, 475 mC each, beside the
default's 49, not from runs of their own:

| Deltas: CO2, temperature, humidity, IAQ | Reports | Days | CO2 off by > 100 ppm | IAQ off by > 10, > 20 |
|---|---|---|---|---|
| 50 ppm, 0.2 C, 1 %, 5: USB's | 108 | 44 | 0.70 % | 4.3 %, 1.5 % |
| **50, 0.2, 1, 10: chosen first** | 85 | 47 | 0.73 % | 7.5 %, 1.5 % |
| **100, 0.2, 1, 10: chosen then**, with 100 for the extras too | 74 | 49 | 1.6 % | 8.0 %, 1.4 % |
| 50, 0.2, 2, 10 | 79 | 48 | 0.75 % | 7.9 %, 1.6 % |
| 100, 0.5, 2, 10 | 65 | 51 | 1.7 % | 8.8 %, 1.6 % |
| 100, 0.5, 2, 20 | 51 | 53 | 2.2 % | 22 %, 3.3 % |

**Doubling IAQ's delta alone gives the most for the least**, some three days, and leaves IAQ no more
often far off: **the owner's choice of 2026-12-24**, `REPORT_BATTERY_IAQ_DELTA`. P2 stands otherwise as
decided, at once for a change past the deltas. On USB, where a message costs nothing, and on the screen
IAQ's delta is still 5.

**CO2's was doubled the same day**, `REPORT_BATTERY_CO2_DELTA_PPM`, the owner's choice again, with the
extras' threshold, `POWER_POLICY_CO2_MOVED_PPM`: another two days. In Home Assistant CO2 is off by over
100 ppm twice as often, 1.6 % of the time, and by over 200 as rarely as before, 0.2 %. USB and the screen
keep 50. The recorded days are the periodic mode's, whose CO2 scatters less than a single shot's, so
beside people the gain is larger: of the 38 steps of the first hour on the board 20 passed 50 and 7 pass
100, and that hour replayed takes 31 measurements where it took 38.

## How it is known

- **`tests/scenario/test_battery_day.c`**: days on a battery over the board's own sensor
  drivers, every sleep a deep one. Still air: 288 wakes, one report an hour, no redraw but
  the first few. A person comes in: seen within three minutes with looks and at the next
  measurement without. CO2 that rises alone, which no look can see. A night without Wi-Fi,
  USB in and out, a cell run empty. The charge is held to bounds, six weeks (P8) among them.
- **`tests/unit/test_app_core.c`** has the report that waits, through a deep sleep too, and those that do not;
  **`tests/unit/test_reporter.c`** a broker that answers the second time, and one that never does.
- **The day of ADR 0051**, awake and asleep to the same bit, now has the reporter in it.
- **The contracts** of `port_sensor` and `port_telemetry` have the new calls, on the host and
  on the board.

## Consequences

- **The dynamic mode costs a week** of eight: on all the same.
- **With the deltas as they are, the owner's days come to seven weeks** by the model, and the worst of them
  to the six that P8 asks for, measured.
- **A device whose sensors have all failed still reports**, an interval after a report is due:
  nothing else would wake it.
- **An interval under five minutes would wear the SCD41's self-calibration**, whose memory is made
  for a shot every five minutes: at one a minute it lasts a fifth of the sensor's life.
- **What the model leaves out**: the cell's voltage, its resistance and its age. 5g's discharge is what
  it is held to then.
- **The board's composition leaves the network to the reporter on a battery** (ADR 0053); on USB
  it still calls `net->up()` at the start.
