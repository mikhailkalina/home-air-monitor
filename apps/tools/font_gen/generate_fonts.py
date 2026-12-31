#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Regenerates core/ui/fonts/font_*.generated.c from the vendored typefaces, DejaVu Sans and
# Roboto. Not part of the CMake build: run it by hand after changing a typeface, the sizes, or
# what the screens say, core/ui/languages.c above all, and commit the result.
#
# Requires Pillow: pip install pillow
#
# Usage:
#   python apps/tools/font_gen/generate_fonts.py
#
# The typefaces and their licenses live in third_party/fonts/. A character that a font is
# not given here is an empty box on the screen (core/ui/gfx.c).

import datetime
import math
import pathlib
import re
import shutil
import subprocess
from typing import NamedTuple, Optional

from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageOps

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT_DIR = ROOT / "core" / "ui" / "fonts"
LANGUAGE_H = ROOT / "core" / "ui" / "language.h"
LANGUAGES_C = ROOT / "core" / "ui" / "languages.c"


class Typeface(NamedTuple):
    name: str
    directory: str  # of third_party/fonts/
    file: str
    license: str
    spdx: str
    copyright: Optional[str]  # to be repeated in what is drawn from it
    header: str


DEJAVU = Typeface("DejaVu Sans", "dejavu-sans", "DejaVuSans.ttf", "Bitstream Vera license",
                  "Apache-2.0", None, "ui/fonts/font_dejavu_sans.h")
ROBOTO = Typeface("Roboto", "roboto", "Roboto.ttf", "SIL Open Font License 1.1",
                  "Apache-2.0 AND OFL-1.1", "Copyright 2011 The Roboto Project Authors",
                  "ui/fonts/font_roboto.h")


class Font(NamedTuple):
    name: str
    face: Typeface
    size: int
    characters: list
    weight: Optional[int] = None  # of a variable typeface
    width: int = 100
    tracking: int = 0  # added to every advance
    pitch: Optional[int] = None  # every advance, each character in its middle
    larger: dict = {}  # by character, where one is drawn otherwise: its size and weight
    raised: dict = {}  # by character: how many pixels above its place
    even: dict = {}  # by character, to be its own mirror image: what of the two is kept, `min` what
    # both have, `max` what either has


# --- what the screens say, in every language ---------------------------------------


class Language(NamedTuple):
    name: str
    decimal_sign: str
    date: str
    words: dict  # by word_t's names without their WORD_


def read_languages():
    """core/ui/languages.c, whose tables are plain enough to be read without a compiler."""
    source = LANGUAGES_C.read_text(encoding="utf-8")
    listed = re.findall(r"^    WORD_(\w+)", LANGUAGE_H.read_text(encoding="utf-8"), re.M)
    listed.remove("COUNT")
    languages = []
    for table in re.split(r"^    \[LANGUAGE_\w+\] = \{$", source, flags=re.M)[1:]:
        words = dict(re.findall(r'\[WORD_(\w+)\] = "([^"\\]*)",', table))
        name = re.search(r'\.name = "([^"\\]*)",', table).group(1)
        assert list(words) == listed, f"{name}'s words are not word_t's"
        languages.append(Language(name, re.search(r"\.decimal_sign = '(.)',", table).group(1),
                                  re.search(r'\.date = "([^"\\]*)",', table).group(1), words))
    assert languages, f"no language found in {LANGUAGES_C}"
    return languages


LANGUAGES = read_languages()

# Which fonts a word is written in, by word_t's names. The home screen's, in all of its text
# fonts, and in all of its units':
HOME_WORDS = ("EXCELLENT", "GOOD", "FAIR", "POOR", "VERY_POOR", "TEMPERATURE_SHORT",
              "HUMIDITY_SHORT", "PRESSURE_SHORT", "GAS", "TEMPERATURE", "HUMIDITY")
UNIT_WORDS = ("KILOOHM", "MEGAOHM", "MMHG")
# What there may be to say of the recordings' card (core/ui/card_view.c): what goes on with it, what
# that means, and the units of its room.
CARD_WORDS = ("CARD_SEARCHING", "CARD_LENT", "CARD_EJECTED", "CARD_LOST", "CARD_UNREADABLE",
              "CARD_ABSENT", "CARD_FULL", "CARD_FAILED", "CARD_LOW", "CARD_RECORDING", "CARD_READY")
