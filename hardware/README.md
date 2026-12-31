# Hardware

| Folder | What it is |
| --- | --- |
| [`v1`](v1) | The original build: LED strip around the field, loose wiring, painted turf. Built and working |
| [`v2`](v2) | One circuit board with all 216 field lights, the power socket and the plugs. **Not built yet** |
| [`shared`](shared) | Printed parts that are the same in both: goalposts, dowels, desk brackets and stencils |

These versions are separate from the firmware's `v1`, `v2`… release tags.

## Printed parts

Each version has its base and case as `base-and-case.3mf`, set up to print, and as one STEP file per piece in `step/`. `full-model.step` is the whole display put together, without the goalposts, dowels, desk brackets and stencils.

| | v1 | v2 |
| --- | --- | --- |
| Base | Groove for the LED strip, corner pockets, wire channel | Recess and screw holes for the light board, slot for the power plug |
| Case | Plain underside | Four pockets that cover the board's screws |
| Power socket lid | Yes | Not needed |

The base and case go together, so don't mix versions. The goalposts, dowels, desk brackets and paint stencils are in `shared/step`. `shared/stencils.3mf` has the stencils ready to print.

Both `base-and-case.3mf` files also have the goalposts, dowels and desk brackets on their plates.

## Cut parts

Each version has its own `cut-parts` folder, with the DXF drawings for the 1 mm aluminium, the stands and the 3 mm acrylic lid. The two sets start out identical. Changes for v2 go in `v2/cut-parts`, so v1 keeps the drawings it was built from. The [assembly guide](../docs/assembly-guide.md#cut-parts) says how many of each to cut.

## Only in v2

- [`light-board`](v2/light-board): the circuit board, with everything needed to order it
- [`turf-print`](v2/turf-print): printed turf, instead of painting it

The STEP files come from the Fusion 360 design: version 87 for v1 and version 90 for v2.
