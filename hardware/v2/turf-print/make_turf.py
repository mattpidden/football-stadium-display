#!/usr/bin/env python3
"""Draw the stadium display's turf, field and border, ready to upload to a fabric printer.

  python3 make_turf.py                       both files, in the default colours
  python3 make_turf.py --green G4 --red R2   after you've picked chips from the test swatch
  python3 make_turf.py --red "#0B2A6B"       any other end zone colour

Everything is in mm in the CAD model's frame: x 0..270 along the field, y 0..120 away from the screen.
The numbers and lettering are the openings in the paint stencils. Needs numpy and pillow.
"""
import argparse, json, os
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
DPI, SS = 150, 4                               # Spoonflower prints at 150 dpi; drawn 4x larger, then shrunk
MM = DPI / 25.4
FIELD = (0, 0, 270, 120)                       # the painted field
OPENING = (-5, -5, 275, 125)                   # hole in the border: 5 mm all round, as in the CAD field sketch
BORDER = (-30, -30, 300, 150)                  # the inside of the case walls
BLEED, SPILL = 3.0, 1.0                        # extra print outside the border, and either side of the LED gap
SLOTS = [(-11.1, 57.5, -9.1, 62.5), (279.1, 57.5, 281.1, 62.5)]                 # goalposts push through here
SPACERS = [(-19, -25), (-25, -19), (289, -25), (295, -19), (295, 139), (289, 145), (-19, 145), (-25, 139)]
CUTLINE = (22, 36, 10)
GREENS = {"G1": "#3F5A0E", "G2": "#4C6A12", "G3": "#5A7A16", "G4": "#68891C", "G5": "#4F6F24", "G6": "#5C8230", "G7": "#6F8A12", "G8": "#7C9A2A"}
REDS = {"R1": "#7A1420", "R2": "#97182A", "R3": "#B01E2E", "R4": "#C8252F"}
SHAPES = json.load(open(os.path.join(HERE, "stencil-shapes.json")))


def rgb(c):
    c = c.lstrip("#"); return tuple(int(c[i:i + 2], 16) for i in (0, 2, 4))


def grass(size, colour, seed=1):
    """A flat colour with faint blade-sized flecks, so it doesn't look like plain cloth."""
    r = np.random.default_rng(seed); w, h = size
    n = Image.fromarray((r.random((h, w)) * 255).astype("uint8")).filter(ImageFilter.GaussianBlur(.7))
    a = np.asarray(n, float); a = (a - a.mean()) / a.std()
    return Image.fromarray(np.clip(np.array(rgb(colour))[None, None] * (1 + .09 * np.clip(a, -2, 2))[..., None], 0, 255).astype("uint8"))