OUTCOME_WORDS = ("RECORDING_UNAVAILABLE", "RECORDING_STOPPED", "RECORDING_PAUSED", "WAITING_FOR_DATA",
                 "CARD_DISCONNECTED", "COUNTING_SPACE")
SIZE_WORDS = ("GB", "MB")
# The menu's and its pages': names and buttons, which have HOME_WORDS and UNIT_WORDS too; those of them
# that are a title, in a larger font as well; those that a header has, whose title may be in any of three
# sizes; those of the periods, for which there may be room only in a smaller font; and what is said of a
# page under its name. The update's and the empty cell's screens: what is as large as a title, how much is written,
# which is the largest line there and a small one once the update has failed, and their small lines.
# The card's page: the largest of its lines, and when the card was looked at; and what stands under the
# code for a phone's camera.
PERIOD_WORDS = ("HOUR", "8_HOURS", "DAY", "WEEK", "MONTH")
LAYOUT_WORDS = ("AIR", "CLIMATE")
MENU_WORDS = ("MENU", "SCREEN", "PRESSURE", "LANGUAGE", "FIRMWARE", "DIAGNOSTICS", *LAYOUT_WORDS,
              "SENSORS", *PERIOD_WORDS, "CARD", "USED_SPACE", "TOTAL_SPACE", "CHECK_AGAIN", "EJECT_CARD",
              "USE_CARD", "CANCEL", "EJECT", "RECORDING_WILL_STOP", "GRAPHS_STAY", "NETWORK",
              "SET_UP_FROM_A_PHONE", "JOIN_THE_DEVICE", "PAGE_OPENS", "TYPE_IN_BROWSER", "INSTALL")
HEADER_WORDS = ("MENU", "SCREEN", "LANGUAGE", "DIAGNOSTICS", "SENSORS", "TEMPERATURE", "HUMIDITY",
                "PRESSURE", "CARD", "EJECTION", "NETWORK", "SETUP_FROM_A_PHONE", "FIRMWARE")
TITLE_WORDS = (*HEADER_WORDS, "NOT_SET_UP", "NOT_KNOWN_YET", *CARD_WORDS)
VALUE_WORDS = ("NO_ERRORS", "ERRORS", "NO_DATA", *CARD_WORDS, *OUTCOME_WORDS, *SIZE_WORDS, "USB_DISK",
               "FREE", "ADVICE_SEARCHING", "ADVICE_UNAVAILABLE", "ADVICE_LENT",
               "ADVICE_EJECTED", "ADVICE_LOST", "ADVICE_UNREADABLE", "ADVICE_ABSENT", "ADVICE_FULL",
               "ADVICE_FAILED", "ADVICE_LOW", "ADVICE_RECORDING", "ADVICE_READY", "EJECT_FAILED",
               "GRAPHS_IN_MEMORY", "BROKER", "NOT_SET_UP", "CONNECTED", "CONNECTING",
               "NETWORK_NOT_FOUND", "PASSWORD_REFUSED", "NO_CONNECTION", "FOR_EACH_REPORT",
               "WAITING_FOR_WIFI", "REPORT_DELIVERED", "REPORT_NOT_DELIVERED", "SET_FROM_A_PHONE",
               "MEANWHILE_NO_WIFI", "PASSWORD", "INSTALLED_VERSION", "NEW_VERSION",
               "VERSION_AVAILABLE", "UPDATE_TAKES", "UPDATE_KEEPS", "VERSIONS_COME")
NOTICE_WORDS = ("FIRMWARE_UPDATE", "UPDATE_FAILED", "IMAGE_REJECTED", "BATTERY_EMPTY",
                "CARD_EJECTING", "EJECTION", "SETUP_FROM_A_PHONE", "SETUP_OPENING", "SETUP_FAILED",
                "SETTINGS_KEPT", "NO_NEW_VERSION")
