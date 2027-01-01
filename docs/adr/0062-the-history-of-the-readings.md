# 62. The history of the readings, in flash of its own

Date: 2026-12-30

## Status

Accepted, phase 6, its seventh step (`docs/phase-6-ui.md`). Verified on the host, and on the board that day but for what a
finger opens and what a sleep does there (`docs/hardware/board_log.md`, "The history of the readings"). It adds a port,
`port_flash`, and changes the partition table. It changes what ADR 0058 says of the menu's lines, of where the units are
chosen and of a tap on a reading, noted there. Amended the same day: a month, and what a graph opens with; what was before. And on 2026-12-31: the way there, and when.

## Context

The owner wants a graph of each reading: the last hour, eight hours, a day or a week, with the lowest, the mean and the
highest of that time, opened by a tap on the reading or from a page of its sensor. Nothing on the device kept what had
been read. The card has recordings (ADR 0024), but it may be absent, pulled out or lent to a PC, nothing in the core reads
a file back, and a week of rows every five seconds would be read for a graph of 840 columns.

The history was to be in the internal flash, by the owner's decision: there without a card, and still there after a sleep
and a loss of power. That takes a partition, and a partition table changes only by a flash over USB. The report of a crash,
which phase 6 is to bring, will want one too.

## Decision

**A record a minute at the most, of the numbers that the screen shows.** `core/history/` records the merged reading, not
each sensor's: a graph is of what a person saw. Only what is `VAL_OK` counts, so that a warm-up or a stale number is a gap
and no value. On a battery there is one record for each wake that measured, once every sensor of that wake has been read.
Without the wall clock there is none, for nobody could say later when it was.

**Five quantities in 16 bytes**: the UTC second, CO2, temperature, humidity, pressure and IAQ in 16 bits each, finer than
any screen shows them, and a check. Gas resistance has no graph: where BSEC is, nobody sees it.

**A ring over raw sectors, without a file system** (`history_log.c`). A record is written once and never touched again, and
its check says whether it is whole, so that a loss of power costs one record. A sector's header has a number one higher than
the sector's before it; the highest is where the ring ends. When the ring is full the oldest sector is erased. A megabyte
has 65,280 records: 45 days on USB, 226 on a battery at its regular pace, of which the longest graph wants seven. A sector is
erased once in that time, where the flash is good for tens of thousands.

**`port_flash`: read, write bytes, erase a sector** (`ports/port_flash.h`), with NOR flash's own rules. Its two
implementations are a partition on the board and memory on the host, which refuses to set a bit that is cleared and counts
who tried. `port_storage` replaces a value whole, 6 KB at the most, and `port_files` is for files that a person takes away
and cannot be read back; neither fits a megabyte written sixteen bytes at a time.

**What a graph needs is worked out in one pass** (`history_series.c`). The sectors that can have its time are read, the oldest
first, and their records given one by one to 840 columns, of which each keeps the first, the last, the least and the most. So a peak of a minute is as high in a week's graph as in an hour's, and nothing of the week is held in RAM.
The mean is of the time and not of the records, of which USB makes five times as many as a battery. Between two that are more than
twelve minutes apart there is no line: the device was off, or the sensor failed.

**The screen is the first of three that were drawn for the owner**, in the panel's size and with a week that the board had
recorded: the three numbers in a row, the graph over the whole width, and the four periods as buttons under it, in words.
With the numbers in a column at the right the week was squeezed to 590 columns; with the periods in the header the graph was a
third taller and the page had no name. Two rings mark the lowest and the highest, dashes the mean. **It opens on the last hour
every time**, whatever was looked at before, by the owner's word (*not any more: the amendment*).

**Redraws within it are partial and go out at once**, as in the rest of the menu: another period, and each new record while
somebody looks. Coming and leaving are full refreshes. It goes home after two minutes untouched, where the menu does after one,
for a graph is read longer.

**The partition table has all that phase 6 will want of it**:

