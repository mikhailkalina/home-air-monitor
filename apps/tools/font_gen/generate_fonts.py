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
import pathlib
import re
import shutil
import subprocess
from typing import NamedTuple, Optional

from PIL import Image, ImageDraw, ImageFont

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
# The menu's, which writes HOME_WORDS and UNIT_WORDS too, in one font, and what is its pages'
# title alone, in a larger one, and the firmware's version; the update's and the empty cell's
# screens, their large lines and their small ones.
MENU_WORDS = ("LAYOUT", "STYLE", "PRESSURE", "LANGUAGE", "DIAGNOSTICS", "AIR", "CLIMATE")
TITLE_WORDS = ("MENU",)
VERSION_WORDS = ("FIRMWARE",)
LARGE_WORDS = ("FIRMWARE_UPDATE", "WRITTEN", "BATTERY_EMPTY")
SMALL_WORDS = ("CHECKING_IMAGE", "WRITING_FIRMWARE", "VERIFYING_IMAGE", "PREPARING_RESTART",
               "KEEP_POWER_ON", "RESTARTING", "UPDATE_FAILED", "IMAGE_REJECTED",
               "TAP_TO_RETURN", "CONNECT_USB", "NO_MEASUREMENTS_SINCE")
assert (sorted(HOME_WORDS + UNIT_WORDS + MENU_WORDS + TITLE_WORDS + VERSION_WORDS + LARGE_WORDS
               + SMALL_WORDS)
        == sorted(LANGUAGES[0].words)), "each word has its font, and only one"

# What is the same in every language (core/ui/view_model.c, core/ui/screen_menu.c).
TITLE = "Pavetra"
SIGNS = ("CO₂", "IAQ")
MENU_UNIT_SIGNS = ("°C", "°F", "hPa", "inHg", "kPa")
UNIT_SIGNS = (*MENU_UNIT_SIGNS, "%", "ppm")
STYLES = "ABC"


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
HOME_TEXTS = characters_of(TITLE, *SIGNS, *said(HOME_WORDS))
HOME_UNITS = characters_of(*UNIT_SIGNS, *said(UNIT_WORDS))
MENU_TEXTS = characters_of(STYLES, *said(MENU_WORDS), *MENU_UNIT_SIGNS, *said(["MMHG"]),
                           *(language.name for language in LANGUAGES))
MENU_TITLES = characters_of(*said([*TITLE_WORDS, "LANGUAGE", "DIAGNOSTICS"]))
# A date's letters stand for its digits.
TIMES = characters_of("0123456789:- ", *(re.sub("[DM]", "", language.date)
                                         for language in LANGUAGES))


def text(size, also=()):  # names and words
    return Font(f"font_roboto_text_{size}", ROBOTO, size, characters_of(*HOME_TEXTS, *also),
                weight=610,
                tracking=-1 if size > 40 else 0)


def unit(size):  # the percent's two rings are lost on the panel at the others' size and weight
    return Font(f"font_roboto_unit_{size}", ROBOTO, size, HOME_UNITS, weight=480,
                larger={"%": (round(1.15 * size), 700)})


def raised_comma(size):  # a card's largest number stands 28 px above its edge, a comma's tail as low
    return {",": round(size / 24)}


def digits(size, tracking):
    return Font(f"font_roboto_digits_{size}", ROBOTO, size, HOME_NUMBERS, weight=550,
                tracking=tracking, raised=raised_comma(size))


FONTS = (
    # 16 for the slideshow's caption and the test card, 88 for the power probe's counter; the
    # screens but the home screen and the menu are in 32 and 48; 40 is the bench's.
    Font("font_dejavu_sans_16", DEJAVU, 16, ASCII),
    Font("font_dejavu_sans_32", DEJAVU, 32, characters_of(*SCREENS, *said(SMALL_WORDS))),
    Font("font_dejavu_sans_40", DEJAVU, 40, SCREENS),
    Font("font_dejavu_sans_48", DEJAVU, 48, characters_of(*SCREENS, *said(LARGE_WORDS))),
    Font("font_dejavu_sans_digits_88", DEJAVU, 88, NUMBERS),
    # The home screen's (core/ui/home_layouts.c), and the menu's in 32 and its pages' titles in 40.
    *(text(size, {32: MENU_TEXTS, 40: MENU_TITLES}.get(size, ()))
      for size in (30, 32, 36, 38, 40, 42)),
    *(unit(size) for size in (28, 30, 33, 35, 37, 39)),
    digits(108, -2),
    digits(112, -2),
    digits(118, -2),
    digits(150, -2),
    digits(162, -3),
    digits(172, -3),
    # Condensed, for the list.
    Font("font_roboto_narrow_82", ROBOTO, 82, HOME_NUMBERS, weight=535, width=90, tracking=-1,
         raised=raised_comma(82)),
    # Its bar's: the time, and the percentage in the battery, whose digits stand in cells as
    # wide as a quarter of its charge and leave two pixels free at either side: the end of the
    # charge passes between them.
    Font("font_roboto_time_40", ROBOTO, 40, TIMES, weight=530),
    Font("font_roboto_percent_28", ROBOTO, 28, characters_of("0123456789"), weight=740,
         width=80, pitch=18),
    # The firmware's version, on the menu and its diagnostics: whatever git makes of a tag.
    Font("font_roboto_version_30", ROBOTO, 30, characters_of(*ASCII, *said(VERSION_WORDS)),
         weight=480),
)

THRESHOLD = 128


def opened(font):
    path = ROOT / "third_party" / "fonts" / font.face.directory / font.face.file
    face = ImageFont.truetype(str(path), font.size)
    if font.weight is not None:
        face.set_variation_by_axes([font.weight, font.width])
    return face


def rasterize_glyph(font, size, ch):
    # The canvas and pen scale with the size, so no glyph is clipped by the
    # canvas itself -- every glyph of either typeface stays within one em of its
    # pen in every direction -- and only the font's own ink is measured back
    # out via getbbox(). The pen is a whole pixel, so the raster does not
    # depend on where on the canvas it lands.
    canvas = 4 * size
    pen = 2 * size
    img = Image.new("L", (canvas, canvas), 0)
    draw = ImageDraw.Draw(img)
    draw.text((pen, pen), ch, font=font, fill=255, anchor="ls")
    bbox = img.getbbox()
    advance = round(draw.textlength(ch, font=font))

    if bbox is None:
        # No ink (space and similar): a zero-sized bitmap that still advances
        # the cursor.
        return {
            "width": 0,
            "height": 0,
            "x_offset": 0,
            "y_offset": 0,
            "advance": advance,
            "rows": [],
        }

    x0, y0, x1, y1 = bbox
    width = x1 - x0
    height = y1 - y0
    cropped = img.crop(bbox)

    rows = []
    row_bytes = (width + 7) // 8
    for y in range(height):
        row = bytearray(row_bytes)
        for x in range(width):
            if cropped.getpixel((x, y)) >= THRESHOLD:
                row[x // 8] |= 0x80 >> (x % 8)
        rows.append(bytes(row))

    return {
        "width": width,
        "height": height,
        "x_offset": x0 - pen,
        "y_offset": y0 - pen,
        "advance": advance,
        "rows": rows,
    }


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
        g = rasterize_glyph(opened(font._replace(size=size, weight=weight)), size, character)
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
