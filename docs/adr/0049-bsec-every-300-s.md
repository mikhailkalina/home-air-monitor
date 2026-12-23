# 49. BSEC every 300 s, and temperature between two of its readings

Date: 2026-12-23

## Status

Accepted; the mode is the owner's decision of 2026-12-22 (`docs/phase-5-plan.md`,
"What the makers require"). Verified on the host, against Bosch's x86-64 library
and on the owner's recordings; the board's first evening is in `board_log.md`
("BSEC every 300 s, its state kept"), and what it showed of the first reading after
a start is under "Amendment" below. Replaces ADR 0020's "BSEC sets the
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
  the board at the fourth, after fifteen.
- A call 18 s late is accepted, one 19 s late is not.
- It takes nothing off the temperature for the sensor's own heat, where at 3 s it
  took off 0.1 C: at this pace the sensor cools between two measurements. Not so for
  the first reading after a start ("Amendment").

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

If the SCD41 fails, the last number stands. If the BME680 fails, the SCD41's own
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

## Amendment, 2026-12-23: the first reading after a start is wrong

Found on the board and then seen in Bosch's library on the host. BSEC's first reading
after a start has a temperature too low and a humidity too high, by 0.5 C and 2.5 % on
the board and by 1.09 C and 3.5 % in the host's model, and an IAQ far below the next
one's. It is so whether BSEC starts fresh or from its state. The second reading, five
minutes later, has the right temperature and humidity. The likely cause is the
conditioning measurement 3 s before it, whose warmth BSEC takes off (`board_log.md`,
"BSEC every 300 s, its state kept").

Every 3 s this would be gone at the next reading; every 300 s it stands for five
minutes, and nothing moves the number, since the SCD41 beside it is still warming up.
**Open, and not decided here**: whether to correct the first reading or to withhold it.
On a battery it decides more: a BSEC started from its state at every wake would give
only first readings (`docs/phase-5-plan.md`, 5e).