| Partition | Size | For |
|---|---|---|
| `history` | 1 MB | the ring. A subtype of the project's own, 0x40 |
| `coredump` | 1 MB | a crash's report, which nothing writes yet (*since the same day it is: ADR 0063*) |
| `storage` | 5.9 MB | nothing; the port's contract writes over it on the board |

What stood before them keeps its place, so that settings, what BSEC has learnt and both app slots outlive the change. **An update
from the card brings no table.** A board that gets this firmware that way runs as before, without a history: the log says so at
each start, and a graph says "No data".

### Not taken

- **The card's recordings.** They are complete and stay what they were, for a PC. A graph from them would need the card, and a
  reader of files in the core.
- **NVS**, whose entries are rewritten whole, in 24 KB shared with the settings.
- **LittleFS or SPIFFS.** The history is one file that grows at one end and is forgotten at the other. A ring is that, in 250 lines
  that are tested on the host with the power cut at every byte; a file system is a dependency, and metadata to wear out.
- **Averages of a quarter of an hour kept beside the records**, to read a week faster. A week is 160 KB of flash, read once
  for a refresh that takes 0.85 s of its own. If it is felt, this is what to add.
- **The history on the card as well**, or over MQTT. Home Assistant has its own.
- **A crash's report itself.** It is a step of its own; only its room is here.

## Consequences

- **This change goes to a board over USB, once**, with everything that `flash_args` names.
- Erasing a sector holds up everything that runs from the flash for some tens of milliseconds, every four hours on USB. The
  core's own task does it, between two redraws and never within one.
- The state kept through a deep sleep has where the ring ends, so that a wake does not look for it in 256 sectors.
  `PERSISTED_STATE_VERSION` is 14: a device that updates while it sleeps on a battery starts as from a power-on, once.
- When the clock is set back, records go on after ones that are later than they are. A graph leaves out what is later than now, and
  draws no line back in time.
- The history has 9 KB of PSRAM, nearly all of it the 840 columns.
- `core/` has a directory more, `history`, between `config` and `ui`: a screen draws a series, and the series knows nothing of a
  screen (ADR 0046).
- A quantity more in the history is a column in `history.c` and another `MAGIC`: records of the old form are then no records, and
  the graphs begin anew.
- **Tests**: `port_flash_contract` on both implementations; `test_history_log`, with the power cut at every byte of a record and of
  a sector's header; `test_history_series`, `test_history`, `test_graph_view` and `test_screen_history` for the rest, in every language and
  unit; `test_app_core` for who records and when, and `test_deep_sleep`, whose day of sleeps leaves the same history as one awake,
  byte for byte. Four golden frames are of graphs, over readings made up for them.

## Amendment, 2026-12-30: a month, and what a graph opens with

The owner asked whether an hour, eight hours, a day and a week are the right four. 62 days of the board's recordings
(2026-10-16 to 12-29) were cut into windows of each length, and in each it was asked whether anything had happened:

| In how many of a hundred windows | 1 hour | 8 hours | 1 day | A week |
|---|---|---|---|---|
| CO2 changes by 200 ppm or more | 20 | 90 | 100 | 100 |
| IAQ by 50 | 16 | 83 | 100 | 100 |
| Temperature by 1 degree | 7 | 65 | 95 | 100 |
| Humidity by 5 % | 12 | 71 | 99 | 100 |
| Pressure by 5 hPa | 0 | 9 | 57 | 100 |

**The four stay.** An hour is what an airing is looked at in: its median is 17 minutes, 238 columns of the hour, 30 of the eight
hours, 10 of the day and one or two of the week. Six hours for eight would have been better by a hundredth, and twelve worse,
too near to the day. The day has the night in it, whose highest CO2 the eight hours have lost by eight in the morning, 47 times in 57.

