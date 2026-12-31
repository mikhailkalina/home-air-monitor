# 60. Three styles and two layouts

Date: 2026-12-28

## Status

Accepted, phase 6 (`docs/phase-6-ui.md`, "In this order"). It changes what ADR 0056 says of themes, what 0057 says of
the bar's places and of the numbers' sizes, and what 0058 says of the layouts and of the menu, each noted there.

**Amended 2026-12-29**: every screen of the product is in Roboto ("One typeface" below), and the menu's small cards are outlines
alone ("The menu shows a style", below).

## Context

The home screen had one look and three layouts. The owner drew the screen anew with a designer's eye, on mocks at the
panel's size, and chose three looks out of them, each in the same layouts: **A**, a white card for each reading on a
grey ground; **B**, on white with thin lines; **C**, the large readings at the left and the others as a list at the
right. The layout "all five alike" goes. Two are left: **Air**, with CO2 and IAQ large, the two readings that have a
word, and **Climate**, with temperature and humidity.

ADR 0056 had two tables, a theme of inks, typefaces and marks by role, and a layout of places, and any theme was to go
with any layout. With the second look it did not hold:

- **A size belongs to a place, and a place to both.** In Air CO2 is written at 162, 150 and 150 px in A, B and C; its
  word stands beside the name, or at the other end of its line; the others stand under it or beside it. A theme's
  "headline" would have needed a place, a layout's place a size.
- **None of the three has a colour, a picture or an icon of its own.** What was a theme's alone was the same in all.

The languages come next. "Poor!" is 1.8 times as wide in German and "Fair" 2.6 times in Russian, so a screen that
fits English alone would be drawn a second time.

## Decision

**A style and a layout together are one table**: `home_layouts[STYLE_COUNT][LAYOUT_COUNT]`, six const tables
(`core/ui/home_layouts.c`). There is no `theme_t` any more, and no `style_t` in its place. Each widget is a reading, its
place, and its **form**: the name's, the number's and the word's typeface, icons and spot within the place. A table has
besides the lines between its readings, and whether they stand on cards. `screen_home.c` draws a form and knows no
style.