HEADLINE_WORDS = ("NOT_KNOWN_YET", "DO_NOT_REMOVE", "SPACE_UNKNOWN", "EJECT_QUESTION")
CHECKED_WORDS = ("CHECKED_AT", "CHECKED_ON", "OR_WITH_CAMERA")
WRITTEN_WORDS = ("WRITTEN", "FETCHED")
SMALL_WORDS = ("CHECKING_IMAGE", "FETCHING_FIRMWARE", "WRITING_FIRMWARE", "VERIFYING_IMAGE",
               "PREPARING_RESTART", "KEEP_POWER_ON", "RESTARTING", "TAP_TO_RETURN", "CONNECT_USB",
               "NO_MEASUREMENTS_SINCE")
# What the phone shows in a font of its own.
FORM_WORDS = tuple(word for word in LANGUAGES[0].words if word.startswith(("FORM_", "FAULT_")))
assert (sorted(HOME_WORDS + UNIT_WORDS + MENU_WORDS + VALUE_WORDS + NOTICE_WORDS + HEADLINE_WORDS
               + CHECKED_WORDS + WRITTEN_WORDS + SMALL_WORDS + FORM_WORDS)
        == sorted(LANGUAGES[0].words)), "each word is in one of the groups, and only one"

# What is the same in every language (core/ui/view_model.c, core/ui/screen_look.c).
SIGNS = ("CO₂", "IAQ")
STYLES = ("A", "B", "C")
MENU_UNIT_SIGNS = ("°C", "°F", "hPa", "inHg", "kPa")
UNIT_SIGNS = (*MENU_UNIT_SIGNS, "%", "ppm")
CARD_TYPES = ("SDSC", "SDHC", "SDXC")
BETWEEN = " \u00b7 "  # two things said in one line of the card


def said(words):
    return [language.words[word] for language in LANGUAGES for word in words]


# --- the fonts ---------------------------------------------------------------------


def characters_of(*texts):
    return sorted(set("".join(texts)))


ASCII = [chr(c) for c in range(0x20, 0x7F)]
# Degrees, the subscript of CO2, ohms.
SCREENS = ASCII + ["\u00b0", "\u2082", "\u03a9"]
# Whatever core/ui/view_model.c makes of a number: "?" for one that is none, "+++" for one
# out of all range.
NUMBERS = list("0123456789-.+?")
HOME_NUMBERS = characters_of(*NUMBERS, *(language.decimal_sign for language in LANGUAGES))
HOME_TEXTS = characters_of(*SIGNS, *said(HOME_WORDS))
HOME_UNITS = characters_of(*UNIT_SIGNS, *said(UNIT_WORDS))
LANGUAGE_NAMES = [language.name for language in LANGUAGES]
# What is read has the name that the home screen gives it. The names of the network and of the broker
# are whatever somebody has given, with what is typed on a phone.
HEADERS = characters_of(*SIGNS, *said(HEADER_WORDS))
TITLES = characters_of(*ASCII, *HEADERS, *said(TITLE_WORDS + NOTICE_WORDS))
# All of ASCII for the firmware's version, which is whatever git makes of a tag, for the names of the
# diagnostics' lines, and for the dates and numbers of the update's and the empty cell's screens.
# A dash where the menu has nothing to say yet.
VALUES = characters_of(*ASCII, *said(VALUE_WORDS + WRITTEN_WORDS + SMALL_WORDS + LAYOUT_WORDS
                                     + PERIOD_WORDS), *LANGUAGE_NAMES, BETWEEN, "\u2013")
# A date's letters stand for its digits.
DATES = characters_of("0123456789", *(re.sub("[DM]", "", language.date) for language in LANGUAGES))
TIMES = characters_of(*DATES, ":- ")
# With the number of a page, "1 / 2", and an address.
MENU_TEXTS = characters_of(*said([*MENU_WORDS, "MMHG", *SIZE_WORDS]), *HEADERS, *STYLES,
                           *MENU_UNIT_SIGNS, *LANGUAGE_NAMES, *CARD_TYPES, BETWEEN, *HOME_NUMBERS,
                           " /:<")
# With its percentage in the place of "{}"; and the three numbers over a graph
# (core/ui/screen_history.c), a dash for each that there is none of.
WRITTEN = characters_of(*HOME_NUMBERS, "\u2013",
                        *(text.replace("{}", "") for text in said(WRITTEN_WORDS)))
# What stands at a graph's axes, and from when to when it is; and when the card was looked at.
AXES = characters_of(*HOME_NUMBERS, *DATES, ":", *said(CHECKED_WORDS))
HEADLINES = characters_of(*said(HEADLINE_WORDS + OUTCOME_WORDS + SIZE_WORDS))


