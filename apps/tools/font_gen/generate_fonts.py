#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Regenerates core/ui/fonts/font_*.generated.c from the vendored typefaces, DejaVu Sans and
# Roboto, and tests/support/nine_languages.generated.h, how wide the languages to come are in
# Roboto. Not part of the CMake build: run it by hand after changing a typeface, the sizes, or
# the characters, and commit the result.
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
import shutil
import subprocess
from typing import NamedTuple, Optional

from PIL import Image, ImageDraw, ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT_DIR = ROOT / "core" / "ui" / "fonts"
WIDTHS_PATH = ROOT / "tests" / "support" / "nine_languages.generated.h"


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


# --- what the home screen says, in the nine languages ------------------------------
#
# The screen speaks English until the others come (docs/phase-6-ui.md): these fonts have its
# characters, and the others are measured, for a layout must hold the widest of any language.
# Drafts, but for English and Russian; no native speaker has read them.

# By air_level_t from AIR_LEVEL_EXCELLENT on (core/domain/air_quality.h).
WORDS = {
    "en": ("Excellent", "Good", "Fair", "Poor", "Poor!"),
    "ru": ("Отлично", "Хорошо", "Терпимо", "Плохо", "Плохо!"),
    "be": ("Выдатна", "Добра", "Цярпіма", "Дрэнна", "Дрэнна!"),
    "lt": ("Puiku", "Gerai", "Pusėtinai", "Blogai", "Blogai!"),
    "pl": ("Świetnie", "Dobrze", "Średnio", "Źle", "Źle!"),
    "es": ("Excelente", "Bien", "Regular", "Mal", "¡Mal!"),
    "it": ("Ottimo", "Buono", "Medio", "Scarso", "Scarso!"),
    "fr": ("Excellent", "Bon", "Moyen", "Mauvais", "Mauvais!"),
    "de": ("Sehr gut", "Gut", "Mäßig", "Schlecht", "Schlecht!"),
}

QUANTITIES = ("TEMPERATURE", "HUMIDITY", "PRESSURE", "CO2", "IAQ", "GAS_RESISTANCE")

# Short, as one stands in a cell, by QUANTITIES.
NAMES = {
    "en": ("Temp.", "Humid.", "Press.", "CO₂", "IAQ", "Gas"),
    "ru": ("Темп.", "Влажн.", "Давл.", "CO₂", "IAQ", "Газ"),
    "be": ("Тэмп.", "Вільг.", "Ціск", "CO₂", "IAQ", "Газ"),
    "lt": ("Temp.", "Drėgn.", "Slėgis", "CO₂", "IAQ", "Dujos"),
    "pl": ("Temp.", "Wilg.", "Ciśn.", "CO₂", "IAQ", "Gaz"),
    "es": ("Temp.", "Hum.", "Pres.", "CO₂", "IAQ", "Gas"),
    "it": ("Temp.", "Umid.", "Press.", "CO₂", "IAQ", "Gas"),
    "fr": ("Temp.", "Humid.", "Press.", "CO₂", "IAQ", "Gaz"),
    "de": ("Temp.", "Feuchte", "Druck", "CO₂", "IAQ", "Gas"),
}

# In full, as one stands over a large number: of temperature and of humidity.
FULL_NAMES = {
    "en": ("Temperature", "Humidity"),
    "ru": ("Температура", "Влажность"),
    "be": ("Тэмпература", "Вільготнасць"),
    "lt": ("Temperatūra", "Drėgmė"),
    "pl": ("Temperatura", "Wilgotność"),
    "es": ("Temperatura", "Humedad"),
    "it": ("Temperatura", "Umidità"),
    "fr": ("Température", "Humidité"),
    "de": ("Temperatur", "Feuchte"),
}

UNITS = ("°C", "°F", "%", "hPa", "mmHg", "inHg", "kPa", "ppm", "kΩ", "MΩ")
# Gas resistance's, the only one that is wider in another language: with its name, for the
# language with the longest name is not one of those with the longest unit.
GAS_UNITS = {language: ("кОм", "МОм") if language in ("ru", "be") else ("kΩ", "MΩ")
             for language in NAMES}

