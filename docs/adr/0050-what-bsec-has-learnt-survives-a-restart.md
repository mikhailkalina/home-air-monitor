# 50. What BSEC has learnt survives a restart

Date: 2026-12-23

## Status

Accepted. Verified on the host against Bosch's library, and on the board through
restarts and an update from the card (`board_log.md`, "BSEC every 300 s, its state
kept"). Amends ADR 0020's "What survives what".

## Context

BSEC learns what clean and polluted air are in the room it is in; its accuracy
rises with that. It keeps this in 180 bytes of state, which it hands out and takes
back, and Bosch's integration guide has the application do so across a loss of
power. This firmware did not: every restart, so every update, began at
"unreliable".

What the host's library showed about a state given back:

- **BSEC judges the gap by its own time.** If its time goes on by a gap of up to ten
  hours, the first reading after a restart has the accuracy of the last one before.
  After two days or more, or if time has gone back, it repeats its run-in and has
  the accuracy back at the second reading. That is with a steady gas resistance; the
  board's is higher right after a start, which costs a high accuracy two readings at
  medium, and a run-in two more readings (ADR 0049, "Amendment").
- **It takes another configuration's state without a word.** A state from 3 s given
  to 300 s was accepted, with accuracy 3 at once.
- **It refuses a damaged one** by a checksum of its own.

## Decision

**The driver decides, the board keeps.** `bme68x_bsec_source.c` saves a record every
hour (a CHOICE) and reads it at its first `init()`. The record holds the state, the
name of the configuration, BSEC's time and the wall clock's. Two functions, `load`
and `save`, are handed to it by the composition. On the board they are
`adp_storage.c`'s (`port_storage`, ADR 0051), a blob in the flash's NVS.

**BSEC's time goes on.** The clock starts from zero at every boot, so the source
keeps an offset. After a restart BSEC's time is the record's, plus the time the wall
clock says has passed. BSEC then judges the gap itself. If the wall clock was not set
when the record was made, is not set now, or has gone back, the offset is 0: BSEC
sees time gone back, and runs in again. The RTC sets the wall clock before the
sensors start, so that is the exception.

**A record of another configuration is not used.** Neither is one BSEC refuses. BSEC
then starts afresh, the log says why, and the next save replaces the record.

**No `port_storage`, and no `persisted_state_t` yet.** `docs/architecture.md` has
both, and the plan had them in this branch. They would have had one user, with one
implementation: nothing else has a state to keep until the board sleeps, and no other
program runs BSEC. The rule is "nothing without a caller". The port came with what
needs it, the sleep of phase 5d, and took this record over (ADR 0051).

## Consequences

- **A restart costs at most an hour of learning**, a power cut the same. An update
  from the card no longer costs the accuracy. IAQ itself is back with the second reading,
  five minutes after the start (ADR 0049, "Amendment").
- **24 writes a day into NVS**, some 320 bytes of its 24 KB each time: about one
  erase of each sector in three days, against the 100,000 such flash is made for.
- **A save stops the whole chip** for as long as the flash is written, some tens of
  milliseconds if a sector has to be erased (an ESTIMATE). It happens on the event
  loop's task, right after a reading, so never while the panel is driven.
- **Firmware without BSEC** keeps nothing and links none of this.
- **A replaced BME680** starts from the old one's state. BSEC's history of four days
  corrects that by itself; erasing the NVS partition does it at once.
