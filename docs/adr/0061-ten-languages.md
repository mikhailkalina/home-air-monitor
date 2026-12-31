# 61. Ten languages in one image

Date: 2026-12-29

## Status

Accepted, phase 6, its sixth step (`docs/phase-6-ui.md`, "What the languages ask", which has the owner's choice of the
languages and of their order). Verified on the host, and on the board that day. The words are drafts, but for English and the
Russian ones for the air: a native speaker is to read each language before it ships. It changes what ADR 0057, 0058 and
0060 say of the languages to come, of the menu's lines and of the test that stretches texts, each noted there. The card's page
(ADR 0064) and the graph's month brought 56 words more, as many as there had been, and drafts like the rest.

## Context

The device is for people who speak Russian, Belarusian, Lithuanian and Polish, and for Europe's largest languages beside
them. ADR 0057 took the states off the screen as words, and ADR 0060 made every place as wide as the widest language
needs. What was left were words as literals in the view model and in three screens, fonts with English's characters alone,
and "." and "DD.MM" wherever a number or a date is written.

A language on this device is also a cost in flash, for each font is a bitmap, and a risk that nobody here can see: a word
missing in Lithuanian is found by whoever reads Lithuanian.

## Decision

**Ten languages, all in every image**: English, German, Spanish, French, Italian, Lithuanian, Polish, Belarusian, Russian
and Ukrainian. Together they cost 52 KB of the image, fonts nearly all of it, where 2.6 MB of its slot are free. So there is no
build for a region and no file to load.

**A language is a row of one table** (`core/ui/language.h`, `languages.c`): its own name, its decimal sign, how it writes
a date, and a word for each of an enum. A word stands alone, or with one number or date in the place of "{}". No sentence
is put together from pieces, for a plural and a gender would bend them differently in five of the ten. What is the same
everywhere is no word: "CO₂", "IAQ", "hPa", "KiB", the title.

**The table is what a person edits, and the fonts follow it.** `generate_fonts.py` reads `languages.c` itself, and gives
each font the characters of the words that are written in it, and no more. It refuses a language that lacks a word, and a
word that it has no font for. Until now the drafts stood in the generator, apart from what the screens said.

**The numbers and dates are the language's too**: a comma in all but English, and "28.12.", "28/12" or "12-28". The view
model writes them, as it converts the units. The units themselves are signs, but for "мм" and "кОм", as they are written
in Cyrillic.

**The comma of the large numbers stands a twenty-fourth of their size higher than Roboto draws it.** Where it belongs, its
tail came down to the edge of the card under it, 28 px below the number, and raised by 7 it is not seen to have moved.

**The languages have a page of their own**, `SCREEN_LANGUAGES`, which the menu's fifth line opens: two columns of five
buttons, English first and the others by the alphabet of their own names, each written in itself. A choice is in force at
once, by a partial refresh, as every choice of the menu (ADR 0058), and the title leads home, where it is seen, and not
back to the menu. The line has a globe and the language's own name, for whoever cannot read the word beside them.
*Since the same day every line of the menu begins with such a picture (ADR 0058), and the globe moved there with them; the lines
are tiles since 2026-12-31.
And since the same day the page is titled with the menu's word for it, which changes with the choice, and leads back to the
menu, and home by the house beside that: "home, where it is seen" was one level more than a tap on "back" says. It is the menu's second line since the layout,
the style and the units have a page too.*

**Which one is chosen is a number under a key of its own**, `look_language`, as ADR 0058 has it for the others. The number
is not the place on the page: 0 is English, a new language gets the next number and stands on the page where its name
does.

**English alone, whatever is chosen**: the log, the console, what goes to Home Assistant, and the diagnostics screen, but
for its title since the same day (ADR 0058). They are for whoever looks after the device, and a log in ten languages could
be searched in none.

**A test draws every table in every language**, with its own words, where ADR 0060 stretched English ones to widths that
the generator had measured. So a word that a reviewer makes longer fails if it does not fit its place, and a character that
no font has is found as the empty box that it would be on the glass.

### Not taken

- **A language each in a file on the card**, to be added without an update. A font would have to come with it, and be
  loaded into the scarce RAM; and a device whose card is out would lose its words.
- **The language by the first choice at the first start.** A device that was never asked speaks English, and the globe is
  two taps away.
- **Units by the language**: Fahrenheit is no part of English, and a choice should not change another.
- **A narrower date in German**, without its last dot, or a smaller type for it. With a PC on the cable and a date before
  the time it comes to 5 px from the USB's icon, where the others keep 14. The date is there for a moment after midnight,
  or when nothing has been read for a day. *Since 2026-12-30 it is there always, and "Pavetra" is not: German keeps 44 px
  with the seconds, 84 without (ADR 0023, amended).*
- **gettext or another tool's files.** Some forty words do not need it, and the core has neither files nor a heap.

## Consequences

- The update's and the empty cell's screens speak too. Their composition is what it was: icons in place of some of their
  words, as the owner has asked, are a step of their own.
- `PERSISTED_STATE_VERSION` is 13. A device that updates while it sleeps on a battery starts as from a power-on, once.
- Changing a word may need a run of `generate_fonts.py`. `test_home_layouts`, `test_menu_header`, `test_screen_menu`,
  `test_screen_look`, `test_screen_languages` and `test_screen_texts` say so when it was forgotten.
- A language more is a number and a name in `look.h/.c`, a row in `languages.c`, a place on the page, and a run of the
  generator. The page is full with ten: an eleventh takes a sixth row, for which there is room.
- **Tests**: `test_languages` holds the table to being whole; `test_home_layouts` takes three times as long, some 16 s.
  Eight golden frames are new: the home screen in three languages, an update and an empty cell in one each, the menu in
  Ukrainian, and the page in English and Ukrainian.