TITLE = "Home Air"


# --- the fonts ---------------------------------------------------------------------


def characters_of(*texts):
    return sorted(set("".join(texts)))


ASCII = [chr(c) for c in range(0x20, 0x7F)]
# Degrees, the subscript of CO2, ohms.
SCREENS = ASCII + ["\u00b0", "\u2082", "\u03a9"]
# Whatever core/ui/view_model.c makes of a number: "?" for one that is none, "+++" for one
# out of all range.
NUMBERS = list("0123456789-.+?")
HOME_TEXTS = characters_of(TITLE, *WORDS["en"], *NAMES["en"], *FULL_NAMES["en"])
HOME_UNITS = characters_of(*UNITS)
# core/ui/screen_menu.c's, whose title is the home screen's.
MENU_TEXTS = characters_of("Layout", "Style", "Temperature", "Pressure", "Diagnostics",
                           "Air", "Climate", "ABC", "°C", "°F", "hPa", "mmHg", "inHg", "kPa")


# A name's unit, by the size of the name (core/ui/home_layouts.c).
UNIT_BESIDE = {30: 28, 32: 30, 36: 33, 38: 35, 40: 37, 42: 39}


def text(size, also=()):  # names and words
    return Font(f"font_roboto_text_{size}", ROBOTO, size, characters_of(*HOME_TEXTS, *also),
                weight=610,
                tracking=-1 if size > 40 else 0)


def unit(size):  # the percent's two rings are lost on the panel at the others' size and weight
    return Font(f"font_roboto_unit_{size}", ROBOTO, size, HOME_UNITS, weight=480,
                larger={"%": (round(1.15 * size), 700)})


def digits(size, tracking):
    return Font(f"font_roboto_digits_{size}", ROBOTO, size, NUMBERS, weight=550,
                tracking=tracking)