**What a layout shows is the layout's**, the same in the three styles, for a redraw's worth goes by it
(ADR 0056's amendment). Both show all five readings, and a test holds a style to that.

**How a number is written is the view model's, the same in every style**: decimals and units decide too whether the
cloud has its tick or its dots (ADR 0057, `view_model_same_numbers()`).

**Everything else is one for all**: the bar, 72 px high, and its icons, as high as each other; the greys, by name in
`ui/ink.h`; the icons, `home_icons`; and **the word stands beside its own reading**, on a black plate from "Poor" on and
with nothing around it before. In A a word has a face too, the only thing that says the same twice.

**In Climate, in A and B, a face stands for the word**, right after the name, and in a black disc from "Poor" on. Under
the number a word took the height that the number wanted, and beside the name it does not fit: "CO2 ppm", its clock and
"Schlecht!" need some 360 px of a column of 319. With the face the numbers of that row are 112 px in A and 118 in B
where they were 96, and as large as their columns let them be. It needs no language; what it costs is that "Good" and
"Fair" differ by a mouth. C has room for the word under the name, at the left of its number.

**One typeface, Roboto**, a variable one: 610 for names and words, 480 for units, 550 for numbers, narrower where
"40000" must stand beside something. "%" among the units is drawn at 700 and 15 % larger: at 480 its two rings were
hardly to be seen on the panel, the owner's finding. Near sizes of the mocks are one here. The menu is in it too, at
610, the owner's choice: it opens from the home screen. The diagnostics screen, the update's and the empty battery's kept DejaVu
Sans until 2026-12-29. On the first what a line is about is 520 and what is said of it 440, a difference that the grey alone, black
to the eye at that level, did not make; on the update's the percentage is the largest while it runs, at 56 px, and what went wrong
once it has stopped. DejaVu Sans is left to the slideshow, the benches and the test card.

**A place is as wide as the widest of nine languages needs, and has one size for all of them.** Words are not cut to
fit: the size gives way, once. `font_gen` measures the drafts of `docs/phase-6-ui.md` in the fonts that are used and
writes the widest name, unit and word in each (`tests/support/nine_languages.generated.h`); the tests stretch each
reading to them. The glyphs in the image are English's until the languages come. *Since ADR 0061 the tests draw the ten
languages themselves, and that header is gone.*

**Air on cards is the default**, the owner's choice after trying them on the panel. Air has the number of "CO2 large",
0; Climate keeps its 1. CO2 is the first of the large ones still, so a device that had it large has it so after the
update. 2, "all five alike", is a number this firmware does not know, and such a one is the default: Air again.
`look_style` is a key of its own; the units are read as they were.

**The menu shows a style as the chosen layout in it**, drawn small from the same table, beside its letter: the cards where they
are, or the lines and a stroke for each number between them. Cards had a stroke in each too, and a list one for each name; on 66
px by 40 those ran together with what was beside them. So there is no second copy of the
geometry, and the pictures follow the layout that is chosen above them. *Since 2026-12-31 there are six pictures, larger, one for each
style in each layout, and a tap on one chooses both (ADR 0058, amended). They are drawn from the same tables, by
`core/ui/home_picture.c`.*

### Not taken

- **A theme and a layout as two tables**, as before, with sizes for each pair. The pairs are what differs; the rest
  would be a struct with one value.
- **The mocks' code.** It draws each screen by calls with numbers in them, which no test can ask for a place.
- **The menu's pictures as bitmaps**, nine of them. Each change of a table would leave one behind.
- **A third layout, with CO2 alone large**, which the mocks had and this branch had built. Four readings in one row want
  866 px at the 32 px that the other layouts have for names, of the 794 there are, and abbreviations save 25 of them;
  so its names were 26 px high. The owner let it go, 2026-12-28.
- **"Mauvais !" with its space**, as France writes it: that word alone set the size of every word in Air. No word has a
  space before its mark now, the owner's choice.
- **Smaller type for a longer language.** The size would jump with the language, and nine times six screens would have
  to be looked at.
- **The battery's bars or the cards' ground by a pattern of dots**: fine patterns kept residue on this panel longest
  (`docs/hardware/board_log.md`).

## Consequences

- **A new style is three tables** and a letter; what it needs that no form has is code once. A designer who wants a dark
  screen, a picture or other inks finds no place for them yet: a style with one brings it.
- **Climate and the units stay chosen over the update**, and every other device comes to Air. `PERSISTED_STATE_VERSION`
  is 11: the look is a byte longer, and the first wake after the update starts as from a power-on.
- **A redraw costs the core more in A**: two fills of nearly the whole frame. `gfx_hline()` fills whole bytes for it,
  the same pixels as before.
- **The redraws and reports are as many as they were**, 134 and 76 a day over the owner's 32 recorded days: what is
  compared did not change.
- **Roboto's fonts take 88 KB** of the image, most of it digits, and the nine alphabets will add some 50 by an
  ESTIMATE.
- **The greys are chosen by what the panel showed** (ADR 0013, amended): the mocks' 2, 3, 4, 7 and 12 were as light as
  meant by a table of the old full refresh, and under the present one the first three cannot be told from black. 8, 9,
  10, 11 and 13 came nearest to what was meant. On the panel the units, at 9, and the lines, at 11, were fainter than
  that: what is thin looks lighter than a patch of the same grey. They are 8 and 10 now. The menu and the diagnostics
  screen keep their 4, which looks black. A grey ground is also where residue would show.
- **Licence**: Roboto is under the SIL Open Font License 1.1, its source and text in `third_party/`.
- **Tests**: `test_home_layouts` draws every table with each reading in every state and unit, at its widest number and
  in the widest of nine languages, and holds it to its place, its parts apart from each other and from the lines;
  `test_screen_home_layout` the bar; `test_screen_look` every option's picture and touch from the one table;
  `test_look` the defaults and the old keys. `test_home_layouts` also holds A's cards to even gaps, 16 px around them
  and 12 between, and what each says to one distance from its edges. The golden frames are a chosen set, not all combinations:
  the six on an ordinary day, each style in bad air and in trouble, the bar's states, the units and the menu.
