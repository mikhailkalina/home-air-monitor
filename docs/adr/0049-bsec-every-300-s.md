# 49. BSEC every 300 s, and temperature between two of its readings

Date: 2026-12-23

## Status

Accepted; the mode is the owner's decision of 2026-12-22 (`docs/phase-5-plan.md`,
"What the makers require"). Verified on the host, against Bosch's x86-64 library
and on the owner's recordings; the board's first evening is in `board_log.md`
("BSEC every 300 s, its state kept"). Amended 2026-12-24, twice: the first reading after
a start is made otherwise ("Amendment" below), and after a start the number moves
with the SCD41 sooner ("Second amendment"). Amended 2026-12-25: it moves on a
battery too ("Third amendment"). Replaces ADR 0020's "BSEC sets the
schedule and the heater" where it names low-power mode, its configuration, and
its "Timing".

## Context

BSEC ran in low-power mode, a measurement every 3 s, and broke two of its maker's
requirements:

- **A call may be at most 6.25 % of the period late**: 187 ms. The loop that calls
  BSEC also drives the panel, and a full refresh holds it for 1.9 s. ADR 0043 made
  partial redraws wait for a call that was due; full ones went on being late.
- **One mode for a sensor's life.** On a battery the board will wake every five
  minutes (phase 5e), which only ultra-low-power mode fits: a measurement every
  300 s, 18.75 s of tolerance. Two modes, one on USB and one on a battery, would
  each spoil what the other had learnt.

BSEC's temperature and humidity come from the same measurement as its index. So at
300 s the screen's first numbers would stand still for five minutes, while the SCD41
beside the BME680 reads both every 5 s. The two sensors differ by 0.2-0.6 C, so
showing the one and then the other would make the number jump at every call.

## Decision

### Ultra-low-power mode, on USB as on a battery

`HAC_BSEC_PERIOD_MS` is 300 s, the subscription `BSEC_SAMPLE_RATE_ULP`, the
configuration `bme680_iaq_33v_300s_4d`. It is not changed again. The four days of
history stay, as the plan has them: with the state kept across restarts (ADR 0050)
28 days would fill as well, but a scale that forgets in four days follows a room
that has changed, a new season or new furniture, a week and not a month later.

What the library does in this mode, seen on the host (2.6.1.0):

- One or two calls after a start condition the heater at 380 C for a second, 3 s
  apart, and give no outputs. The source says "not yet" for these, so the first
  reading comes 3-6 s after a start. After that, 400 C for 1943 ms every 300 s.
- The accuracy leaves 0 at the second reading, five minutes after a fresh start; on
  the board at the fourth, after fifteen, because of what the conditioning does to the
  gas resistance there ("Amendment").
- A call 18 s late is accepted, one 19 s late is not.
- It takes nothing off the temperature for the sensor's own heat, where at 3 s it
  took off 0.1 C: at this pace the sensor cools between two measurements. At the first
  reading after a start it takes off 1.09 C ("Amendment").

**A measurement that failed is taken again** at the sensor manager's next try, 5 s
later, for as long as BSEC tolerates a late call. Without that, one bad transfer
would cost five minutes. BSEC accepts such a measurement, stamped with its own time,
without a warning and with the same progress of its accuracy.

### A slow source in the sensor manager

The manager knew one pace. A source may now have a long interval of its own:

- **Its reading stays good** for two of its intervals, or the 30 s of before if that
  is longer; so does its time to deliver one.
- **A failure is tried again after 5 s**, not after its interval.
- **Between two of its readings a quantity moves with a quicker source**, where its
  priority names one: the value is the preferred sensor's last number, plus what the
  quicker one's has changed by since then. The level is the BME680's and the movement
  the SCD41's. The value keeps the BME680's id and takes the SCD41's time.

The rule follows from the priorities and the intervals. No composition calls anything
new, and where two sources have one pace -- the simulator, a firmware without BSEC --
nothing moves anything: their output is the same to the byte.

If the SCD41 fails, the last number stands ("Third amendment" says which). If the BME680 fails, the SCD41's own
number is shown, as before.

### What it is worth

On the owner's 48 days of recordings, BSEC's temperature and humidity taken every
300 s and compared with its own readings every 3 s:

| | Last number held | Moved with the SCD41 | The SCD41's own |
|---|---|---|---|
| Temperature, mean error | 0.035 C | 0.042 C | 0.249 C |
| ... while it moves by over 1 C in 5 minutes | 1.00 C | 0.37 C | |
| Humidity, mean error | 0.21 % | 0.19 % | |
| ... while it moves by over 8 % in 5 minutes | 5.2 % | 3.6 % | |

Most of the time the two are equal below what the screen shows. The difference is an
opened window: seen within seconds instead of five minutes later.

## Consequences

- **No call can be late for a redraw's sake**: the tolerance is ten times a full
  refresh. So a partial redraw no longer waits for a sensor first (ADR 0043,
  second amendment): it goes out as soon as it is decided.
- **IAQ, pressure and gas resistance are up to five minutes old.** All three change
  slowly or are averages already, and the CO2 beside them stays at 5 s.
