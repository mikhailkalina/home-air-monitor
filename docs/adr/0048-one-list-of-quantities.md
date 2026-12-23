# 48. One list of quantities

Date: 2026-12-23

## Status

Accepted, at the owner's request after a review of the code. Verified on the
host, and run on the board on 2026-12-23 (`docs/history.md`, "One list of what
the device measures"); no behaviour changes.

## Context

The device measures seven quantities, and the code had no one list of them. It had
six: the members of `air_reading_t`, the same members in `sensor_sample_t`, the
`SENS_CAP_*` bits, and an enum each for the sensor manager, the replay and the
state message. Five `switch`es led from an enum to a member or a bit. Whatever
treats all quantities alike was written out for each: ageing, comparing statuses
in both policies, clearing a sample in three drivers, a forced fault.

`docs/requirements.md` 15.2 expects a PM2.5 sensor. To see the cost, PM2.5 was
added to that code on a scratch copy: measured, merged, recorded, replayed,
published, logged, but with no driver and no place on a screen. It took 41 lines
in 21 files. Then it was left out of one file at a time: in 12 of the 21 the code
still compiled and no further test failed. A forgotten `case` fell to its
`default`, which returned the gas resistance. A forgotten comparison compared
nothing.

`air_reading_t` also held four fields that no screen reads. The signal, the link of
the moment and the uptime are the state message's alone, and nothing set the boot
count.

## Decision

**`quantity_t` in `core/domain/measurement.h` is the one list.** An `air_sample_t`
is a measurement of each quantity, by name and, in the same storage, by its place
in the list: `air.co2_ppm` is `air.by_quantity[QUANTITY_CO2]`.

- What treats all quantities alike loops over the list.
- What decides something for each keeps a table of its own, by `quantity_t`, in the
  module that decides it: a recording's column and decimals, the message's keys,
  Home Assistant's class and unit, the deltas, the log's keys, the screens' labels.
- A source's sample is an `air_sample_t`, and a capability is `1u << QUANTITY_x`.

**A reading is the air and what the device says of itself.** `air_reading_t` holds
the merged `air`, the battery, the power source, the held link and the wall time:
what the screens show. The state message takes the air and its own part, the signal
and the uptime (`mqtt_state_t`). The boot count is gone until something counts
boots.

**A new quantity goes last in the list**, because the recordings' columns and the
message's keys follow its order. `docs/architecture.md` 4.1 has the steps, and what
notices a forgotten one:

| Forgotten | Noticed by |
|---|---|
| A name out of its quantity's place, or without a quantity | the compiler (`measurement.c`) |
| The recordings' column | the compiler (`record_format.c`) |
| The capability bit | the compiler, in the driver that claims it |
| The message's keys | `tests/unit/test_mqtt_payload.c` |
| Home Assistant's entity | `tests/unit/test_ha_discovery.c` |
| A delta, a place on a screen, the log's line | nothing: each is a decision |

Not done:

- **The names in a flat struct, with a table of their offsets.** It keeps
  `reading.co2_ppm` as it was, and writes the list twice again.
- **A macro that writes the enum and the members from one list.** Nothing could
  drift apart, but neither a reader nor an editor's search would find `co2_ppm`
  where it is declared.
- **The array alone, without names.** Hundreds of places mean one quantity, and say
  so best by its name.
- **One table with everything about a quantity.** The domain would then know Home
  Assistant's classes and the screens' labels.

## Consequences

- PM2.5 added the same way now takes 16 lines in 8 files, 8 of the lines its entity
  in Home Assistant. Both versions gave the same recordings and the same output,
  byte for byte. The real work of a new quantity is left: its driver and its place
  on a screen.
- The golden frames are untouched. The simulator's output, recordings and frames in
  four scenarios, and every message `mqtt_messages_dump` prints, are byte for byte
  those of before. The firmware's image is 1.3 KB smaller.
- ADRs before this one name `sensor_field_t`, `mqtt_value_t`, and the reading's
  `net_connected` and `wifi_rssi_dbm`. The first two are `quantity_t` now, the
  others `mqtt_state_t`'s signal.
