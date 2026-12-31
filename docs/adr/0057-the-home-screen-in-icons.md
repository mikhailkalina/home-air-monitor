# 57. The home screen in icons

Date: 2026-12-27

## Status

Accepted, phase 6, its third step (`docs/phase-6-ui.md`, "The home screen, as drawn", which has the picture that
the owner agreed to). Seen on the panel and accepted by the owner the same day. It changes what ADR 0021, 0023, 0025, 0031 and
0043 say of the screen, each noted there.

**Amended 2026-12-28**: a session kept has the tick too, the full cloud is gone, and on a battery a cloud with three
dots says that the numbers are newer than the last report's ("The cloud says whether Home Assistant has these
numbers" below). **And again the same day**, by the owner's wish on the glass: Wi-Fi has three arcs and so four levels,
where it had two heavy ones, hollow where the signal did not reach. Three hollow ones were a ripple of lines at this size.

**Amended 2026-12-29**: what is off, not known or out of the signal's reach is grey, and black is what is there ("Black
is what is there" below). Until then a crossed-out cloud and Wi-Fi were black all over, a crossed-out hand and whatever
was not known had the units' grey, which is nearly black on this panel, and an arc out of reach was a thin black line.
The hand is crossed out only when the controller does not answer: asleep, it turns grey with the menu's stripes. Its
picture, USB's and the memory stick's are new, and what is charged of the battery is round at both ends. The bar is drawn
to the owner's page, `docs/status-bar/`. The three stripes stand in a frame, which is the button that opens the menu, and "Pavetra"
beside them opens nothing (ADR 0058, amended). And a letter's uprights are of one thickness ("Text is UTF-8", below).

**And once more that day**, after a review of every mask pixel by pixel: each reading's icon is drawn for each of its two sides, in that side's own pixels ("Icons are pictures of one bit", below); the bolt is whole where the charge
ends within it; and what was done for the units' percent is done for every percent, for the points and for two large zeros. What
an icon says, its place and its size are as they were.

**Amended 2026-12-30**, by the owner's plan for the bar, whose pictures are in `docs/status-bar/`:

- **"Pavetra" is off the home screen.** Whoever stands before it knows what it is, and the room goes to the date, which is there always now, and
  on USB to the seconds (ADR 0023, amended).
- **The arrow before the time is open**: an arc of 4 px, its head two strokes at a right angle, exactly as high as the digits. It was filled, as
  high as the icons and heavier than the time that it speaks of.
- **The card of the recordings has a sign**, between USB's and touch's, and the bar six in all (ADR 0064). It is always there, by the same rules: grey what
  is not there, black what is, a line across for a fault. One state is filled with black: the card is full, and somebody has to do something.
- **They stand 73 px apart**, from 488 on, each in 58 px but for the battery's 75.

**Amended by ADR 0060**, 2026-12-28, in what the states look like and not in what they say. The bar is 72 px high, its
icons are drawn heavier, all from one line to another in its middle, and three stripes before "Home Air" say that it
opens the menu; they and the touch icon are grey while touch does not work. The battery is an outline with its charge
apart from it, white between, or it was a black box that outweighed its neighbours. The numbers' sizes are each
style's and layout's own. The home screen is in Roboto and its icons are one set, `home_icons`. In Climate, in styles
A and B, a face stands for the word of how good the air is.

## Context

The device is to speak nine languages, and the home screen said its states in English words: "ERR", "warm", "no
broker", "USB", "all sensors OK". Each would have to fit nine times, in a place made for the shortest. The bar
had a gap wherever there was nothing to say, so that no sign had a place of its own. And the numbers, which are
what the screen is for, shared the height with a footer that repeated what the readings showed already.

## Decision

**A state is an icon, and stands where what it is about would stand.** What is left in words are names, units and
how good the air is.

| A reading's status | In the number's place | Beside its name |
|---|---|---|
| `VAL_OK` | the number | nothing, or a question mark for a scale not calibrated yet (ADR 0021) |
| `VAL_STALE` | the number, in grey | a clock |
| `VAL_WARMUP`, `VAL_ERROR`, `VAL_UNAVAILABLE` | an hourglass, a cross, a dash, as high as the number | nothing |