- **About half the redraws**: 163 a day by the deltas on 18 of those days, against
  336, since IAQ's number no longer trembles past its delta every few minutes. An
  ESTIMATE, from a script and not from the core.
- **A small step at each of BSEC's readings**, as the sum gives way to the new number:
  over 0.2 C some seven times a day.
- **The card's recordings** shrink from 3.1 to 0.9 MB a day. A replay of them draws a
  line between BSEC's rows, where the board moved with the SCD41.
- **The accuracy starts from 0 once**, at the first boot with this configuration.
- **The heater** is on for 0.65 % of the time instead of 6.6 %, at a higher
  temperature. What that does to the current and to the air around the sensors is to
  be measured on the board.

## Amendment, 2026-12-24: the first reading after a start

Found on the board (`board_log.md`, "BSEC's first reading after a start"). The first
reading after every start was 0.5 C too low, 2.5 % humidity too high, and its IAQ 50
where the ones around it had 145 and 106. Every 3 s that would be gone at the next
reading; every 300 s it stood for five minutes, and nothing moved the number, since the
SCD41 beside it is still warming up. The burst that conditions the heater 3 s before that
reading is behind both halves:

- **Temperature and humidity: by BSEC.** It takes off 1.09 C, always, and moves humidity
  to match: about the warmth of a heater conditioned every 3 s for a quarter of a minute,
  as in the mode before (1.0 C in the median of 22 recorded starts). A start in this mode
  has one such burst, which leaves 0.4 C.
- **IAQ: by the sensor.** Its gas resistance was 12 % above the reading before and 9 %
  above the next. Given a steady one, the library's IAQ is the same before a restart and
  after it; given 12 % more, it falls from 160 to 107.

**Temperature and humidity are taken from the measurement before the burst.** The sensor
converts both before it heats, so that measurement finds it as every later one does,
cooled for minutes. Bosch's own formula leaves nothing else to take off: the integration
guide calls the sensor's own heating in this mode negligible. BSEC is still given every
measurement it asks for, unchanged; only what the source reports differs. The 1.09 C
themselves are not added back: what a burst leaves differs from start to start, 0.1 to
0.4 C.

**Gas resistance and IAQ are `VAL_WARMUP` in that reading**, whatever BSEC says of them,
since nothing has the right ones. So IAQ comes five minutes after a restart and not at
once, as "warming up" and not as clean air that is not there.

What stays is what the burst's gas does to BSEC's learning, seen on the host with a
burst like the board's: a fresh start's run-in takes four readings and not two, the
fifteen minutes the board took; a restored accuracy is medium for a reading or two and
then high again, as the board's was; and the scale shifts. On the board each of two
restarts within five hours of a fresh start took some 20 points off the IAQ of the same
gas resistance, and the fourteen hours after the second did not give them back. How much,
and which way, depends on what BSEC has seen: on the host it goes either way. How long it
lasts is not known: there it was gone within a day in a made-up room whose air changes, and
still there after five in the board's own recordings, repeated. It is left as it is for now;
what to try is among the open items of `board_notes.md`.

**On a battery BSEC must not be started at every wake**, or there would be no IAQ at all.
On the host its whole instance, kept in memory and put back, goes on as if nothing had
been: one measurement a wake, no burst, the right numbers (`docs/phase-5-plan.md`, 5e).

## Second amendment, 2026-12-24: when the number begins to move

The owner's finding (`board_log.md`, "Ten minutes of one temperature"): after a restart
temperature and humidity stood still for ten minutes, shown as good, while the room was
being aired. The rule above is as it was: what the number moves from is what the SCD41 reads
at a reading of the BME680's. But the SCD41's eight minutes of warm-up were not over at the
second of those, so the third was the first that counted.

- **After a reset that left the SCD41 measuring the number moves from the BME680's first
  reading**, five seconds in: the sensor goes on and has nothing to warm up from, if it had
  been measuring for its four minutes by then; if not, from the second, as below (ADR 0015,
  amended twice).
- **After a loss of power it moves from the second**, five minutes in: the warm-up is taken to
  be over at four. The number stands until then.

What is left of the warm-up moves the number by itself. On 29 recorded starts, the worst error
between minutes 1 and 15, in the median:

| The SCD41 followed from | Long without power, 7 starts | A shorter cut, 22 starts |
|---|---|---|
| minute 1 | 0.80 C, 1.7 % | 1.24 C, 3.7 % |
| minute 3 | 0.43 C, 1.7 % | 0.26 C, 1.1 % |
| **minute 5, the BME680's second reading** | 0.30 C, 1.7 % | 0.28 C, 1.1 % |
| minute 8 | 0.16 C, 1.0 % | 0.28 C, 0.7 % |
| never | 0.15 C, 0.3 % | 0.28 C, 0.7 % |

Those rooms were mostly still. In one that is aired the number that does not move is wrong by
degrees, 2.6 C in the case that was found.

