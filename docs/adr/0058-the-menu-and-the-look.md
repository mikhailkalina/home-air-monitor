# 58. The menu, and the look that it chooses

Date: 2026-12-27

## Status

Accepted, phase 6, its fourth step (`docs/phase-6-ui.md`, which has the picture that the owner agreed to). Verified on
the host, and on the board on 2026-12-27 (`docs/hardware/board_log.md`, "The menu, on USB and on a battery"). It
changes what ADR 0025, 0034, 0038 and 0056 say of a tap, of the diagnostics screen and of the layouts' kinds, each
noted there. The battery's settings that it speaks of went on 2026-12-28 (ADR 0059).

**Amended by ADR 0060**, the same day:

- The menu has a line for the style, `look_style`, under the layout's. A layout is named in words now, "Air" and
  "Climate", and the small pictures are the styles', drawn in the chosen layout.
- "CO2 large" and "all five alike" are gone. Air, with CO2 and IAQ large, has the first one's number, 0, the default.
- A widget has no kind: its form is in the table (`core/ui/home_layout.h`).

**Amended on 2026-12-29**, the owner's wish: each line begins with a picture of what it is for, which stays the same in
every language: a screen in panes, a palette, the thermometer and the gauge that the home screen has before the same
two quantities, a globe, a pulse. The options begin 12 px further right for it and are 157 px wide, not 160.

**Amended on 2026-12-29 again**, by the owner's description of how one gets about in the menu, and by what they said of
each image that day:

- **The menu opens pages, and nothing is chosen on it.** Six lines were all that the panel holds, and the network, the
  sensors' calibration and the rest of `docs/phase-6-ui.md` are to come. So the layout, the style and the two units have
  a page, "Screen", beside the languages' own, and the menu a line for each page. Beside its name stands what there is to
  choose, "Layout, style, units", in the words of the page itself; what is chosen, "Air, A, °C, hPa", stood there first,
  and told nobody what the page is for. Beside the diagnostics stands what that screen tells of, "Sensors, network,
  battery", in the language that is chosen, though the screen itself stays English. The languages' line has the one that
  is chosen, which is how one finds the way out of a language that one cannot read. A unit is one tap and one full
  refresh further away than it was. Pages turned to the left and right, or scrolled, were drawn for the owner too: one
  would have to look for a line through them, and each turn is a full refresh.
- **What leads somewhere is a button, and nothing else answers**, by the owner's drawing of that evening
  (`core/ui/button.h`): a frame of 2 px with corners of 10, in the grey of a line. On the home screen it is about the three
  stripes, and "Pavetra" beside them opens nothing any more. A page has two in its header: a house, where the stripes
  were, which leads home from every page at once, and beside it, on all but the menu, an angle with the word "Menu", one level back.
  Until then there was only the second, with the name of the page one was on, and that is not where it leads. A line of
  the menu has its button right of its name, with what is found there and the angle turned over; the firmware's has none.
  The options of "Screen" and the languages are the same buttons, black when they are chosen. A finger is wider than
  a frame: the corner answers over 100 x 72 px, a line of the menu from its button to the panel's edge and over its
  whole height.
- **The product's name is the home screen's alone**, and it is "Pavetra" there now, a working name, where this ADR says
  "Home Air". Every page behind it, the diagnostics too, has one header, 73 px high, drawn by one function
  (`core/ui/menu_parts.h`): the house, the way back, and in its middle the page's own name, "Menu" or what the menu's
  line calls it, in the language that is chosen and in the type of the product's name.
- **The bar's icons are the home screen's alone.** For a day the five stood in the header of every page too, and one
  that changed redrew the page. Whoever chooses a layout does not look at them, the diagnostics screen says the same in
  words, and home, where they are, is one tap from anywhere. So nothing but a finger redraws the menu and its pages, and
  the diagnostics are redrawn by what they tell of.
- **What was on the board that day and undone by the owner**: the whole header and the whole line of the menu to
  answer; the angles alone, with 2 mm around them; the angle with the page's name, and no frame.
- **The menu says the firmware's version, and no other screen does**: a line "Firmware" that opens nothing and has no button. A
  page for it comes with something to do there. **It is the menu's last line, whatever is added**: a new line goes above it,
  and nothing builds otherwise (`core/ui/screen_menu.c`). The owner's rule. The version is what ESP-IDF takes from git and Home Assistant shows; until
  that day nothing on the glass said it. Where it stood before -- in a grey in the menu's header, on the line of the
  diagnostics, in that screen's header -- it was too light to read or in another's place. The composition gives it to the
  core with the other facts that only it knows (`app_hooks_t::facts`), and there is room for all 31 characters that ESP-IDF
  lets one have.