**The bar has the time and five icons, each in its own place**, so that a change of one drives its own pixels: from
the right the battery, Wi-Fi, the broker, touch, USB. *Six since 2026-12-30: the card, between touch and USB (ADR 0064).* The first four are always there. Touch that does not work is
grey, where ADR 0025 left a gap.

**Black is what is there.** Of touch, the broker and Wi-Fi the whole icon is always drawn, in a light grey
(`INK_HOME_FAINT`), and over it in black what holds now: all of it, the arcs that the signal reaches, or, of what does not
work, only the line that crosses it out. Nothing over it: not known yet, or touch asleep. So the shape stays whatever the state, a weak
signal is not taken for another icon, and what works stands out from what does not at a glance.

**Amended 2026-12-31**: while touch is asleep or does not answer, the frame of the stripes is as grey as they are, for it is the button that does not work.
And a tap on the home screen counts only while the glass says that touch works (ADR 0058, amended).

**A hand asleep is only grey**, with the menu's three stripes, which it speaks of as well. On a battery the touch
controller sleeps nearly always, by design, and a line would make a fault of it, the darkest thing in the bar. The line is for
a controller that does not answer (ADR 0025). In a frame of one bit the grey would be black; this panel has none.

**The three and USB are of one width**, 58 px, so that they stand evenly and every line across has the same slant. All are
44 px high but the memory stick, 40 and in the middle.

**The fifth says what the device is to a PC**, the owner's wish of the same day: the USB trident while a host is on
the serial port, a memory stick while the card is lent as a disk (ADR 0036). Its place is empty on a battery and on a
charger, for which the battery's icon has said all there is; a crossed-out USB would be there for good on both. It is
the leftmost, so an empty place looks like none. The host is known by its start-of-frame packets, which a charger does
not send (`usb_serial_jtag_is_connected()`); no program on the PC need have the port open.

- **The disk is shown as soon as the cable is the card's**, before a PC has taken it, for whoever held the button is
  waiting for an answer: the card's task wakes the event loop for it. That a PC is there or not shows at the next
  step, within the sensors' 5 s.
- **A PC that is gone has 3 s to come back** (`APP_CORE_PC_GONE_AFTER_MS`), or the second between the disk and the
  serial port would cost a redraw for nothing. With the cable out it is gone at once, with the bolt.

**The broker's icon and Wi-Fi's are both drawn from the held link** (ADR 0031), which has two states more. On a
battery a report ends as `LINK_SENT`, the broker has all of it and the session is over, or `LINK_FAILED`, a session
that did not get so far; "online" was said of both kinds of session before, and "no broker" of a broker that
answered and was then lost.

| `link_status_t` | The cloud | Wi-Fi |
|---|---|---|
| `LINK_ONLINE` | a tick | its level |
| `LINK_SENT` | a tick, or three dots | its level at the last report |
| `LINK_FAILED` | "!" | the same |
| `LINK_NO_WIFI` | "!" | crossed out |
| `LINK_NO_BROKER` | crossed out | its level |
| `LINK_UNKNOWN`, the first minute | all grey | all grey, or its level |
| `LINK_OFF`, an image without telemetry | crossed out | all grey |

**The cloud says whether Home Assistant has these numbers.** On a battery a redraw need not be followed by a report:
CO2 and IAQ are drawn at half the change that is reported, two reports are four minutes apart, and since the
same day a report waits for a CO2 measurement (ADR 0052). The tick of the last report then stood beside numbers that
it had not carried. Now:

- **Three dots: a number on the screen reads otherwise than in the last report** (`air_reading_t`'s `unreported`). It
  is said on a battery alone; on USB the session has every number within the minute. It is no promise of a report: a
  change too small for one keeps the dots until the hour's.
- **They ask for no redraw.** A redraw of the numbers decides between the dots and the tick, by the numbers as they are
  drawn, so one for the button's sign leaves the tick unless a number changed with it.
- **A redraw that a report follows at once has the tick already**, or every report would cost two. If the report fails,
  the redraw that says so corrects it.
- **A report that is over takes the dots off, with a redraw of its own.** Nothing else may be redrawn for an hour.
- **A failure says more, and hides them**: "!" and the crossed-out cloud stay until a report gets through, and the
  grey one until the first.
- **A session kept and a report delivered are one picture**, for they say the same. The full cloud told them apart, a
  difference for the log, where `online` and `sent` stay; and between the two there is no redraw.
- **It goes through a deep sleep** with the rest of what is on the glass. `PERSISTED_STATE_VERSION` is 10, and 12 since
  touch has three states.

On the owner's 32 recorded days this costs 15 redraws a day, 119 before and 134 with it, and by the energy model
1.73 mA becomes 1.76.

**Wi-Fi's level asks for no redraw.** It trembles, and would spend the panel's partial refreshes; whatever else
redraws brings it up to date. `wifi_rssi_dbm` in the reading is the level when the network was last up, and goes
through a sleep. Three arcs from -67 dBm, two from -75, one from -82, under that the dot: a CHOICE, by rules of thumb
and not measured here. The arcs that the signal does not reach are grey.

**The battery and Wi-Fi have a phone's shapes and proportions**, the owner's wish after the first evening on the glass:
the battery a short body with a thin contact apart from it, Wi-Fi a dot and arcs.

**The battery has its charge inside twice**, as a percentage and as how much of it is black. The digits are black where
it is empty and white where it is full (`gfx_swap_1bpp()`). At one bit a digit half black and half white is taken for
another, a "68" for a "63", so the black part ends beside the two digits or between them and nowhere else: that is
four steps, `BATTERY_BARS`, and digits two pixels further apart than the font has them.

**What is charged is a shape of its own at every step**, its four corners as round as they are in a full one: cut
straight at its right end it looked like a battery behind something. The line is 5 px, as the other icons', the white
within it 2, and the corners' radii 12, 7 and 5 from the outside in, about one centre. In the middle rows the steps end 17,
35, 53 and 62 px from the battery's left edge. The digits are 20 px high, so that a rounded corner is above or below them.

**On USB a bolt takes the percentage's place**, and the bars say about how full the cell is. The node then reads the
charger, whose voltage creeps up as a cell fills (`board_log.md`, "The battery gauge on the board"):
`board_battery_charging_mv`, four ESTIMATES from one tired cell. A better cell keeps under the second of them until
it is mostly full. So the bars start from the last percentage before the plug, where there was one, and the voltage
only raises them (`core/app/power_status.h`). They are drawn as they change, at most four redraws a charge. After a
boot on USB there is none for the minute that the gauge's window takes.

**With two bars the charge ends within the bolt**, which was half black and half white there and looked broken. That one state
has a picture of its own, `charge_with_bolt`: the bolt whole and black, and 2 px of the charge taken away around it. Of the 107
that the battery has, 0 to 100 %, not known, and five steps on USB, it is the only one where a bolt or a digit stands on the edge.

**CO2 and IAQ have one scale of words**: "Excellent" (IAQ alone), "Good", "Fair", "Poor", "Poor!". The two enums
were one scale under two names, and the word "Moderate" stood on both of them for different things. `air_level_t` is
in `core/domain/air_quality.h`, CO2's limits too. Both are judged on the number as the screen rounds it, which CO2
was not: 799.6 ppm read "800" beside "Good".

**No footer.** The time of the last reading is in the bar, behind an arrow that says it is no clock (ADR 0023). What
the notes counted -- sensors in error, readings stale or not calibrated -- each reading shows in its own place.
The room is the numbers': 200 px where there were 160, 88 where there were 72.

**A unit stands beside its name**, and the name is short enough for both. Gas resistance, in a build without BSEC,
is in kOhm up to 999 and in MOhm from there, so it needs no more than IAQ's three digits.

**Text is UTF-8** (`core/text/utf8.h`), a font a few runs of codepoints (`core/ui/fonts/font.h`). A character that
the font does not have is a box, never nothing: a blank would hide a missing translation. The three fonts of the
numbers have digits and signs alone; a letter at 200 px costs more than the whole of the 16 px font.

**A letter's uprights are as thick wherever it falls** (2026-12-29, the owner's finding: in "Pavetra", "t" and "r" were
thicker than the rest). A glyph is one bit a pixel, and an upright 5.4 px wide covers five or six by half, as it lies
between them: "P" and "a" had five, "t" and "r" six. The generator moves each glyph by the least part of a pixel, half of
one at most, that gives its uprights the width of the font's, and where a letter has two that no shift serves both, as
"н" at 42 px, it moves the inner side of one. What is thicker than 8 px stays as it falls. The small rings are drawn
apart, the degree's and the two of the units' percent, for each fell in its own way and was crooked in its own way. A ring is
drawn large and brought to whole pixels, its own mirror image both ways; the percent has one set down twice, and the
degree's is a circle. Every percent in Roboto is drawn so, not the units' alone. A point is an oval in the box that it had, or
all of a box only 3 px high, and a colon two of them. The zero of the numbers at 108 and 112, one wall of which was a pixel
thicker than the other, is one with its mirror image: at 108 what both of them have, at 112 what either has. A character's width and place in a line stay the font's.
`tests/unit/test_font.c` holds all of it.