**Which of these a number is, is told**, at the owner's wish: a number that stands was marked `ok`
like one that moves, and only the source's own samples in the log let one tell them apart. The manager's merge
says of every quantity how it goes on (`value_follow_t`), the diagnostics screen shows it where an
accuracy would stand, and the log has a line `event_loop: shown`, each minute and at every change,
with the two numbers on the screen, whose they are and that word:

| Diagnostics screen | Log | |
|---|---|---|
| `waits for scd4x` | `waits` | it stands: the SCD41 has no good reading, or had none at the BME680's last |
| `as measured` | `measured` | the BME680's reading of this moment, the SCD41's beside it |
| `follows scd4x` | `moved` | that reading, moved by what the SCD41's has changed by since |
| `-` | `none` | nothing for it to move with: every other quantity, the SCD41's own number as the fallback |

It is not a status. `ok`, `warmup` and `error` say whether there is a number to use; they go to
Home Assistant and into the recordings, and both are as they were.

Considered and left:

- **From the third minute**, two sooner, over the BME680's number of three minutes before. That
  number may be off by then, and what the room did in those minutes stays missing until the next
  one. Two minutes, after a loss of power only, are not worth it: the owner's decision.
- **The SCD41's own numbers** until the two can be set against each other. They differ by up to a
  degree in the first minutes, so the screen would jump there and back.

## Third amendment, 2026-12-25: on a battery too

On a battery both sensors have one interval, so by the rule above nothing moved: temperature and
humidity stood for five minutes, though the SCD41 was measured in between whenever a look or CO2
said that the room was changing (ADR 0052). By the owner's wish they now move with each of those
measurements. None is added.

The rule no longer asks which source is measured more often:

- **A slow source's number moves with every reading of the source named after it**, whatever the two
  intervals are. A source that is itself read every 15 seconds or more often moves with nothing, so
  a firmware without BSEC is as it was.
- **The two readings compared must be of one moment**, 15 s apart at most
  (`SENSOR_MANAGER_BESIDE_MS`): the other source's last one before, as on USB, or else its first one
  after. On a battery that is the same wake's: BSEC's measurement is read some 2 s before the
  SCD41's shot is over. An SCD41 measured every ten minutes has none beside every second reading of
  the BME680's, and the number then stands (`waits`) until the next that has.
- **After another interval a source is compared afresh.** The SCD41 measures periodically on USB
  and in single shots on a battery, and a shot reads 4.0-4.4 C less and some 9 % more
  (`board_log.md`, "The SCD41's single shots"): the sensor takes off a warmth that one shot in
  minutes does not bring about. Set against a reading of the other mode, the shown temperature would
  fall by four degrees whenever USB is pulled out. So nothing that a source read before it heard of
  another interval is set against what it reads after.

**A number that has to wait stands where it is**, wherever it was moved to last, and not at the
BME680's reading from before that. At first it went back there: USB pulled out
while a window was open took the screen from 22.4 C to 23.6 for half a minute, when the room was at
21.2 (`board_log.md`, "The SCD41's single shots"). The last moved number goes through a deep sleep with
the rest, since the SCD41's first single shots come after some, and is dropped at the BME680's next
reading. The same holds when the SCD41 fails.

A look's own numbers are not used, though it has them for 50 ms of measuring: on the recorded days
they added redraws and took nothing off the error.

What it is worth, on 36 of the owner's recorded days, by the BME680's readings of every 3 s of that
time as the truth:

| Off by, in the mean | The number stands | It moves with the shots | ... with a shot every minute |
|---|---|---|---|
| Always | 0.03 C, 0.2 % | 0.03 C, 0.2 % | 0.03 C, 0.2 % |
| While a number that stands is wrong by over 0.5 C or 3 % | 0.78 C, 4.1 % | 0.44 C, 3.5 % | 0.38 C, 3.3 % |

And what it costs, on 32 of them in the simulator's battery mode: 77 reports a day and not 74, 119
redraws and not 114, two thirds of a day off some 67 by the energy model.

What it leaves:

- **A shot soon after others reads the sensor's own warmth**, 0.1 C after one and up to 0.3 after
  many a minute apart. The number shows it until the BME680's next reading.
- **Humidity may move by a fifth too much**: a shot reads 57 % where the BME680 has 48, and its
  changes are likely larger by as much. In the recordings, which are of the periodic measurement,
  moving by the moisture itself made no difference worth having.
- **After USB is pulled out the number waits for a reading of the BME680's with a shot beside it**, 4
  minutes on at the soonest: the warm-up of a change of mode (`SCD4X_RHT_WARMUP_MS`), an ESTIMATE. The
  first time it was the second one, nine minutes on: the two sensors' times came into one wake only then.
- **The SCD41 is slower than the BME680**: aired within minutes, the number is up to a degree off either
  way until the BME680's next reading.
- **The SCD41's own number as the fallback**, when the BME680 fails on a battery, is those four
  degrees low, as it was before. Its offset can be set for each mode; the owner's to decide.

`-` on the diagnostics screen, `none` in the log, is therefore no longer what a battery shows: there
it is `as measured` until the first extra measurement and `follows scd4x` after it.
