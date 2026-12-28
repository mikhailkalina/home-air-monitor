# 56. Themes and layouts are tables

Date: 2026-12-27

## Status

Accepted, phase 6 (`docs/phase-6-ui.md`, "A shape for it"). The first step of it: one theme and one layout, the
screen as it was, byte for byte on the host. Amended the same day: the redraws too follow the layout, at the end; and
by ADR 0058, which has three layouts, chosen in a menu, and four kinds of widget with typefaces of their own.

**Superseded in part by ADR 0060**, 2026-12-28: a theme and a layout are one table there, six of them, and `theme_t` is
gone. What holds of this one: the view model says what is said, the tables are const and a test draws every one of them,
the status of a reading cannot be turned off, and what is not shown asks for no redraw.

## Context

The owner wants themes that a designer replaces, and three layouts of the home screen, chosen on the device. The
screen was one function per part, with its inks in the view model, its typefaces and marks in `screen_home.c` and
its places in constants. Two trials on a copy of the tree said what that was worth. White on black took six
macros. Temperature as the headline took two lines, and left CO2's "Moderate" standing beside it, with no test
that minded.

## Decision

**Three things, each replaceable without the others.**

- **The view model says what is said**: for each reading its name, unit, text, status, mark and, where it has one,
  the word for how good the air is. No ink any more, and no word apart from its reading: `co2_level_text` of the
  whole screen is now `band` of CO2's own field.
- **A theme says how it looks**: `theme_t`, a const table of inks, typefaces and marks, each by its role. A
  number's ink is a table by `value_status_t`, so a theme cannot forget a status.
- **A layout says where it stands**: `home_layout_t`, a const table of widgets, each a reading, a kind and a
  rectangle, and of the rules between them. `screen_home.c` draws a kind; the bar is every layout's.

**A layout's places are pixels of a 960x540 frame**, as every vertical position already was. The columns came from
the framebuffer's width before, which made no other panel work: the rows did not follow.

**The status of a reading is drawn by the kind**, not asked for by the layout: neither table can turn it off.

**A test holds every combination** (`tests/unit/test_home_layouts.c`). It draws each layout in each theme with each
reading at its widest and in every state, and takes what it checks from the tables: the difference that a reading
makes lies within its place, and no two places meet. A theme or a layout added to its lists is held to the same.

**The other screens have no theme.** They are black on white, by `ui/ink.h`. The macros were the view model's, and
the grey of a one-bit buffer was written out four times.

### Not taken

- **Drawing by an interpreter**, a layout of texts, lines and boxes that a designer could change freely. The three
  layouts are the owner's decision, and what has to be shown in each state is not a designer's.
- **A theme as a set of functions.** Another kind of indicator, when one is wanted, is code once and every theme's
  afterwards.

## Consequences

- A new layout is a table and a line in a test. A new theme is a file, its fonts, and a line in a test.
- A widget cannot be smaller than its theme's typefaces make it: the test says so, and nothing at run time does.
- The two tables are chosen where the screen is drawn, `screen_controller_render()`, until there is a menu.
- `quantity_t` is not what a widget names: IAQ's place shows gas resistance in a build without BSEC, and that is the
  view model's to decide (`vm_field_t`).

## Amendment, 2026-12-27: what is not shown asks for no redraw

`update_policy.c` compared every quantity with the frame on the glass, whatever the screen showed. Gas resistance
warming up beside a valid IAQ was a redraw. It found its picture on the glass and flushed nothing, but the switched
rail had risen for it, 5 mC. With a layout that leaves out pressure every hPa of weather would have been another.

**`update_policy_evaluate()` is given the layout** and compares the quantities that it shows, each with the delta
its quantity has (`home_layout_quantities()`). One that either frame does not show is never off and has no status.

**A change of which quantities are shown is a change of status**: IAQ's place passing to gas resistance or back.
Both frames are asked by the same layout. A change of layout itself is a change of screen, drawn whatever the
readings say.

**Nothing is added to what outlives a sleep.** What the glass shows follows from the reading that was drawn and
the layout.

The deltas stay the policy's and are not a layout's: 50 ppm is what the owner wants to see moving, wherever CO2
stands. A style that shows more than its delta moves, humidity with a decimal, would need that decided again.
Gas resistance still has none, and a test asks one of everything else that a layout can show.
