#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Regenerates core/ui/fonts/font_dejavu_sans_*.generated.c from the vendored
# DejaVu Sans TTF. Not part of the CMake build: run it by hand after changing
# the font, the sizes, or the characters, and commit the result.
#
# Requires Pillow: pip install pillow
#
# Usage:
#   python apps/tools/font_gen/generate_fonts.py
#
# The source TTF and its license live in third_party/fonts/dejavu-sans/. A
# character that a font is not given here is an empty box on the screen
# (core/ui/gfx.c).

import datetime
import pathlib
import shutil
import subprocess

from PIL import Image, ImageDraw, ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[3]
TTF_PATH = ROOT / "third_party" / "fonts" / "dejavu-sans" / "DejaVuSans.ttf"
OUT_DIR = ROOT / "core" / "ui" / "fonts"

ASCII = [chr(c) for c in range(0x20, 0x7F)]
# Degrees, the subscript of CO2, ohms.
SCREENS = ASCII + ["\u00b0", "\u2082", "\u03a9"]
# Whatever core/ui/view_model.c makes of a number: "?" for one that is none, "+++" for one
# out of all range.
NUMBERS = list("0123456789-.+?")

# (name, size, characters). 16 for the slideshow's caption and the test card. The home
# screen's (core/ui/theme_ordinary.c): 32 for a cell's name and word and the battery's
# percentage, 40 for the bar and a headline's name, 48 for the word beside it; digits alone at
# 88, 108 and 116 in the cells of its three layouts, 200 in a headline. The other screens are in
# 32, 40 and 48.
FONTS = (
    ("font_dejavu_sans_16", 16, ASCII),
    ("font_dejavu_sans_32", 32, SCREENS),
    ("font_dejavu_sans_40", 40, SCREENS),
    ("font_dejavu_sans_48", 48, SCREENS),
    ("font_dejavu_sans_digits_88", 88, NUMBERS),
    ("font_dejavu_sans_digits_108", 108, NUMBERS),
    ("font_dejavu_sans_digits_116", 116, NUMBERS),
    ("font_dejavu_sans_digits_200", 200, NUMBERS),
)

THRESHOLD = 128


def rasterize_glyph(font, size, ch):
    # The canvas and pen scale with the size, so no glyph is clipped by the
    # canvas itself -- every glyph of DejaVu Sans stays within one em of its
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


def emit_font(name, size, characters):
    font = ImageFont.truetype(str(TTF_PATH), size)
    ascent, descent = font.getmetrics()

    glyphs = []
    bitmap = bytearray()
    codepoints = sorted(ord(c) for c in characters)
    for codepoint in codepoints:
        g = rasterize_glyph(font, size, chr(codepoint))

        # font_glyph_t's and font_range_t's field types (core/ui/fonts/font.h).
        assert codepoint <= 0xFFFF
        assert 0 <= g["width"] <= 255 and 0 <= g["height"] <= 255
        assert -128 <= g["x_offset"] <= 127, (size, chr(codepoint))
        assert 0 <= g["advance"] <= 255

        glyphs.append((codepoint, g, len(bitmap)))
        for row in g["rows"]:
            bitmap.extend(row)

    assert len(bitmap) <= 0xFFFFFFFF, "bitmap_offset no longer fits uint32_t"

    lines = []
    lines.append("// SPDX-License-Identifier: Apache-2.0")
    lines.append("//")
    lines.append(f"// GENERATED FILE - do not edit by hand.")
    lines.append(f"// Produced by apps/tools/font_gen/generate_fonts.py on "
                 f"{datetime.date.today().isoformat()}")
    lines.append("// from third_party/fonts/dejavu-sans/DejaVuSans.ttf (Bitstream Vera")
    lines.append("// license; see third_party/fonts/dejavu-sans/LICENSE), rasterized at "
                 f"{size}px.")
    lines.append("// Re-run the generator and commit the result to change it.")
    lines.append("")
    # Paths are relative to the core/ include root (see cmake/sources_core.cmake),
    # matching the convention every other core/ source file uses.
    lines.append('#include "ui/fonts/font.h"')
    lines.append('#include "ui/fonts/font_dejavu_sans.h"')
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

    ranges = ranges_of(codepoints)
    lines.append(f"static const font_range_t k_ranges[{len(ranges)}] = {{")
    for first, count in ranges:
        lines.append(f"    {{.first = 0x{first:02x}, .count = {count}}},")
    lines.append("};")
    lines.append("")

    lines.append(f"const font_t {name} = {{")
    lines.append(f'    .name = "DejaVu Sans {size}px",')
    lines.append(f"    .line_height = {ascent + descent},")
    lines.append(f"    .range_count = {len(ranges)},")
    lines.append("    .ranges = k_ranges,")
    lines.append("    .glyphs = k_glyphs,")
    lines.append("    .bitmap_data = k_bitmap_data,")
    lines.append("};")
    lines.append("")

    out_path = OUT_DIR / f"{name}.generated.c"
    out_path.write_text("\n".join(lines), encoding="ascii")
    print(f"wrote {out_path} ({len(bitmap)} bytes of bitmap data, "
          f"line_height={ascent + descent})")

    clang_format = shutil.which("clang-format")
    if clang_format:
        subprocess.run([clang_format, "-i", str(out_path)], check=True)
    else:
        print("  warning: clang-format not found on PATH; "
              "run it on the output before committing (CI enforces formatting)")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    for name, size, characters in FONTS:
        emit_font(name, size, characters)


if __name__ == "__main__":
    main()
