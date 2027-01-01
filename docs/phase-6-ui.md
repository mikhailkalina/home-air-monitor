# Phase 6: a home screen that its user chooses

Written 2026-12-25, before the phase. It says what the code offers for the owner's vision, what is
missing, and what the owner has decided since ("Decided"). "A shape for it" has the order of work, begun on
2026-12-27, and how far it has come; "What is missing" and the trials are of the code before it.

What this file called a theme is **a style** since 2026-12-28, in the menu, the code and here (ADR 0060).

**The vision** (the owner's, 2026-12-25). The look is a theme that a designer replaces: an ordinary
one, winter, digital, retro. Within any theme the user arranges the home screen: which quantity goes
where, how large, and as what -- CO2 as the large field for one, temperature and humidity for
another, pressure as a barometer's needle or as a number.

## Decided

The owner's, 2026-12-26 and 27:

- **Styles and layouts are ready-made and chosen in a menu on the device**, and built into the
  firmware: a new one comes with an update. No free arrangement.
- **Readings are numbers only for now**: no needle, bar or picture. A barometer's dial waits.
- **Two layouts, which say which readings are large** (2026-12-28): CO2 and IAQ, "Air"; temperature and
  humidity, "Climate". Both show all five. "All five alike" went first and then CO2 alone, whose row of four
  others had room for small type only.
- **Three styles, and each has both layouts** (2026-12-28, ADR 0060): A, a card for each reading on a grey
  ground; B, thin lines on white; C, the large ones at the left and a list at the right. All in Roboto. A
  device that was never asked starts in A with Air.
- **States are icons, not words**, and what words are left stand alone, so that no language has to
  bend them: no "ERR", "warm", "online", "USB" or "all sensors OK".
- **The unit stands beside the quantity's name**, the name short enough for both, and the numbers
  grow. The footer goes, its room to the readings and what it said to the bar.
- **The bar**: three stripes in a frame, the date and the time of the last reading, and four icons, from the right edge: the battery; Wi-Fi with its
  last level; how the last exchange with the broker ended; touch, grey with the stripes while it is asleep and crossed
  out if it fails. What is off, not known or out of the signal's reach is grey, and black is what is there (2026-12-29,
  ADR 0057; its pictures are in `docs/status-bar/`).
  **An icon is always there, in its place, and says how things are.** A fifth joined them once the
  screen was built, left of touch, and only while a PC is at the end of the cable: USB for the serial
  port, a memory stick for the card lent as a disk. A sixth on 2026-12-30, between touch and USB: the card of the recordings and what the
  device does with it (ADR 0064). "Pavetra", the working name, went from the bar that day, for the date's sake.
- **The battery has its charge inside twice**, as a percentage and as how much of it is black, the
  digits white over the black. On USB a bolt takes the digits' place, and the black says about how
  full the cell is. It and Wi-Fi have a phone's shapes, the owner's wish of the same evening.
- **The menu**: the stripes open it, and each of its lines opens a page, the firmware's too since 2026-12-31 (ADR 0067). "Screen" has the layout, the style and the units, a tap for each choice; then the languages, and the diagnostics
  screen, which opens from nowhere else; between those two, since 2026-12-30, the card. Every page has one header: a house, which leads home, the way back to the menu,
  and its name in the middle. What leads somewhere has a frame, and nothing else answers (2026-12-29, ADR 0058, amended). *Tiles on two pages since 2026-12-31, with the way back in the header
  and the sensors, with their units, on one page (ADR 0058, amended again).*
- **The languages have a page of their own** (2026-12-29): ten buttons in two columns,
  English first and the others by the alphabet of their own names ("What the languages ask", at its end).
- **A tap on a reading opens its graph.** Built 2026-12-30, ADR 0062.
- **The sensors have a line in the menu and pages under it** (2026-12-30): "Датчики", with what is found there beside it;
  behind it a list of the five readings; and for each a page with its settings, which are the units of temperature and
  pressure so far, and the way to its graph, the same one that a tap on the reading opens. Which part measures it is not said there. In Russian not "Сенсоры": in that language's words "Сенсор" is the touch panel already.
- **The graph's screen has the last hour, 8 hours, day, week or month**, chosen by buttons on it, and the lowest, the mean and
  the highest of that time in a row of their own (2026-12-30). It is the first of three that were drawn, and what changes on it is redrawn at
  once and in part, as in the menu. It opens on eight hours, by what the board's own recordings have to show (ADR 0062,
  amended), and the pressure's on a day, the owner's choice of 2027-01-01. Two arrows in its header lead back by as much as it shows, and forth again.