- **The diagnostics screen is touched without leaving.** Nothing under its header leads anywhere, and "tap to return" is
  gone. Its lines stay English (ADR 0061), and stand 34 px apart where they were 36: thirteen of them have to do with 27
  px less.
- **The clock's state has a line of the diagnostics screen**: "Clock  set  from sntp" under the network's two. The room is
  gas resistance's, which has IAQ's line now, and only where nothing gives an IAQ, by the home screen's own rule
  (`view_model_quantity()`). Both are of one sensor and warm up together, and the screen never had their numbers, so a line
  for each said the same twice. What it no longer says is a gas reading that BSEC marks invalid beside an IAQ that goes on;
  the log has that.
- The menu's lines are 77 px high for the header's sake, not 79.

**Amended on 2026-12-30**, with the history of the readings (ADR 0062):

- **The menu has a line for the sensors**, the second, under "Screen". Behind it is a list of the five readings, and behind each of them a
  page with its settings and the way to its graph. In Russian it is "Датчики": "Сенсор" is the touch panel in that
  language's words already.
- **The units are chosen on the pages of temperature and pressure**, and no longer on "Screen", which has the layout and the
  style. One setting has one place, and a unit is the reading's. It is four taps from home, or three by
  way of the reading's graph. The graph is in the unit that is chosen, and nothing else is but the home screen.
- **A tap on a reading at home opens its graph.** Under the bar everything answers, and a finger between two readings
  means the nearer one. Nothing there has a frame: that rule is the menu's, and five frames would be the loudest thing on the
  screen.
- **The way back leads one level up**: from a graph to the reading's page, whichever way one came, from there to the
  list, from that to the menu. The house leads home from everywhere, as before.
- **A page says nothing of the part behind a reading.** The drafts had a line "Sensor  SCD41"; whoever looks at CO2 has
  no use for it, and the diagnostics screen has it. The owner's word.

**Amended on 2026-12-30 again**, with the card of the recordings (ADR 0064):

- **The menu has a line for the card**, the fourth, above "Diagnostics", and six in all with the firmware's. Beside its name stands how it goes
  now, "Recording · 9.6 GB free", and not what is to be found there: it is the one line whose button answers the question by itself.
- **So the menu is redrawn by itself after all**, by a partial refresh, while that line says otherwise than it did. The card's two pages are too.
  They look once a second, as the diagnostics do.
- **One question is asked before something is done**, and it is this one: an ejection stops the recording until somebody thinks of it. Every
  choice of the look is still one tap.
- The product's name is on no screen now (ADR 0057, amended).

**Amended on 2026-12-31**, with the network set up from a phone (ADR 0066):

- **The menu has a line for the network**, between the card's and the diagnostics', with the name that was given and how it goes with it:
  "Home · Connected". It is redrawn by itself as the card's is.
- **The menu's lines are 66 px high**, 7.2 mm, for there are seven and six of 77 px filled the panel. Its pages keep the 77. There is no room for
  an eighth: what comes next goes on one of the pages, as firmware over the network would on one of the line "Firmware".
- **The firmware's line has a page**, the same day (ADR 0067): it opens and has its button as the others do, and the page has the version that runs, a newer
  one if somebody offers it, and a button that installs that. Beside the line's name stands the newer one, "v0.6.2 available", where there is one.

**Amended on 2026-12-31 again**, after a plan of the owner's with every screen drawn: *tiles*. It takes the place of what is said above of the menu's
lines, of the header, of the page "Screen" and of the pages of the sensors.

- **The menu is tiles in two columns of three, and has a second page** (`core/ui/screen_menu.h`): Screen, Sensors; Language, Network; SD card, Diagnostics;
  and on the second the firmware. Seven lines had filled the panel at 7 mm each, and the eighth had no room. A tile is 452 x 136 px, and all of it is the button. Two arrows in the header turn
  the page, and end with the pages. Whoever comes back from behind a tile finds the page that it is on, and whoever comes from home the first.
- **A tile says what is chosen there or how it is**, and no longer what is to be found: "Air" with the picture of the style, "°C · hPa", the language, the network's name
  or what is the matter with it, "Recording · 9.6 GB", "No errors". What is wrong goes before what is not where both have no room.
