# The home screen's status bar

The owner's design of 2026-12-29, with the date, the seconds, the open arrow and the card of 2026-12-30, as it is drawn. Why a state
looks as it does is in [ADR 0057](../adr/0057-the-home-screen-in-icons.md) and, of the card, in
[ADR 0064](../adr/0064-the-card-on-the-screen.md). The numbers are kept in the code and only read out here: the places
in `core/ui/screen_home.h` and `core/ui/bar_signs.h`, every point and radius in `apps/tools/icon_gen/generate_icons.py`.

![The bar on a battery, on a computer with the seconds, with the card lent as a disk, with touch working and the card ejected, without Wi-Fi, and with the card full](status-bar.png)

## What each icon is

| Icon | How it is drawn | Pixels |
|---|---|---|
| The way to the menu | Three stripes of 5 px, 8 px of white between them, as high as the text, in the middle of a frame of 65 × 55 (`core/ui/button.h`) | 39 × 31 |
| The arrow | Three quarters of a circle against the clock, its head open: two strokes at a right angle, all of 4 px with round ends. As high as the digits, 28 px | 30 × 28 |
| USB | The trident lying down, its arms curved, one line with round ends | 58 × 44 |
| The memory stick | An outline, two windows in its plug, no slot in its body | 58 × 40, in the middle |
| The card | An outline with one corner cut and three contacts, and on it what the device does with it | 42 × 44, in the middle of 58 |
| Touch | One hand and four strokes about its fingertip | 58 × 44 |
| The broker | A cloud in outline, its line bending where two of its puffs meet, and in it what it says | 58 × 44 |
| Wi-Fi | A dot and three arcs of 6 px, 6 px of white between them | 58 × 44 |
| The battery | A line of 5 px that grows inwards, 2 px of white, and the charge; the digits are 20 px high | 75 × 44, the contact among them |

- **No icon is higher than 44 px**, and all but the battery have a place 58 px wide, which only the card does not fill. They stand 15 px apart, about the middle of a
  bar 72 px high.
- **Each has its place whatever the others show.** USB's is empty without a PC. The longest time, German's `15.10. 23:58` with its
  seconds, ends 44 px before it.
- **The date and the time are 40 px, the seconds 28 and grey**, all on one line, right after the minutes. Without a time, dashes stand
  where the digits would.
- **Every line is 5 px but Wi-Fi's and the arrow's**, drawn at eight times the size, scaled down and cut to one bit at half. An icon is one
  mask; the grey is the screen's, not the picture's.

## Black, grey, and a line across

The card, touch, the broker and Wi-Fi are always drawn whole in a light grey, and over it in black what there is: all of it, or a
line from corner to corner where it does not work. Touch has all three:

| Touch | The hand | The menu's stripes |
|---|---|---|
| works | black | black |
| is asleep, or not looked for yet | grey | grey |
| does not answer | grey, with the black line across | grey |

On a battery it is asleep nearly always, by design, so that has no line: a line is for a fault. The stripes' frame stays as
it is in all three.

## The card

![The card's twelve states: is looked for, cannot be used, lent to a PC, ejected, lost, unreadable, none, full, refuses, little room, recording, ready](card.png)

The first of the twelve that holds is drawn, in this order. Black is a card that the device has, and one that it has lent; grey, one that it has not. A full one alone is
filled: the recording has stopped, and only somebody with another card can help. The tick is there once a row has been written.

## The battery

![Five steps of charge, a cell on USB, and a charge not known](battery.png)

What is charged has a shape of its own at each step, never a full one cut off: four round corners, 30 px high, the
first step as wide as its corners' diameter. The corners' radii are 12 outside, 7 inside the line and 5 of the charge,
about one centre. The digits stand in the middle of the body, the contact not counted, and are knocked out where the
charge is under them. The same steps say about how full the cell is on USB, with a bolt in the digits' place. At two bars the
charge ends within the bolt, and there the bolt is whole and black, with 2 px of white between it and the charge.

## Why the trident's arms do not begin on the shaft's middle

![The trident before and after, and the seven pixels between the two](usb.png)

The shaft's middle is at 22.5, so that it fills five rows exactly. With both arms begun there too, their ends at 5.5 and
38.5 were 17 and 16 px away, and at one bit the lower arm came out a pixel thinner in every other row. They begin inside
the shaft instead, at 22, the line about which the two mirror each other. This holds of the finished mask, and shows it
when a point is moved (Pillow 13.0.0; run in `apps/tools/icon_gen/`):

```python
from PIL import Image
from generate_icons import ICONS

usb = ICONS["usb"]["USB_LINK_SERIAL"]
upper = usb.crop((10, 11, 30, 17))
lower = usb.crop((15, 27, 35, 33)).transpose(Image.Transpose.FLIP_TOP_BOTTOM)
assert upper.tobytes() == lower.tobytes()
for x in range(26, 42):
    assert [y for y in range(19, 26) if usb.getpixel((x, y))] == list(range(20, 25))
```

## What holds it

`tests/unit/test_screen_home_layout.c` has the icons' heights, widths and spacing, the stripes and the arcs alike, touch in its
three states, the charge round at both ends, no digit cut by it and the bolt whole; `tests/unit/test_home_icons.c` that a pair of
touch's strokes is alike and that what a cloud says stands free in it; `tests/golden/screen_home_*.png` the whole screens. What
only the panel can say is in the open items of `docs/hardware/board_notes.md`.