- **The card has a page**, by the owner's plan of 2026-12-30: how the recording goes, what is free and used, and one button, which
  ejects the card after a second question, connects it again, or looks for one (ADR 0064).
- **Not now, though weighed that day**: a grey band about the curve for how sure it is, the limits of CO2 as lines across its graph, and
  yesterday's curve in grey behind today's.
- **The history is in the internal flash** (2026-12-30): it outlives a sleep and a loss of power, and needs no card. The
  partition table is changed once, over USB, for it and for a crash's dump together.
- **The units are the user's choice**: Celsius or Fahrenheit; hPa, mmHg, inHg or kPa. Celsius and hPa
  until another is chosen, whatever the language, and English until another language is.
- **The time stays in the bar**, an arrow before it, and since 2026-12-30 the date always; on USB the seconds too, small and grey.
- **Four words for the air, the same for CO2 and IAQ**, and the worst with "!"; white on black from
  "Poor" on, and beside the reading that it is about; in Climate, but for style C, a face in the word's
  place (2026-12-28), or its numbers would be smaller. No space before the "!" in any language. None for
  temperature, humidity and pressure. The
  limits stay as they are:

  | | Excellent | Good | Fair | Poor | Poor! |
  |---|---|---|---|---|---|
  | CO2, ppm | -- | under 800 | under 1200 | under 2000 | from 2000 |
  | IAQ | to 50 | to 100 | to 150 | to 200 | over 200 |

- **No icon for all the sensors together**: a failed one shows in its own place.
- **The update and empty-cell screens** follow the same rule: icons, a percentage, words that stand
  alone.
- **When**: from 2026-12-27, on a branch for each step.
- **The device speaks ten languages**: Russian, English, Belarusian, Lithuanian, Polish,
  Spanish, Italian, French, German and, since 2026-12-29, Ukrainian. The log, the console, the names in Home
  Assistant and the diagnostics screen stay English. A native speaker reads each translation before it ships.

`requirements.md` names graphs and a touch menu only, and `architecture.md` sends the reader here. What
this changes of ADR 0021, 0023, 0025, 0031 and 0043 is in ADR 0057.

## The home screen, as drawn

Both pictures are of the firmware of 2026-12-31, put together from the golden frames, `tests/golden/screen_home_*.png`,
`screen_menu*.png`, `screen_look.png`, `screen_languages.png`, `screen_sensors*.png`, `screen_card*.png` and `screen_history_*.png`, which are what holds when the two differ. Until that day the
first mocks stood here, agreed on with the owner on 2026-12-27, whose looks ADR 0060 had replaced a day later.

![Each style in each of its two layouts on an ordinary day, and one of them with its readings in other states](phase-6-home-screen.png)

**What a place can show** is the same in every style and layout:

![The places of the bar and of a reading, what each can show, the menu, its pages, the card's among them, and a reading's history](phase-6-home-map.png)

| Place | What it shows |
|---|---|
| Name and unit, above the number | always there, in every state |
| Mark, right after the unit | nothing for a fresh reading; a clock for an old one, whose number is grey too; a question mark for one not calibrated yet |
| Number | the number; or in its place, as large, an hourglass for warming up, a cross for a failure, a dash for no such sensor |
| Word | CO2 and IAQ only, and only with a number: beside its name, under the number or opposite it, by the style and the layout. White on black from "Poor" on |

- **Temperature, humidity and pressure have no word**, large or small: there are no limits for them
  in the requirements. Their marks and states are as every other reading's.
- **It fits in all ten languages and every unit**, by the widest name, unit and word of any and by
  "40000", "-40.0", "100", "29.92" and "500".
- **It is the width that bounds the numbers**, not the height: Roboto at 150 to 172 px for the large
  ones, 82 to 118 for the others. The columns are not equal, each as wide as what it can say.
- **What is left to translate**: three names, two of them in full as well -- "CO2" and "IAQ" are the same
  everywhere --, four words for how good the air is, and the menu's ten, "Language" among them. A style is a letter.
- **An image without BSEC** has gas resistance in IAQ's place, in kOhm up to 999 and in MOhm from
  there: 1,118 kOhm, seen once, is "1.1", and no wider than IAQ's three digits.