**A month is the fifth**: weather and season. The pressure moves by 24 hPa in a week and by 60 in a month, by the median. Of CO2 it is
only an overview, a day being 28 columns of it. The ring has had room for it from the start, 45 days on USB. Its lines down are at the
first and at every fifth day. Reading it takes 170 sectors, 690 KB, where a week takes 40. The five buttons are 176 px wide, which the
widest of their words in ten languages, 153 px, leaves 11 px on either side of.

**A graph opens on eight hours, and the pressure's on a week.** *(On a day since 2027-01-01, the owner's choice.)* The hour it opened on was empty of anything to see four times in five.
It is still the same every time, whatever was looked at before (`graph_period_first()`).

Not taken: a grey band about the curve for how sure the sensor is. Nearly all of what its maker says of a sensor's accuracy moves the
whole curve at once, so that such a band would call a rise of 60 ppm doubtful which the sensor sees well; what is left, the scatter from one
reading to the next, is 2.8 ppm on USB, less than the curve is thick. On a battery it is 30. And a band of what is usual at that hour,
over the last two weeks, was put off by the owner.

## Amendment, 2026-12-30: what was before

A graph ended now, always, so an evening's meeting could be looked at in eight hours that evening alone, and the next day only as a
hundred columns of a day. **Two buttons in the header, back and forth, move the graph by its own length** (`core/ui/graph_stretch.h`).

- **By a whole length, not half of one**: no two graphs then show the same, and a tap costs a redraw of 0.85 s.
- **Another period ends where the one before it did.** So a week finds the day, and that day's hour is three taps away.
- **Forth ends at now, not a little before it**: a step that would leave less than its own length up to now goes there.
- **A graph of what is past stands still.** A new record redraws only the one that ends now.
- **Its title is when it was**, "28.12 16:20 – 00:20" or "22.12 – 29.12", in place of "History, ppm": the title's place is all there is, and
  the unit is on the page before.
- **Where nothing was recorded before, and after now, there is no button**, only its angle in the lightest grey: a frame is what leads
  somewhere (ADR 0058, amended). The space stays, so nothing in the header moves from step to step.
- **A history opens at now**, whatever was looked at before.

It costs reading more of the flash: the log knows its end alone, so a stretch far back is read with everything after it, a megabyte at the
most.

## Amendment, 2026-12-31: the way there, and when

With the menu in tiles (ADR 0058, amended the same day), from the same plan of the owner's:

- **The header has the way, Menu, Sensors, the reading, and at its right end both ends of the graph**, "31.12 06:00 – 31.12 14:00", always and in full, the date twice where it is one day, and to the minute for a
  month too. So nothing in it moves from step to step but the figures. It replaces "History, ppm" and the title that said when only of what was past. The name is 40, 36 or 32 px high, the first that leaves
  14 px before the dates.
- **The unit is over the scale**, where the numbers are that it is of. IAQ has none, and the place is empty.
- **Three signs for the lowest, the mean and the highest** in place of "Min.", "Mean", "Max.": a stroke on an upright, below, in its middle, above. They need no translation and no room that differs by language.
- **Back and forth stand at the ends of the row of periods**, and are buttons that turn grey, no longer an angle without a frame.
- **Another period ends now.** It ended where the one before it did, so that a week found the day; but then a tap on "1 hour" showed an hour of last Tuesday. A tap on the period that is chosen
  already leaves the graph where it is.
- **A time or a date stands in the middle under its line or not at all.** Those at the edges were pushed inwards and seemed to belong to another minute. The line stays.
- **The week and the month are cut in equal parts from their beginning**, seven and six, and no longer at midnights and every fifth day.
- **The lowest ring keeps 20 px from the axis**, whatever the readings: the curve, the scale's lines, the dashes and the rings go by one scale, which is squeezed for it.
- **A reading at home and one on the page "Sensors" open the same graph**, and the way back is the same from either.

Twenty stretches with their titles and the places of their lines, worked out for the plan apart from this code, are a table in `test_screen_history`.