def text(size, also=()):  # names and words
    return Font(f"font_roboto_text_{size}", ROBOTO, size, characters_of(*HOME_TEXTS, *also),
                weight=610,
                tracking=-1 if size > 40 else 0)


def unit(size, also=()):  # the percent's two rings are lost on the panel at the others' size and weight
    return Font(f"font_roboto_unit_{size}", ROBOTO, size, characters_of(*HOME_UNITS, *also), weight=480,
                larger={"%": (round(1.15 * size), 700)})


def raised_comma(size):  # a card's largest number stands 28 px above its edge, a comma's tail as low
    return {",": round(size / 24)}


def digits(size, tracking, even={}, also=()):
    return Font(f"font_roboto_digits_{size}", ROBOTO, size, characters_of(*HOME_NUMBERS, *also),
                weight=550, tracking=tracking, raised=raised_comma(size), even=even)


FONTS = (
    # No screen of the product's: 16 for the slideshow's caption, 88 for the power probe's counter, the
    # others for the bench's texts, 16 and 32 for the test card too.
    Font("font_dejavu_sans_16", DEJAVU, 16, ASCII),
    Font("font_dejavu_sans_32", DEJAVU, 32, SCREENS),
    Font("font_dejavu_sans_40", DEJAVU, 40, SCREENS),
    Font("font_dejavu_sans_48", DEJAVU, 48, SCREENS),
    Font("font_dejavu_sans_digits_88", DEJAVU, 88, NUMBERS),
    # The home screen's (core/ui/home_layouts.c), the menu's in 32, and in 40 its pages' titles and what
    # the update's and the empty cell's screens say as large; in 36 a title that has less room.
    *(text(size, {32: MENU_TEXTS, 36: HEADERS, 40: TITLES}.get(size, ()))
      for size in (30, 32, 36, 38, 40, 42)),
    # What is said under a name or a title; the diagnostics' names, and lighter their values;
    # the line of an update that says how much is written.
    Font("font_roboto_value_30", ROBOTO, 30, VALUES, weight=520),
    Font("font_roboto_diag_30", ROBOTO, 30, ASCII, weight=440),
    Font("font_roboto_written_56", ROBOTO, 56, WRITTEN, weight=610),
    # The card's page: what stands in the place of its number, that number's unit, and what is asked.
    Font("font_roboto_text_48", ROBOTO, 48, HEADLINES, weight=610),
    # In 28 a graph's axes and times too, and when the card was looked at.
    *(unit(size, {28: AXES}.get(size, ())) for size in (28, 30, 33, 35, 37, 39)),
    # In these two the walls of the nought were a pixel apart in thickness: they are over THICK, and seen
    # all the same, two straight strokes side by side.
    # The first is the card's room too, of which there may be less than one: "< 1".
    digits(108, -2, even={"0": min}, also="< "),
    digits(112, -2, even={"0": max}),
    digits(118, -2),
    digits(150, -2),
    digits(162, -3),
    digits(172, -3),
    # Condensed, for the list.
    Font("font_roboto_narrow_82", ROBOTO, 82, HOME_NUMBERS, weight=535, width=90, tracking=-1,
         raised=raised_comma(82)),
    # Its bar's: the time, its seconds, and the percentage in the battery, whose digits stand in cells
    # as wide as a quarter of its charge and leave two pixels free at either side: the end of the
    # charge passes between them.
    Font("font_roboto_time_40", ROBOTO, 40, TIMES, weight=530),
    Font("font_roboto_seconds_28", ROBOTO, 28, characters_of("0123456789:-"), weight=560),
    Font("font_roboto_percent_28", ROBOTO, 28, characters_of("0123456789"), weight=740,
         width=80, pitch=18),
)


def opened(font):
    path = ROOT / "third_party" / "fonts" / font.face.directory / font.face.file
    face = ImageFont.truetype(str(path), font.size)
    if font.weight is not None:
        face.set_variation_by_axes([font.weight, font.width])
    return face