- **The diagnostics' tile counts what is wrong now** (`diag_health()`): a sensor that fails, or readings in error; the touch controller or the clock that do not answer; the
  way to Home Assistant; a card that is full, lost or refuses; the battery's gauge. Not what failed once and works again, nor a card that somebody took out, nor a number not calibrated yet.
  Until every sensor has started once it is a dash, for "No errors" would be a guess.
- **What leads nowhere now is grey all over**, frame and picture, and a tap on it asks for nothing: the arrow at the last page, and the stripes at home while touch is
  asleep, whose frame was dark until then. `button_state_t` has the three states, available, chosen and off, and no screen has inks of its own for them.
- **The firmware's tile leads to its page as the others do**, whether or not a newer one is offered, and has the version that runs, or "v0.6.2 available". The plan has it grey, being drawn before there was a page behind it (ADR 0067); that
  no longer holds, the owner's word.
- **The header says the way**: the house, "Menu", "Sensors", and the name of the page, each joined to the next by a line of 15 x 2 px. Every one but the last leads there at once, so from a graph the menu is one tap
  and not two. The angles are gone, and the name stands at the end of its way and not in the middle. One function lays it out for the drawing and for the finger (`menu_header_t`, `core/ui/menu_parts.h`).
- **The layout and the style are one tap**: six pictures of the home screen, the layouts beside each other and the styles under each other. A choice is up to two items now, `look_choices_t`; each is stored under its own key
  as before, and told to the log by itself.
- **The page of a sensor is gone.** "Sensors" has the five readings as they are, with their states, each a button that opens its graph; and under them the units of temperature and
  pressure, whose choice shows at once in the readings above. The page is redrawn when the home screen would be: by its deltas, and by a change of state.
- **From page to page it is a partial refresh**, home and back a full one (ADR 0034, amended).
- **At home a tap counts only while the glass says that touch works.** Asleep the controller hears nothing in any case; but between the redraw that turns the sign grey and the sleep, and before the
  first frame, a finger could open what the glass said it would not.
- Swiping between the menu's pages, which the plan leaves open, is not built: `core/app/tap.c` takes a long movement for no tap, and the arrows do it.

## Context

The owner wants the home screen's layout and units chosen on the device, by whoever stands in front of it. There was one
layout and no choice, and a tap anywhere changed the screen: `tap_event_t` had a place that nobody looked at. A tap
on a reading is to open its graph one day, so the way in to everything else had to be somewhere else.

`settings_t`, a battery's two settings, is one record of a fixed size. A field added to it makes a record of another
size, and that is taken for none: the owner's interval would be lost by an update that brings a unit of pressure.

## Decision

**"Home Air" opens the menu and closes it.** *Since 2026-12-29 the stripes before it open the menu, and a house in
their place closes it.* On the home screen the title alone answers; its target reaches down to the first reading and right to the time, for a finger is wider than
a word. A tap on a reading does nothing until there are graphs. *There are since 2026-12-30.*

**Every choice is one tap, and in force at once**: nothing to confirm, nothing to leave with "OK" or "Cancel". The
menu has a line for the layout, one for each unit, and the diagnostics screen as its last, which opens from
nowhere else. The theme and the language get their lines with the second theme and the languages. *Both have them: the
style since ADR 0060, and the language, whose line opens a page of its own, since ADR 0061. Since 2026-12-29 the layout,
the style and the units are on a page too.*

**One table draws the menu and says what is under a finger** (`core/ui/screen_menu.c`; the options' is
`core/ui/screen_look.c` since 2026-12-29), so the two cannot disagree. A
layout's option is a picture drawn from the layout's own table, and needs no word in nine languages.

**A choice is a partial refresh, the way home a full one.** On the menu only black and white rectangles turn over, on
white, a few times in a visit; the full refresh that follows (ADR 0034) clears what they leave. So they are not
held to the budget of partial refreshes, as the diagnostics screen's are not (ADR 0038). The home screen is drawn in
the new look once, when the menu is closed, and not once for each option tried.

**The menu goes home after a minute untouched.** Nothing is lost by it, and a menu left up would hide the readings.
Any touch begins the minute again, and so does one of the diagnostics screen's five.

