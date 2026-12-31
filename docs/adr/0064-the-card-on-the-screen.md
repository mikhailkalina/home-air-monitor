# 64. The card on the screen

Date: 2026-12-30

## Status

Accepted, phase 6, by the owner's plan for the bar and the card, whose pictures the screens were drawn to. Verified on the host; on the
board the sign, the count of the room, and an ejection and a mount from the console (`docs/hardware/board_log.md`, "The card on the
screen"). It changes what ADR 0023 and 0057 say of the bar, ADR 0058 of the menu, and ADR 0024, 0036 and 0053 of an ejected card, each
noted there.

## Context

The device records to a microSD card and said so in one place, a line of the diagnostics. A card that was full, pulled out or never found
was noticed when its recordings were wanted. To take it out in good order one needed a terminal: `sd_eject` is a command of the console.

The slot has no line that says whether a card is in it. A card is found by trying to mount it, and its loss by the next access that
fails.

## Decision

**The bar has a sign for the card, always there, in a place of its own** between USB's and touch's. It says what the device does with the
card, the first of these that holds (`core/recording/card_status.h`):

| Status | The sign |
|---|---|
| `CARD_SEARCHING`: nobody has looked yet, or somebody asked for a look | grey, three dots |
| `CARD_UNAVAILABLE`: nothing here could record, for want of memory | grey, crossed out |
| `CARD_LENT`: a disk to a PC | black, a pause |
| `CARD_EJECTED`: given up on purpose | grey, the sign of an ejection |
| `CARD_LOST`, `CARD_UNREADABLE` | grey, crossed out |
| `CARD_ABSENT` | grey |
| `CARD_FULL` | filled with black, "!" |
| `CARD_FAILED`: it refused what was written | grey, crossed out |
| `CARD_LOW`: recorded to, with little room left | black, "!" |
| `CARD_RECORDING` | black, a tick |
| `CARD_READY`: there, before the first reading | black |

First whether the card can be used at all, then how the recording goes, then the room. A tick stands only for a row that was written. The
sign's change redraws, as USB's does; the room's does not, on any screen but those that show it.

**The menu has a line for the card, and behind it is a page** (`core/ui/screen_card.h`): the sign in words, what is free, large, what is used
and how much there is, a bar of what is used, and when the card was last looked at. Without a card that is replaced by what happened and
what to do about it, and by a line that the graphs are in the device's own memory, which is the first thing one would fear for. What each
status says is one table, `core/ui/card_view.c`, and the menu's line is made of the same. *A tile since 2026-12-31 (ADR 0058): "Recording · 9.6 GB",
and where both have no room, what is wrong before what is free.*

**The page has one button, for the one thing there is to ask for**: to look again, to connect a card that was ejected, or to eject the one
that is there. While the card is lent, or something is under way, it has none. An ejection is asked about once more, on a page
of its own. If the card has gone in the meantime, or is another by now, the question is dropped and the card's page is back: a "yes" to one
card is none to the next.

**What is asked at the screen goes to the card's task and is not waited for.** The core calls `app_hooks_t::card`, the composition
`card_writer_ask()`, and the card's facts say at once that it is under way, and then what came of it. One thing at a time: a second tap
finds no button. The console goes on waiting for its answers, as before.

**"The card can be removed" is said only once it is true.** The log's ring is written out, both files are closed, the card is unmounted,
and each may fail. `recorder_close()`, `log_file_close()` and `adp_sd_unmount()` say so now, where the last one's result was
dropped. An ejection that failed leaves the card in use, and the page says to try again. A full card's last rows are no failure:
they are lost whether it goes or stays.

**An ejected card stays out until somebody asks for it**: through deep sleeps and the boots by the button and by USB that end one. Before,
every wake mounted whatever it found. The end of a USB disk's session connects it as well, and so does a start without a deep sleep before it: the
memory that keeps the word is the RTC's, and a loss of power or a restart is as good as a new beginning.

**A deep sleep is no ejection.** The card is unmounted before each one, and what is said of it is how it was found: a wake draws the sign
before anybody has looked at the card. The facts are in RTC memory for that (`card_writer_facts()`).

**A card that was there and is not found is lost**, not absent, for as long as the device looks by itself: recording has stopped, and "no
card" would not say so. Whoever asks for a look is told what that one found.

**Little room is 128 MB, and no longer from 160 on**, so that a day's files, written and removed, do not turn the sign over and
back. A CHOICE: a day is some 4 MB, so the sign comes a month ahead.

**The room is one answer of the filesystem's**, free and total together, counted 10 s after a mount and every minute from then. On a battery it is
counted at a wake that writes to the card, and only once a count has been made: the first may have to read the whole table, some 5 s. A size is written in MB
under one GB, in tenths of a GB under a hundred. Nothing of the last card's is shown for the next.

**The simulator has a card**: with `--record`, 14.4 GB of them made up and 9.6 free, which can be ejected and connected on the page; and
`--card-script "<seconds>:<what>;..."` pulls it out, fills it, lends it. Its parser is the network's script's (`platform/host/host_script.h`).

### Not taken

- **An eject by the button.** It lends the card to a PC already (ADR 0036), and a press more or less is not to decide between the two.
- **The ejection kept in flash.** After a loss of power nobody remembers it, and a device that does not record for a reason no
  one can see is worse than one mount too many.
- **The sign only while something is wrong.** An icon is always there and in its place (ADR 0057); and a tick says that the day is on the card.
- **How full the card is, in the bar.** It changes by a thousandth in a day.
- **A list of files, or a button that erases them.** A PC does both, over the cable.

## Consequences

- A card pulled out is found when the next rows are flushed, some 10 s later on USB, and after the next measurement on a battery. One put in is found within a
  minute on USB, and within an hour on a battery, or at once by the page's button.
- What FatFs keeps as free is some tens of MB too much (`docs/hardware/board_log.md`, "The free space `sd` prints is too high"), and the page shows
  that. A card may be full before its number is 0, and then the sign says so, by the write that failed.
- **`PERSISTED_STATE_VERSION` is 15**: the reading has the card's status. The first wake after the update starts as from a power-on.
- One sign more redraws after a start, 5 s after the first frame: the card is mounted while that one is drawn. One partial refresh.
- The diagnostics' line for the card is made from the same facts, and says what it said before.
- **Two faults of before were found on the way.** A card pulled out while the next mount was due already was mounted anew without its loss in the
  log and with the recorder's file still open. And an unmount that failed was reported as an ejection.
- Tests: `test_card_status`, `test_card_view`, `test_screen_card`, `test_card_writer` for the task; `test_app_core`, `test_screen_controller` and
  `test_update_policy` for what follows from a status; `simulator_card` for all of it from a command line; eight golden frames.