# --- one bit a pixel ------------------------------------------------------------------
#
# An upright 5.4 pixels wide covers five or six of them by half, as it happens to fall between
# them, and so "t" and "r" would stand thicker than "P" and "a" beside them. So a glyph is moved by
# the least part of a pixel that gives its uprights the width that the font's have, and where two
# of its own lie so that no shift serves both, one is given it.


class Span(NamedTuple):  # of ink in a row, its ends to a part of a pixel
    start: float
    end: float

    @property
    def width(self):
        return self.end - self.start


def spans_of(row):
    """Of a row of an anti-aliased glyph: from half a pixel's cover to half a pixel's."""
    cover = [0, *(v / 255 for v in row), 0]
    spans = []
    x = 1
    while x < len(cover):
        if cover[x] < 0.5:
            x += 1
            continue
        first = x
        while cover[x] >= 0.5:
            x += 1
        whole = max(cover[first:x])  # less than one where a bar covers a part of the row
        start = first - (cover[first] + cover[first - 1]) / whole
        end = x - 2 + (cover[x - 1] + cover[x]) / whole
        # Unmoved, they are the pixels covered by half and no others.
        spans.append(Span(max(start, first - 1.49), min(end, x - 0.51)))
    return spans


def nearest(edge):  # the pixel whose half is reached is in
    return math.ceil(edge - 0.5)


UPRIGHT_ROWS = 5  # as many rows, at the least, as go straight down
THICK = 8  # pixels: from there on nobody sees one more or less


def uprights_of(rows, stroke):
    """The spans about a stroke wide that stand under one like them, for UPRIGHT_ROWS on end."""
    uprights = []
    chains = []  # that reach the row above
    for spans in rows:
        longer = []
        for span in spans:
            if abs(span.width - stroke) > 1:
                continue
            chain = next((c for c in chains if alike(c[-1].start, span.start)
                          and alike(c[-1].end, span.end)), [])
            chain.append(span)
            longer.append(chain)
            if len(chain) == UPRIGHT_ROWS:
                uprights.append(chain)
        chains = longer
    return [span for chain in uprights for span in chain]


SAME = 0.05  # of a pixel, between two edges that are one


def alike(one, other):
    return abs(one - other) < SAME


def in_pixels(rows, stroke):
    """The spans of `rows` as whole pixels, start and end, every upright of one width."""
    uprights = uprights_of(rows, stroke) if stroke < THICK else []
    wanted = round(stroke)

    def moved(span, shift):
        return nearest(span.start + shift), nearest(span.end + shift)

    def uneven(shift):  # and of two shifts that do as well, the shorter
        ends = [moved(span, shift) for span in uprights]
        return sum(end - start != wanted for start, end in ends), abs(shift)

    shift = min((eighths / 8 for eighths in range(-4, 5)), key=uneven)

    pixels = {}  # of each upright
    for span in set(uprights):
        start, end = moved(span, shift)
        # The side that more rows share is the letter's outline, and stays.
        starts = sum(alike(s.start, span.start) for spans in rows for s in spans)
        ends = sum(alike(s.end, span.end) for spans in rows for s in spans)
        pixels[span] = (start, start + wanted) if starts >= ends else (end - wanted, end)

    def drawn(span):
        if span in pixels:
            return pixels[span]
        # What goes over an upright, an arch or a bar, has its pixels too.
        over = [pixels[u] for u in pixels
                if span.start < u.start + SAME and u.end < span.end + SAME]
        starts, ends = zip(moved(span, shift), *over)
        return min(starts), max(ends)

    return [[drawn(span) for span in spans] for spans in rows]


def grey_rows(face, size, ch):
    """A character's rows, anti-aliased, and where their first pixel is from the pen."""
    # The canvas and the pen scale with the size, so no glyph is clipped by the canvas itself --
    # every glyph of either typeface stays within one em of its pen in every direction. The pen is
    # a whole pixel, so the raster does not depend on where on the canvas it lands.
    pen = 2 * size
    img = Image.new("L", (4 * size, 4 * size), 0)
    draw = ImageDraw.Draw(img)
    draw.text((pen, pen), ch, font=face, fill=255, anchor="ls")
    advance = round(draw.textlength(ch, font=face))
    bbox = img.getbbox()
    if bbox is None:
        return [], 0, 0, advance
    x0, y0, x1, y1 = bbox
    data = img.crop(bbox).tobytes()
    rows = [data[i:i + x1 - x0] for i in range(0, len(data), x1 - x0)]
    return rows, x0 - pen, y0 - pen, advance


