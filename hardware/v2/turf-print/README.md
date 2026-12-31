# Printed turf

Artwork for having the turf printed on fabric instead of painting it. The fabric is white, so the green is printed too. Each set has two pieces, printed as one panel:

| Piece | Cut size |
| --- | --- |
| Field | 270 × 120 mm |
| Border | 330 × 180 mm, with a 280 × 130 mm hole for the field and lights |

The lines, numbers and lettering match the paint stencils. The stencils are 121 mm deep, so everything is centred on the 120 mm field.

| File | Upload it for | Size |
| --- | --- | --- |
| `1-test-swatch.png` | An 8 × 8 in swatch: one corner at real size, plus colour chips | 1200 × 1200 px |
| `2-four-sets.png` | A 27 × 18 in fat quarter: four complete sets | 4050 × 2700 px |

Both are 150 dpi sRGB PNGs, which is what [Spoonflower](https://support.spoonflower.com/hc/en-us/articles/204600314-Uploading-Images) asks for.

1. Upload the swatch and check the size shows as 8 × 8 in. Order it on the fabrics you want to compare.
2. Pick the chips you like best under the display's lights. The 90 mm bar shows whether the print came out to size.
3. Redraw in those colours: `python3 make_turf.py --green G4 --red R2`. Any colour code works too, such as `--red "#0B2A6B"`. Needs `numpy` and `pillow`.
4. Upload the four sets, check the size shows as 27 × 18 in, and order one fat quarter.
5. Cut on the dark lines: the outside of the border, the hole, and the field. The white ring is waste.
6. Cut out the two small goalpost slots and the eight spacer holes in the border.

The gap between the pieces is 5 mm all round, as in the CAD field sketch. Every LED on the [light board](../light-board/README.md) sits inside it, the closest 0.2 mm from the edge, so cut the hole carefully.