**The units.** A reading is converted where its text is made, in the view model, and nowhere else: the
deltas, the recordings, the log, the diagnostics screen and Home Assistant, which converts by itself,
stay in Celsius and hPa.

| | On the screen | A step of the last digit |
|---|---|---|
| Celsius | 23.4 | 0.1 C |
| Fahrenheit | 74.1, and 104 from 100 on, or it would need a wider place | 0.06 C |
| hPa | 1013; millibars are the same number | 1 hPa |
| mmHg | 760; in Russian and Belarusian "мм" | 1.33 hPa |
| inHg | 29.92 | 0.34 hPa |
| kPa | 101.3 | 1 hPa |

**The battery on USB.** With USB in, the ESP32 reads the charger's voltage and not the cell's
(ADR 0043), which is why there is no percentage. But that voltage creeps up as a cell fills. Four
charges in the card's logs agree on how (`board_log.md`, "The battery gauge on the board"), so four steps
can be had, each an ESTIMATE from one tired cell:

| Bars | 1 | 2 | 3 | 4 |
|---|---|---|---|---|
| From, V | 4.000 | 4.190 | 4.202 | 4.213 |
| The charge there, % | 7-11 | 31-38 | about 62 | 88-93 |

- A better cell stays under 4.19 V until it is mostly full. So the bars start from the last percentage
  before the plug, where there is one, and the voltage only raises them.
- They only rise while USB stays in: at most four redraws a charge, and none from the ADC's noise,
  which took back 4 mV at the most.
- **No cell at all reads as a full one**: a bolt in a black battery.

What the icons can and cannot say on this board:

- **The bolt is "USB is in", not "charging"**: the charger's two signals reach its LEDs only.
- **The battery is black and white alone**, so nothing in it is drawn on a grey, where this panel kept
  residue. Where it is full the digits are knocked out, and its black part never ends in a digit.
- **The Wi-Fi's level asks for no redraw of its own**, or the panel would spend its partial refreshes
  on a trembling signal: it is brought up to date with the next one. Wi-Fi lost or found does ask, a
  minute later, as now (ADR 0031). On a battery the level is the last report's, one more thing to
  keep through a sleep.
- **"Sent" is new to the core**: `link_status_t` has online, no broker and no Wi-Fi.
- **The tick says that Home Assistant has the numbers on the screen**, by a report or by the session that USB keeps.
  Three dots in its place, on a battery: they are newer than the last report (since 2026-12-28, ADR 0057).
- **All grey is "not known yet"**, the cloud and Wi-Fi in the first minute after a start.
- **On a battery touch is grey nearly always**: it works for the button's minute. It costs no
  redraw more than the sign that comes and goes today. A line across it is a fault.
- **The time is of the last reading, not of now** (ADR 0023). In the footer the word "updated" said
  so; in the bar a time alone would look like a clock that has stopped, hence the arrow before it.
- **The time at the top costs next to nothing**: a partial refresh pays for the rows that changed,
  and 0.2 ms for each one between them.

## What holds already

- **Meaning is apart from drawing.** `core/ui/view_model.c` decides, `screen_home.c` draws, and in
  the product one place calls it, `screen_controller_render()`. No port, driver or adapter changes.
- **A screen need not say what it changed.** Each redraw draws the whole frame, and
  `framebuffer_diff_dirty_rect()` finds what differs from the glass. Any layout gets partial
  refreshes without a line of its own.
- **A change of theme or layout is a change of screen**: `update_policy_request()`, a full refresh.
- **The quantities are one list** (`quantity_t`), each with its status and accuracy.
- **A designer's assets have their tools**: `font_gen` for a typeface, `image_gen` for pictures in
  the panel's greys, the simulator and its PNG frames for the result.
- **There is room**: an image of 1.5 MB in a slot of 4, and the 7.9 MB partition `storage` unused.

## Two trials, on a copy of the tree

| Trial | What it took | What came of it |
|---|---|---|
| White on black | the six `VM_INK_*` | every screen turned over; 121 of 125 tests passed, and the four that failed were the golden frames |
| Temperature as the headline, CO2 in its cell | two lines of `screen_home.c` | three tests failed: the golden frames, the layout's, and the core's bound on a partial refresh's area |

The second showed three things:

- the headline's band still said "Moderate", CO2's word, beside the temperature, and **no test
  looks at that**;
- "40000" at 72 px is 226 px wide, where a cell has 204;
- CO2's number and its band, now at opposite corners, are flushed as one rectangle: there is one
  bounding box for all that changed.