**On a battery, a screen closed by a tap leaves ten seconds for another** (the owner's, 2026-12-28,
`APP_CORE_AFTER_A_PERSON_MS`). While the menu is up the device stays awake, past the button's minute (ADR 0053) if need
be. Closed after that minute, it left five seconds in which touch still worked, and only by accident: the sign that
touch works had to be taken off, and two redraws are five seconds apart. Whoever has just chosen a layout wants to look
at it and perhaps go back. So the ten seconds are a rule now, counted from when home is on the glass, and touch works
until the later of the two ends. **A screen that nobody closed leaves none**: home is drawn with the sign grey
already, in one redraw, and the sleep follows at once. A tap before the sleep, whatever was said by then, brings the
sign back.

**A tap counts for the screen that was on the glass under it.** A full refresh takes two seconds. What was touched
before the new screen has come, or while the panel was driven, was meant for a screen that is gone: it is dropped. With
two screens and a tap anywhere it hardly mattered; with a menu a second, impatient tap on the title would have closed
what the first had opened.

**The look is a table of small numbers, each stored under its own key** (`core/config/look.h`): `look_layout`,
`look_temp`, `look_pressure`, one byte each. So a choice that a later firmware adds leaves the others alone, and a
number that this firmware does not know, after a step back to an older image, is the default for that choice only.
The numbers never change their meaning, and 0 is the default.

**The core puts a choice in force, and stores it.** `screen_controller_input()` only says which it was. One that cannot
be stored is in force all the same, for whoever made it sees it on the glass; the log says that a restart will forget
it (`look chosen ... stored=io`). It goes through a deep sleep with the state (ADR 0051): the frame on the glass is
drawn in that look, whatever the flash says, and the next partial refresh is over it.

**The composition gives the core its storage on every board.** Until now `storage` and `sleep_room` came together or
not at all, and a board as sold, which never sleeps on a battery, gave neither. Its choices would have lasted until
the next restart. `sleep_room` alone now says whether the device may sleep and has a battery's settings.

**Units are the home screen's alone.** The view model converts where it writes the text (`core/ui/view_model.c`), and
nothing else does. What is compared, recorded, logged, shown on the diagnostics screen and published stays in Celsius
and hPa; Home Assistant converts by itself. So a unit costs no redraw and loses none: 0.2 C are the same redraw in
Fahrenheit.

| | Written | |
|---|---|---|
| °C, °F | 23.4, 74.1 | °F without the decimal from 100 on, or it would take a wider place |
| hPa, mmHg | 1013, 760 | |
| inHg, kPa | 29.92, 101.3 | the decimals that a barometer's unit needs to move at all |

**A layout has four kinds of widget**, where ADR 0056 had two: a headline and a cell of three sizes, each with
typefaces, marks and icons of its own in the theme (`theme_t::reading`). The numbers are 200, 88, 108 and 116 px high,
as large as "40000", "-40.0", "1100" and "29.92" allow in their columns.

### Not taken

- **A record of the whole look** with a version. It needs a conversion for each version, and an older firmware could
  read nothing of a newer one's.
- **The look from Home Assistant**, as the battery's settings are (ADR 0055). It is for whoever stands before the
  screen; an entity can come when it is missed.
- **The home screen redrawn behind the menu, or a preview.** The pictures of the layouts are the preview.
- **Diagnostics by a long press or a hidden corner.** The owner wants it in the menu, where it can be found.

## Consequences

- The diagnostics screen is two taps and two full refreshes away, some 4 s, where it was one. Any tap there goes home,
  not back to the menu. *Since 2026-12-29 the header's two buttons lead home and back to the menu, and no other tap anywhere.*
- On a battery the menu can be opened within the button's minute only, as touch works no longer (ADR 0053), or within
  the ten seconds after it was closed. While it is up the device is awake: a menu forgotten costs a minute of that, some
  2.5 C by an ESTIMATE, as much as twenty measurements of CO2.
- `PERSISTED_STATE_VERSION` is 8. The retained block has 5,032 of its 6,144 bytes taken, as built on a PC.
- Two number fonts more, 108 and 116 px, digits alone.
- **Tests**: `test_screen_look` asks the drawing for each option's place and taps its corners; `test_menu_header` holds
  all four pages to one header, in every language, and asks every column of it where it leads; `test_button` has the frame; `test_home_layouts` and
  `test_screen_home_layout` draw every layout in every unit at its widest; `test_look`, `test_screen_controller`,
  `test_app_core` for the rest, a choice through a sleep, one that cannot be stored, and who gets the ten seconds among it;
  `simulator_taps` and `simulator_battery` go through the menu from the command line. Twenty-five faults put in on
  purpose were each found by one of them.