def stroke_of(face, size):  # an "I"'s is in either typeface
    rows, *_ = grey_rows(face, size, "I")
    return sum(rows[len(rows) // 2]) / 255


def packed(rows, x_offset, y_offset, advance):
    """What `rows` of (start, end) in pixels hold, cut to their ink."""
    inked = [y for y, spans in enumerate(rows) if spans]
    if not inked:  # a space: it only moves the pen
        return {"width": 0, "height": 0, "x_offset": 0, "y_offset": 0, "advance": advance,
                "rows": []}
    rows = rows[inked[0]:inked[-1] + 1]
    left = min(start for spans in rows for start, _ in spans)
    width = max(end for spans in rows for _, end in spans) - left
    bits = []
    for spans in rows:
        row = bytearray((width + 7) // 8)
        for start, end in spans:
            for x in range(start - left, end - left):
                row[x // 8] |= 0x80 >> (x % 8)
        bits.append(bytes(row))
    return {"width": width, "height": len(rows), "x_offset": x_offset + left,
            "y_offset": y_offset + inked[0], "advance": advance, "rows": bits}


def rasterize_glyph(face, size, ch):
    grey, x_offset, y_offset, advance = grey_rows(face, size, ch)
    rows = in_pixels([spans_of(row) for row in grey], stroke_of(face, size))
    return packed(rows, x_offset, y_offset, advance)


def with_its_mirror_image(g, kept):
    """A glyph and the same turned over, `kept` of the two."""
    width = g["width"]

    def ink(row, x):
        return bool(row[x // 8] & (0x80 >> (x % 8)))

    rows = []
    for row in g["rows"]:
        even = bytearray(len(row))
        for x in range(width):
            if kept(ink(row, x), ink(row, width - 1 - x)):
                even[x // 8] |= 0x80 >> (x % 8)
        rows.append(bytes(even))
    return {**g, "rows": rows}


# --- the points -----------------------------------------------------------------------


def with_even_points(g):
    """A point's or a colon's glyph, each of its points an oval as wide and high as it was. Where one
    falls between the pixels it had a corner more on one side than on the other."""
    ys = [y for y, row in enumerate(g["rows"]) if any(row)]
    tops = [y for y in ys if y - 1 not in ys]
    rows = list(g["rows"])
    for top in tops:
        height = next(y for y in range(top, len(rows) + 1) if y not in ys) - top
        rows[top:top + height] = oval(g["width"], height)
    return {**g, "rows": rows}


def oval(width, height):
    """What touches the four sides of width x height: the pixels whose middles are within. Three
    pixels are too few for that, without its corners it is a cross: all of the box then."""
    full = min(width, height) < 4
    rows = []
    for y in range(height):
        row = bytearray((width + 7) // 8)
        for x in range(width):
            within = ((2 * x + 1 - width) / width) ** 2 + ((2 * y + 1 - height) / height) ** 2 <= 1
            if full or within:
                row[x // 8] |= 0x80 >> (x % 8)
        rows.append(bytes(row))
    return rows


# --- the rings ------------------------------------------------------------------------
#
# The degree's one and the percent's two are a few pixels wide, and each falls between them in a way
# of its own: they came out crooked, and the percent's each differently. So a ring is drawn large and
# brought down about its own middle, the same from every side, and the percent has one set down twice.
# DejaVu's percent, which only the bench could show, is left as it falls.

FINE = 16  # pixels of the large drawing in one of the glyph's


def rasterize_degree(face, size):
    """Of the face opened at `size` times FINE."""
    sheet, advance = drawn_large(face, size, "\u00b0")
    glyph = Image.new("1", (4 * size, 4 * size), 0)
    set_down(glyph, even_ring(sheet), sheet)
    return packed(rows_of(glyph), -2 * size, -2 * size, advance)


def rasterize_percent(face, size):
    """Of the face opened at `size` times FINE."""
    sheet, advance = drawn_large(face, size, "%")
    left, top, right, bottom = sheet.getbbox()
    upper = part_at(sheet, (left, sheet.crop((left, top, left + 1, bottom)).getbbox()[1] + top))
    lower = part_at(sheet, (right - 1, sheet.crop((right - 1, top, right, bottom)).getbbox()[1]
                            + top))
    slash = ImageChops.subtract(ImageChops.subtract(sheet, upper), lower)

    glyph = slash.resize((4 * size, 4 * size), Image.BOX).point(lambda v: v >= 128, "1")
    ring = even_ring(upper)
    set_down(glyph, ring, upper)
    set_down(glyph, ring, lower)
    return packed(rows_of(glyph), -2 * size, -2 * size, advance)


def drawn_large(face, size, ch):
    """A sheet of 4 x `size` of the glyph's pixels, FINE times as large, the pen in its middle."""
    pen = 2 * size * FINE
    sheet = Image.new("L", (2 * pen, 2 * pen), 0)
    draw = ImageDraw.Draw(sheet)
    draw.text((pen, pen), ch, font=face, fill=255, anchor="ls")
    return (sheet.point(lambda v: 255 if v >= 128 else 0),
            round(draw.textlength(ch, font=face) / FINE))


def set_down(glyph, ring, sheet):
    """`ring` on `glyph`, about the middle of what `sheet` has of it."""
    left, top, right, bottom = sheet.getbbox()
    glyph.paste(1, (nearest((left + right) / 2 / FINE - ring.width / 2),
                    nearest((top + bottom) / 2 / FINE - ring.height / 2)), ring)


def rows_of(glyph):
    return [[(x, x + 1) for x in range(glyph.width) if glyph.getpixel((x, y))]
            for y in range(glyph.height)]


def part_at(sheet, point):
    """What hangs together with the ink at `point`, alone on a sheet of its size."""
    marked = sheet.copy()
    ImageDraw.floodfill(marked, point, 128)
    return marked.point(lambda v: 255 if v == 128 else 0)


def even_ring(sheet):
    """The ring of the large drawing in whole pixels of the glyph's, its own mirror image both
    ways, and where it is as good as round, a circle: Roboto's degree is an eighth of a pixel
    higher than wide."""
    box = left, top, right, bottom = sheet.getbbox()
    width, height = (right - left) / FINE, (bottom - top) / FINE
    circle = abs(width - height) < 0.2
    if circle:
        width = height = (width + height) / 2
    ring = sheet.resize((round(width), round(height)), Image.BOX, box)
    ring = ImageChops.add(ring, ImageOps.mirror(ring), scale=2)
    ring = ImageChops.add(ring, ImageOps.flip(ring), scale=2)
    if circle:
        ring = ImageChops.add(ring, ring.transpose(Image.Transpose.TRANSPOSE), scale=2)
    return ring.point(lambda v: v >= 128, "1")


# Runs of neighbouring codepoints: (first, count), rising.
def ranges_of(codepoints):
    ranges = []
    for c in codepoints:
        if ranges and c == ranges[-1][0] + ranges[-1][1]:
            ranges[-1][1] += 1
        else:
            ranges.append([c, 1])
    return ranges


def glyphs_of(font):
    """Its characters by codepoint, drawn and spaced as `font` says."""
    glyphs = []
    for character in sorted(font.characters):
        size, weight = font.larger.get(character, (font.size, font.weight))
        drawn = font._replace(size=size, weight=weight)
        large = drawn._replace(size=size * FINE)
        if character == "\u00b0":
            g = rasterize_degree(opened(large), size)
        elif character == "%" and font.face is ROBOTO:
            g = rasterize_percent(opened(large), size)
        else:
            g = rasterize_glyph(opened(drawn), size, character)
        if character in ".:" and font.face is ROBOTO:
            g = with_even_points(g)
        if character in font.even:
            g = with_its_mirror_image(g, font.even[character])
        g["advance"] += font.tracking
        g["y_offset"] -= font.raised.get(character, 0)
        if font.pitch is not None:
            g["advance"] = font.pitch
            g["x_offset"] = (font.pitch - g["width"]) // 2
        glyphs.append((ord(character), g))
    return glyphs


def cap_height_of(font):
    return rasterize_glyph(opened(font), font.size, "H")["height"]


def emit_font(font):
    name = font.name
    ascent, descent = opened(font).getmetrics()

    glyphs = []
    bitmap = bytearray()
    for codepoint, g in glyphs_of(font):
        # font_glyph_t's and font_range_t's field types (core/ui/fonts/font.h).
        assert codepoint <= 0xFFFF
        assert 0 <= g["width"] <= 255 and 0 <= g["height"] <= 255
        assert -128 <= g["x_offset"] <= 127, (font.size, chr(codepoint))
        assert 0 <= g["advance"] <= 255

        glyphs.append((codepoint, g, len(bitmap)))
        for row in g["rows"]:
            bitmap.extend(row)

    assert len(bitmap) <= 0xFFFFFFFF, "bitmap_offset no longer fits uint32_t"

    how = f"{font.size}px"
    if font.weight is not None:
        how += f", weight {font.weight}"
        how += f", width {font.width} %" if font.width != 100 else ""

    lines = []
    lines.append(f"// SPDX-License-Identifier: {font.face.spdx}")
    if font.face.copyright:
        lines.append(f"// {font.face.copyright}")
    lines.append("//")
    lines.append(f"// GENERATED FILE - do not edit by hand.")
    lines.append(f"// Produced by apps/tools/font_gen/generate_fonts.py on "
                 f"{datetime.date.today().isoformat()}")
    lines.append(f"// from third_party/fonts/{font.face.directory}/{font.face.file} "
                 f"({font.face.license};")
    lines.append(f"// see the LICENSE beside it), rasterized at {how}.")
    lines.append("// Re-run the generator and commit the result to change it.")
    lines.append("")
    # Paths are relative to the core/ include root (see cmake/sources_core.cmake),
    # matching the convention every other core/ source file uses.
    lines.append('#include "ui/fonts/font.h"')
    lines.append(f'#include "{font.face.header}"')
    lines.append("")

    if bitmap:
        lines.append(f"static const uint8_t k_bitmap_data[{len(bitmap)}] = {{")
        for i in range(0, len(bitmap), 16):
            chunk = ", ".join(f"0x{b:02x}" for b in bitmap[i:i + 16])
            lines.append(f"    {chunk},")
        lines.append("};")
    else:
        lines.append("static const uint8_t k_bitmap_data[1] = {0};  // unused; avoids a zero-length array")
    lines.append("")

    lines.append(f"static const font_glyph_t k_glyphs[{len(glyphs)}] = {{")
    for codepoint, g, offset in glyphs:
        comment = f" '{chr(codepoint)}'" if codepoint < 0x7F else ""
        lines.append(
            f"    {{.width = {g['width']}, .height = {g['height']}, "
            f".x_offset = {g['x_offset']}, .x_advance = {g['advance']}, "
            f".y_offset = {g['y_offset']}, .bitmap_offset = {offset}}},  // 0x{codepoint:02x}{comment}"
        )
    lines.append("};")
    lines.append("")

    ranges = ranges_of(codepoint for codepoint, _, _ in glyphs)
    lines.append(f"static const font_range_t k_ranges[{len(ranges)}] = {{")
    for first, count in ranges:
        lines.append(f"    {{.first = 0x{first:02x}, .count = {count}}},")
    lines.append("};")
    lines.append("")

    lines.append(f"const font_t {name} = {{")
    lines.append(f'    .name = "{font.face.name} {how}",')
    lines.append(f"    .line_height = {ascent + descent},")
    lines.append(f"    .cap_height = {cap_height_of(font)},")
    lines.append(f"    .range_count = {len(ranges)},")
    lines.append("    .ranges = k_ranges,")
    lines.append("    .glyphs = k_glyphs,")
    lines.append("    .bitmap_data = k_bitmap_data,")
    lines.append("};")
    lines.append("")

    path = OUT_DIR / f"{name}.generated.c"
    path.write_text("\n".join(lines), encoding="ascii")
    clang_format = shutil.which("clang-format")
    if clang_format:
        subprocess.run([clang_format, "-i", str(path)], check=True)
    else:
        print("  warning: clang-format not found on PATH; "
              "run it on the output before committing (CI enforces formatting)")
    print(f"{name}: {len(bitmap)} bytes of bitmap data, line_height={ascent + descent}")
    return len(bitmap)


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    total = sum(emit_font(font) for font in FONTS)
    print(f"{total} bytes of bitmap data in all")


if __name__ == "__main__":
    main()