## What is missing

As the code was before the first step. Of it, the first two, the sixth to the ninth and the eleventh are done, and of
the fifth a hidden quantity asks for nothing any more ("In this order").

1. **A theme.** Inks are macros of `view_model.h`, and the view model itself gives each field its
   ink; the typeface is named in each `screen_*.c`; the marks are `static` in `screen_home.c`.
2. **A widget.** `draw_headline()` is CO2's, `draw_grid()` is four equal columns, and the places are
   constants for 960x540.
3. **The number.** `vm_field_view_t` has the text and not the value, so a needle has nothing to turn
   by. Nor has it a range, or a band for any quantity but CO2 and IAQ. Not needed while readings are
   numbers.
4. **Primitives.** `gfx.h` has horizontal and vertical lines, rectangles, one-bit glyphs and opaque
   pictures: no slanted line, circle, arc or filled polygon, no picture with a transparent level, and
   nothing that keeps a widget's ink inside its place. The icons are bitmaps and need none of it; a
   graph will.
5. **A policy that knows what is on the screen.** `update_policy.c` has one delta for each of five
   quantities and the battery, whatever is shown:
   - a hidden quantity still asks for redraws. It does today: gas resistance changing its status
     while the cell shows IAQ. Nothing is flushed, but the rail rises for it, 5 mC;
   - the VOC index has no delta, so a widget of it would stand still;
   - a style finer than the delta lags: humidity with a decimal, a long needle.
6. **A place for the choice.** `settings_t` (gone since, ADR 0059) is two numbers, and a record of another size is taken for
   none: a field added there loses what the owner has set. The theme, the layout, the language
   and the two units want a key of their own.
7. **A menu**, and touch by place for it. A tap anywhere changes the screen, though `tap_event_t` has
   its x and y; for a graph, the layout says which reading is under the finger. On a battery touch
   works for the button's minute only.
8. **Words in one place.** They are literals in `view_model.c` and the `screen_*.c`.
9. **Characters.** Fonts cover ASCII, `font_t` holds one run of codepoints that starts below 256, and
   `gfx_draw_text()` takes a byte for a character. **One that a font lacks is skipped in silence**,
   so a digits-only font would show a failed sensor as nothing, where 15.1 of the requirements asks
   for the error.
10. **History**, for the graphs. Nothing keeps any, and `port_files` does not read. What a deep sleep
    is to leave must be kept through it, and the retained block has 5,032 of its 6,144 bytes taken
    (as built on a PC).
11. **Tests over combinations** of theme, layout and language. `test_screen_home_layout.c` knows this
    one layout's coordinates.

## What the panel asks of a style

- A changing value stands on plain white or black. Residue showed in greys and along fine patterns
  (`board_log.md`, "Residue that survives full refreshes"), so a picture goes around the values, not
  under them. Style A's grey ground lies around its cards for that reason.
- Whatever does not change stays where it is, whatever the reading's width (ADR 0021).
- Greys 0 to 6 look black or nearly so, and the useful ones are 8 to 14: `EPD_SIM_LEVEL_LIGHTNESS_PERMILLE`
  has how light each is (ADR 0013, amended).
- In a partial refresh a changed pixel goes through white (ADR 0035): on black, digits blink white.
  Nobody has looked at a dark screen on this glass yet.

## What the languages ask

What they were expected to ask, before they were built; what was built is ADR 0061. Measured 2026-12-26 with `font_gen`'s
own way of drawing DejaVu Sans, over **draft translations that no native speaker has read**, and for nine languages:
Ukrainian joined them on 2026-12-29. It changed no place and no size, and added six characters to the 257, "ґ", "є", "ї"
and their capitals, which Roboto has.

**The fonts cost little.** The nine alphabets, the degree sign, the subscript two and a few marks
are 257 characters, 162 of them beyond ASCII, and DejaVu Sans has all. The table is of the screen before
ADR 0060. Roboto, which has them too, took 88 KB then, and the ten languages made the image 52 KB larger, as had been
estimated: each font has the characters of its own words, and no more.

| Fonts of one theme | KB |
|---|---|
| Today: ASCII at 32, 40, 48, 72 and 160 px | 149 |
| All 257 at 32, 40 and 48; digits and signs alone at 30, 88, 108, 116 and 200 | 115 |
| All 257 at every size | 469 |