**Icons are pictures of one bit**, generated and committed as the fonts are (`apps/tools/icon_gen`), a theme's set
of them one table by role. One bit because this panel kept residue in greys and never in black or white. At one bit
two parts closer than three pixels grow together, so that is what every part of an icon keeps from the next. The bar's
grey is a picture of its own, drawn first, and what is black over it need not keep clear of it.

**What is small is drawn in the pixels it will have**, not shrunk from one large drawing, where a line of 3 px fell on two in
one place and on four in another: the thermometer had one wall thicker than the other, and a molecule's three atoms 32, 35 and 37
px of white. The six symbols have a drawing for 34 px and one for 40, with every straight line on whole pixels. What is to be even is drawn once and
turned over; what there are several of, a gauge's marks, a cloud's dots, a molecule's atoms, is one set down several times. At 34
px the thermometer has two marks beside it, for three as thick as its other lines have no room there. The drop's light is an arc
along its wall, as thick as it and with 3 px of white between them. The menu's palette is one line all round, drawn in for the thumb, with four
paints: a bay cut out of a ring looked like a bite.
**The pictures are the review's, pixel for pixel** (2026-12-30), but for the drop's light and the palette, which the owner chose
after it, and the last row of the charge beside the bolt, which it had left out. The generator draws them from lines
and arcs all the same, so that a picture can be changed by a number; where no line gives a pixel of the agreed
picture, `touched()` names that pixel, for that one size. `tests/unit/test_home_icons.c` counts the shapes and the
holes of the finished masks.

### Not taken

- **Icons as a font's characters.** The set would be a font with one size of each, and a role a codepoint that
  nothing checks. The table is indexed by the enum it draws.
- **The bars in grey under a black percentage**, the first drawing. The owner preferred black ones; and it is grey
  that keeps residue.
- **Five black bars under a percentage with a white outline**, the second, which the panel showed first. In a body
  of a phone's proportions the outline leaves of them only splinters.
- **The black part as long as the percentage says.** Its end would pass through a digit over most of the
  range between a quarter and three quarters.
- **A redraw for each change of the Wi-Fi's level**, or for each one that lasts: the diagnostics screen has the
  number, live.
- **A USB icon with G1 alone**, "USB is in": the bolt says so. A charger and a PC would look the same.
- **The bars on USB from the voltage alone.** A good cell plugged in at 60 % would show one bar until it is mostly
  full.

## Consequences

- What the screen says without a word has to be learnt once. The diagnostics screen still says all of it in English.
- **`PERSISTED_STATE_VERSION` is 7**: the reporter keeps the signal, the policy the new fields of the reading. The
  first wake after the update starts as from a power-on.
- A session per report that ends well is `sent` in the log, where it was `online`.
- **The time is at the top**, and a redraw that changes it and a reading in the lower row spans most of the screen.
  A partial refresh pays for the rows that change and 0.2 ms for each one between.
- Whether the greys of a stale number and of the names are apart is for the panel to say (`board_notes.md`, open
  items). So is what the bar's grey leaves behind: a sign turns from grey to black and back by partial refreshes, on the
  panel that kept its residue in greys.
- The next languages need their words, and glyphs: a run in `generate_fonts.py`. The places are wide enough for all
  nine by the widths on the host. *They came with ADR 0061, ten of them.*