def turf(green, red):
    """The border and the field in one piece, with every cut drawn on it."""
    x0, y0, x1, y1 = BORDER[0] - BLEED, BORDER[1] - BLEED, BORDER[2] + BLEED, BORDER[3] + BLEED
    w, h = round((x1 - x0) * MM), round((y1 - y0) * MM); k = MM * SS
    P = lambda pts: [((x - x0) * k, (y - y0) * k) for x, y in pts]

    def mask():
        m = Image.new("L", (w * SS, h * SS)); return m, ImageDraw.Draw(m)

    def rect(d, a, b, c, e, fill=255):
        (p, q), (r, s) = P([(a, b), (c, e)]); d.rectangle([p, q, r - 1, s - 1], fill=fill)

    fx0, fy0, fx1, fy1 = FIELD[0] - SPILL, FIELD[1] - SPILL, FIELD[2] + SPILL, FIELD[3] + SPILL
    ends, d = mask()
    rect(d, fx0, fy0, 22.5, fy1); rect(d, 247.5, fy0, fx1, fy1)
    white, d = mask()
    rect(d, OPENING[0] + SPILL, OPENING[1] + SPILL, OPENING[2] - SPILL, OPENING[3] - SPILL)   # the LED gap is left unprinted
    rect(d, fx0, fy0, fx1, fy1, 0)
    for i in range(21):                        # a line every 5 yards, goal line to goal line
        c = 22.5 + 11.25 * i
        rect(d, c - .5, fy0, c + .5, fy1)
        for t in (45.5, 73.5) if 0 < i < 20 else ():      # little crossbars, but not on the goal lines
            rect(d, c - 1, t, c + 1, t + 1)
        if i < 20:                             # four one-yard ticks between lines; the outer rows run off the edge
            for n in range(4):
                u = c + 1.75 + 2.25 * n
                for a, b in ((fy0, 2), (44.5, 46.5), (73.5, 75.5), (118, fy1)):
                    rect(d, u, a, u + 1, b)
    # The stencils are drawn 121 mm deep, so their shapes move half a millimetre to sit central in 120.
    turn = lambda ring: [(270 - x, 121 - y) for x, y in ring]
    for shape in SHAPES["numbers"] + SHAPES["endzone"] + [[turn(r) for r in s] for s in SHAPES["endzone"]]:
        for n, ring in enumerate(shape):
            d.polygon(P([(x, y - .5) for x, y in ring]), fill=0 if n else 255)
    cuts, d = mask()
    for a, b, c, e in (FIELD, OPENING, BORDER, *SLOTS):
        d.line(P([(a, b), (c, b), (c, e), (a, e), (a, b), (c, b)]), fill=255, width=round(.4 * k), joint="curve")
    for x, y in SPACERS:                       # 6 mm holes for the 5 mm hex spacers
        (p, q), (r, s) = P([(x - 3.2, y - 3.2), (x + 3.2, y + 3.2)]); d.ellipse([p, q, r, s], outline=255, width=round(.4 * k))
    small = lambda m: m.resize((w, h), Image.LANCZOS)
    im = grass((w, h), green); im.paste(grass((w, h), red, 2), (0, 0), small(ends))
    im.paste((255, 255, 255), (0, 0), small(white)); im.paste(CUTLINE, (0, 0), small(cuts))
    return im


def font(mm):
    return ImageFont.load_default(size=mm * MM)


def main():
    a = argparse.ArgumentParser(); a.add_argument("--green", default="G3"); a.add_argument("--red", default="R2"); a = a.parse_args()
    green, red = GREENS.get(a.green, a.green), REDS.get(a.red, a.red); im = turf(green, red)
    save = lambda p, n: p.save(os.path.join(HERE, n), dpi=(DPI, DPI))
    # 8 x 8 in swatch: one corner of the real thing at real size, then colour chips
    p = Image.new("RGB", (8 * DPI, 8 * DPI), "white"); d = ImageDraw.Draw(p)
    p.paste(im.crop((0, 0, 8 * DPI, round(130 * MM))), (0, 0))
    top = 133; cw = (203.2 - 3) / 8
    for row, chips in enumerate((GREENS, REDS)):
        for i, (n, c) in enumerate(chips.items()):
            x, y = 3 + i * cw, top + row * 34
            p.paste(grass((round((cw - 3) * MM), round(27 * MM)), c, 5), (round(x * MM), round(y * MM)))
            d.rectangle([(x + 4) * MM, y * MM, (x + 5) * MM, (y + 27) * MM], fill="white")
            d.text(((x + (cw - 3) / 2) * MM, (y + 29.3) * MM), n, fill=0, font=font(3.4), anchor="mm")
    x, y = 3 + 4 * cw, top + 34 + 13                                          # shows how much the print shrank
    d.line([x * MM, y * MM, (x + 90) * MM, y * MM], fill=0, width=3)
    for e in (0, 90):
        d.line([(x + e) * MM, (y - 3) * MM, (x + e) * MM, (y + 3) * MM], fill=0, width=3)
    d.text(((x + 45) * MM, (y + 6) * MM), "90 mm", fill=0, font=font(3.4), anchor="mm")
    save(p, "1-test-swatch.png")
    # 27 x 18 in fat quarter: four sets
    p = Image.new("RGB", (27 * DPI, 18 * DPI), "white"); d = ImageDraw.Draw(p)
    for r in range(2):
        for c in range(2):
            cx, cy = (6.75 + 13.5 * c) * DPI, (4.5 + 9 * r) * DPI
            p.paste(im, (round(cx - im.width / 2), round(cy - im.height / 2)))
            d.text((cx, cy + im.height / 2 + 6 * MM), "Cut on the dark lines. The white ring is waste.", fill=(90, 90, 90), font=font(4), anchor="mm")
    save(p, "2-four-sets.png")
    print("green", green, "end zones", red)


if __name__ == "__main__":
    main()