The second is the one to take, and with icons for the states no word stands at a number's size. At
200 px a digit is 148 px high, and `font_glyph_t`'s `y_offset` ends at 128: the format grows anyway.

**The screen before phase 6 was too narrow for them**, which the new one answers. In pixels:

| Place | Room | What does not fit |
|---|---|---|
| A cell's label, 32 px | 204, the first cell 218 | "Temperature" fits the first cell alone, in English too, and in Russian (220) not even that; "Вільготнасць" 224 |
| CO2's band, 48 px | 244 | "very poor" in six of the nine, up to 363; "moderate" in Lithuanian, 272 |
| A word in a number's place, 72 px | 204 | "warm" in six of the nine, up to 304 |
| The footer, 40 px | 920 | Russian 983, Belarusian 986; Spanish 918 |
| The status bar, 40 px | 667 | all fit, Belarusian the widest at 651 |

So:

- a layout gives each word the room of the widest language;
- **a phrase is not put together from pieces.** Russian, Belarusian, Ukrainian, Polish and Lithuanian have more
  than one plural, and an adjective follows its noun's gender: a word alone, or a number after it;
- buffers count bytes, and a Cyrillic letter is two;
- the decimal sign, a comma in all but English, and the date's order belong to the language, and the units' names in
  Cyrillic, "кОм", "МОм" and "мм", too;
- **a style's typeface must have all 263**, Belarusian's "ў" and Lithuanian's "ė" among them, and
  many decorative ones do not. The digits may have a typeface of their own, seven segments for one.

**The words themselves** are in `core/ui/languages.c`, all but the English ones and the Russian ones for the air drafts
until a native speaker has read them. What was weighed for the third of the words for the air, "Fair", the hardest to
find a short one for, and may be taken yet:

| | Taken | Others |
|---|---|---|
| English | Fair | Moderate |
| Russian | Терпимо, the owner's choice | |
| Belarusian | Цярпіма | Так сабе, Нармальна*, Прымальна* |
| Ukrainian | Помірно | Терпимо, Прийнятно*, Задовільно* |
| Lithuanian | Pusėtinai | Neblogai, Vidutiniškai* |
| Polish | Średnio | Znośnie, Umiarkowanie*, Dostatecznie* |
| Spanish | Regular | Aceptable, Moderado |
| Italian | Medio | Discreto, Accettabile* |
| French | Moyen | Correct, Passable, Acceptable* |
| German | Mäßig | Mittel, Akzeptabel* |

**A word with a star is wide**: one of them, in one language, makes a word's or a number's size smaller in
every language, for a place has one size. `test_home_layouts` says so when it does not fit.

**The languages in the menu**, on their page, in the order that the owner settled on 2026-12-29:

| Left | Right |
|---|---|
| English | Lietuvių |
| Deutsch | Polski |
| Español | Беларуская |
| Français | Русский |
| Italiano | Українська |

- **English first, for it is the default, and the others by the alphabet of their own names**, Latin before Cyrillic. It
  puts no language above another by anybody's judgement, and one is found where a reader of it looks. Each is written in
  itself, and there are no flags, which stand for countries.
- **They need a page of their own.** The longest name is 172 px wide in the menu's type and an option there 157, and ten
  in one line would be 59 px each, less than a finger. So the menu has a line for it: a globe, for whoever cannot read
  the language that is on, "Language", the one in force, and the angle of every line that opens a page.
- **The number that is stored is not the place in the menu.** 0 is English, and a language added later is last among the
  numbers and in its alphabetical place on the page.

## A shape for it

Three things, each replaceable without the others. A style and a layout were two of four until the second look
came: no size and no place belonged to one of them alone (ADR 0060).

- **The view model** says for each quantity its value, status, band and text, and no longer an ink.
- **A style in a layout** is a `const` table: for each widget a quantity, a place, and the fonts and
  icons that it is drawn with there; the lines between them, or that they are cards. A reading is a
  number in every one; another kind of indicator, when one is wanted, is code once. The combinations
  with the languages are finite, so a test draws every one at its widest and holds each widget to its
  place. The status of a value is always drawn: no table turns it off.
- **A language** is a table of words by an enum, with its decimal sign and date order. A word
  missing in one is a failed build or test, not a blank.

What is stored is five numbers that never change their meaning, each under a key of its own: the style, the layout, the
language and the two units. One that the firmware does not know, after a step back to an older image, is the
default.