FONTS = (
    # 16 for the slideshow's caption and the test card, 88 for the power probe's counter; the
    # screens but the home screen and the menu are in 32 and 48; 40 is the bench's.
    Font("font_dejavu_sans_16", DEJAVU, 16, ASCII),
    Font("font_dejavu_sans_32", DEJAVU, 32, SCREENS),
    Font("font_dejavu_sans_40", DEJAVU, 40, SCREENS),
    Font("font_dejavu_sans_48", DEJAVU, 48, SCREENS),
    Font("font_dejavu_sans_digits_88", DEJAVU, 88, NUMBERS),
    # The home screen's (core/ui/home_layouts.c), and the menu's in 32 and 40.
    *(text(size, MENU_TEXTS if size == 32 else ()) for size in (30, 32, 36, 38, 40, 42)),
    *(unit(size) for size in (28, 30, 33, 35, 37, 39)),
    digits(108, -2),
    digits(112, -2),
    digits(118, -2),
    digits(150, -2),
    digits(162, -3),
    digits(172, -3),
    # Condensed, for the list.
    Font("font_roboto_narrow_82", ROBOTO, 82, NUMBERS, weight=535, width=90, tracking=-1),
    # Its bar's: the time, and the percentage in the battery, whose digits stand in cells as
    # wide as a quarter of its charge and leave two pixels free at either side: the end of the
    # charge passes between them.
    Font("font_roboto_time_40", ROBOTO, 40, characters_of("0123456789.:- "), weight=530),
    Font("font_roboto_percent_28", ROBOTO, 28, characters_of("0123456789"), weight=740,
         width=80, pitch=18),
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

    write(OUT_DIR / f"{name}.generated.c", lines)
    print(f"{name}: {len(bitmap)} bytes of bitmap data, line_height={ascent + descent}")
    return len(bitmap)


def write(path, lines):
    path.write_text("\n".join(lines), encoding="ascii")
    clang_format = shutil.which("clang-format")
    if clang_format:
        subprocess.run([clang_format, "-i", str(path)], check=True)
    else:
        print("  warning: clang-format not found on PATH; "
              "run it on the output before committing (CI enforces formatting)")


# --- how wide the nine languages are --------------------------------------------------


def ink_width(font, string):
    """From the first column painted to the last, as core/ui/gfx.c would draw it."""
    pen = 0
    left = right = None
    for _, g in (glyphs_of(font._replace(characters=[c]))[0] for c in string):
        if g["width"]:
            left = pen + g["x_offset"] if left is None else left
            right = pen + g["x_offset"] + g["width"]
        pen += g["advance"]
    return right - left


def widest(font, texts):
    return max(ink_width(font, t) for t in texts)


def widest_gas(name_font, unit_font):
    """The widths of gas resistance's name and unit, of the language with most of the two."""
    return max(((ink_width(name_font, NAMES[language][-1]), widest(unit_font, units))
                for language, units in GAS_UNITS.items()), key=sum)


def by_quantity(widths):
    return "{" + ", ".join(f"[QUANTITY_{q}] = {w}" for q, w in widths.items() if w) + "}"


def emit_widths():
    fonts = {font.name: font for font in FONTS}
    text_rows = []
    unit_rows = []
    for font in FONTS:
        if font.name.startswith("font_roboto_text_"):
            names = {q: widest(font, {n[i] for n in NAMES.values()})
                     for i, q in enumerate(QUANTITIES)}
            if font.size in UNIT_BESIDE:
                unit_font = fonts[f"font_roboto_unit_{UNIT_BESIDE[font.size]}"]
                names["GAS_RESISTANCE"], unit_width = widest_gas(font, unit_font)
                unit_rows.append(f"{{&{unit_font.name}, {unit_width}}},")
            full = dict(names)
            for i, quantity in enumerate(("TEMPERATURE", "HUMIDITY")):
                full[quantity] = widest(font, {n[i] for n in FULL_NAMES.values()})
            words = [widest(font, {w[i] for w in WORDS.values()}) for i in range(5)]
            text_rows.append(f"{{.font = &{font.name}, .name = {by_quantity(names)}, "
                             f".full_name = {by_quantity(full)}, "
                             f".word = {{0, {', '.join(map(str, words))}}}}},")
    write(WIDTHS_PATH, [
        "// SPDX-License-Identifier: Apache-2.0",
        "//",
        "// GENERATED FILE - do not edit by hand.",
        "// Produced by apps/tools/font_gen/generate_fonts.py on "
        f"{datetime.date.today().isoformat()}.",
        "//",
        "// How wide the home screen's names and words are in the widest of nine languages, in",
        "// pixels of ink, in each of its fonts: what a layout must hold before the languages come",
        "// (docs/phase-6-ui.md). The texts are the generator's.",
        "",
        "#ifndef HAC_TESTS_NINE_LANGUAGES_GENERATED_H",
        "#define HAC_TESTS_NINE_LANGUAGES_GENERATED_H",
        "",
        "#include <stdint.h>",
        "",
        '#include "domain/air_quality.h"',
        '#include "domain/measurement.h"',
        '#include "ui/fonts/font_roboto.h"',
        "",
        "typedef struct {",
        "    const font_t *font;",
        "    uint16_t name[QUANTITY_COUNT];",
        "    uint16_t full_name[QUANTITY_COUNT];",
        "    uint16_t word[AIR_LEVEL_COUNT];",
        "} widest_texts_t;",
        "",
        "static const widest_texts_t k_widest_texts[] = {",
        *text_rows,
        "};",
        "",
        "// Of gas resistance, in the language that has most of its name and unit together; every",
        "// other unit is widest in English.",
        "typedef struct {",
        "    const font_t *font;",
        "    uint16_t gas;",
        "} widest_unit_t;",
        "",
        "static const widest_unit_t k_widest_units[] = {",
        *unit_rows,
        "};",
        "",
        "#endif  // HAC_TESTS_NINE_LANGUAGES_GENERATED_H",
        "",
    ])
    print(f"wrote {WIDTHS_PATH}")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    total = sum(emit_font(font) for font in FONTS)
    print(f"{total} bytes of bitmap data in all")
    emit_widths()


if __name__ == "__main__":
    main()