The policy then takes its deltas by `quantity_t` from the widgets on the screen, none for what is
not there.

In this order:

1. The present screen as the first theme and layout, **the ten golden frames byte for byte**. *Done
   2026-12-27, ADR 0056.*
2. The policy's deltas from the layout. *Done 2026-12-27, ADR 0056's amendment.*
3. The fonts' format and UTF-8, the icons, the bar and the new home screen, still in English. *Built
   2026-12-27, ADR 0057, and accepted on the panel the same day.*
4. The other two layouts, the units, the choice stored, and the menu. *Built 2026-12-27, accepted on the
   board on 2026-12-28, ADR 0058.*
5. Three styles in two layouts, by the owner's own mocks, and the menu's line for them: this was to
   come after the languages, as "a second theme, by a designer", and be the test of whether the seam is in
   the right place. The seam was not, and ADR 0060 moved it. *Built 2026-12-28.*
6. The languages, ten of them, and their page. *Built 2026-12-29, ADR 0061; on the board since that day, and the words are drafts.*
7. History, and a graph for a tap on a reading. *Built 2026-12-30, ADR 0062; on the board since that day.* The month, and the
   steps back, the same day.
8. The date and the card in the bar, and the card's page. *Built 2026-12-30, ADR 0064; on the board since that day.*
9. The menu in tiles, with a way back in its header, and partial refreshes from page to page, by a plan of the owner's with every screen drawn.
   *Built 2026-12-31, ADR 0034, 0058 and 0062, amended; on the board since that day.*

What came after these is under "What the phase was to have before this plan".

The update and empty-cell screens get the languages, and need no styles.

The first two steps change nothing that is seen. What is seen changes in the third.

## What the phase was to have before this plan

`architecture.md` section 10 gave phase 6 as "touch menu, error screens, NVS config, OTA, watchdog, on-device contract
tests", and `requirements.md` 16, "Phase 5", asks for crash diagnostics as well. This plan was written about the screen and
left the rest out. Held against the code on 2026-12-29:

| Asked for | What there is |
|---|---|
| A touch menu | Done: ADR 0058 and 0060 |
| Error screens | Done otherwise: a failed sensor shows in its own place, and the diagnostics screen says which and how often; an update that fails and an empty cell have screens of their own (ADR 0039, 0054). No other is needed |
| Settings in NVS | Done: the look, what BSEC has learnt, and since 2026-12-30 the network, the broker and their passwords (ADR 0065, 0066) |
| Firmware updates | Done: from the card, and since 2026-12-31 over the network, rolled back if the new one does not start (ADR 0037, 0067) |
| The watchdog | Done: ADR 0045 |
| Contract tests on the device | Done for every port but `port_display`, which has no suite on the host either |
| Crash diagnostics | Done: the reason of the last reset, and after a hang what stood still, are in the log, and since 2026-12-30 every task's stack is on the card (ADR 0063) |

So these are left as well, a branch for each, after the languages and the graphs:

1. **The network and the broker kept on the device**, and changed without a new build. Agreed with the owner, 2026-12-30: the storage and
   the console first, *built that day, ADR 0065*; then a page on the device's own access point, opened from a line "Network" in the
   menu, for whoever has no cable, *built 2026-12-31, ADR 0066*. No BLE.
2. **Firmware over the network**, after the storage of the first: until then an image had the passwords in plain text, and
   one offered on the network would have given them to whoever asked. An image with BSEC comes from the owner's own network in
   any case, never from a public release: the library is Bosch's (`THIRD_PARTY_NOTICES.md`). *Built 2026-12-31, ADR 0067*: a script on
   the PC signs a release and offers it through the broker, and the device fetches it when it is asked to, on its page "Firmware" or in Home Assistant.
3. **A crash's dump kept in flash**, for the next boot to put on the card. Done, 2026-12-30 (ADR 0063), in the partition that
   came with the history's.
4. **The SCD41's calibration** (`requirements.md` 13.1, 17.3): a forced one, in outdoor air, and the automatic one
   switched on and off, on a page of its own: CO2's, where it was to be, is gone since the
   menu is in tiles, whose second page has room. The driver offers neither; the sensor runs with the automatic one on, as it comes.
5. **A contract suite for `port_display`**, over the PC's displays and the board's.

## Still open

- A native speaker's reading of each translation.

## Until then

Nothing of phase 5 needs changing for this. One thing not to spend: the 1.1 KB left in the retained
block.
