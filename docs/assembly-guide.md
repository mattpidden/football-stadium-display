# Assembly guide

How to put the stadium together, from printed parts to a finished display. The pictures and measurements come from the CAD model. In each picture, **blue** parts are the ones you're adding and **orange** parts are the dowels, spacers, screws or wires that go with them.

"Front" is the long side nearest you, with the screen at the back.

![Exploded view](images/exploded.png)

## Before you start

![Every part laid out flat](images/all-parts.jpg)

### Printed parts

`hardware/v1/base-and-case.3mf` is set up for a Bambu Lab P1S in PETG, with 0.2 mm layers and no supports.

| Plate | What it prints | Copies needed |
| --- | --- | --- |
| 1 | Base, screen end, and the power socket lid | 1 |
| 2 | Base, front part, and an end-zone text stencil | 1 |
| 3 | Base, right-hand part | 1 |
| 4 | 10 dowels | **2** (the build uses 20) |
| 5 | 2 goalposts, in yellow | 1 |
| 6 | End-zone stencil | 1 |
| 7 | Case, screen end | 1 |
| 8 | Case, front part | 1 |
| 9 | Case, right-hand part | 1 |
| 10 | 2 desk brackets | 1 |

`hardware/shared/stencils.3mf` has the yard-line stencil on plate 1, and the end-zone and text stencils on plate 2.

### Cut parts

Cut these from the files in `hardware/v1/cut-parts/`. The metal is 1 mm thick and the acrylic is 3 mm.

| File | Part | Quantity |
| --- | --- | --- |
| `AlumTopExport` | Top | 1 |
| `AlumLongSideExport` | Front panel | 1 |
| `AlumShortSideExport` | Side panels | 2 |
| `AlumEdge1Export`, `AlumEdge2Export` | Back panels, either side of the screen box | 1 of each |
| `AlumEdge3Export` | Screen box, back | 1 |
| `AlumEdge4Export` | Screen box, sides | 2 |
| `Stand1LongExport`, `Stand1ShortExport` | Lower stand, wide strips | 2 of each |
| `Stand2LongExport`, `Stand2ShortExport` | Upper stand, narrow strips | 2 of each |
| `AcrylicLidExport` | Clear lid | 1 |

> [!IMPORTANT]
> Use the four-piece stands (the `Long` and `Short` files). `Stand1Export` and `Stand2Export` are one-piece frames whose corner holes don't line up with the holes in the current base.

### Hardware

Sizes are read from the holes in the model. Test one of each before you buy a full set.

| Item | Quantity | Where |
| --- | --- | --- |
| Hex spacer, 10 mm tall, 5 mm across | 8 | Under the lower stand |
| Hex spacer, 8 mm tall, 5 mm across | 8 | Between the stands |
| M3 screws or studs for the spacers | To suit your spacers | The base holes are 2.75 mm wide and 7.5 mm deep |
| M3 screws, short | 8 | Side panels |
| M3 screws, short | 4 | Display. The post holes are 7 mm deep |
| Screws for the socket lid | 2 | The holes are 3.5 mm wide |
| Stick-on rubber feet, 18 mm or smaller | 4 | Desk brackets |
| Artificial turf, 270 × 121 mm | 1 | Field |

You also need the electronics, spray paint and epoxy listed in the [README](../README.md#parts).

> [!TIP]
> Put every joint together dry first. Only mix epoxy once it all fits, because 5-minute epoxy doesn't leave time for sanding.

## 1. Join the base

![Joining the base](images/step-01-base.png)

1. Lay the three base parts face up on a flat surface.
2. Push 5 dowels into the edge holes: 2 between the screen end and the front part, and 3 into the right-hand part.
3. Glue the parts together. Keep the top flush so the LED channel runs smoothly across the seams.
4. Wipe any epoxy out of the channel and the deeper corner pockets.

## 2. Paint the field

![Painting order](images/step-02-paint.png)

1. Cut the turf to 270 × 121 mm. The rim of each stencil fits around it and lines it up.
2. Paint the two **end zones** in your team colours. Let them dry.
3. Paint the **yard lines and numbers** in white. Let them dry.
4. Paint the **end-zone text** in white. The stencil covers one end, so turn it around for the other.

Use several light coats. Heavy ones creep under the stencil.

## 3. Fit the field LED strip

![Field LED strip](images/step-03-field-leds.png)

1. Solder wires to the **input** end of the strip (follow the arrows printed on it).
2. Start at the **top-right corner**, next to the screen, and stick the strip face up in the 10 mm channel. Work **clockwise** around the field.
3. The corner pockets are 3 mm deep, which leaves room for solder joints. Cut the strip only at its marked cut lines, and join the pieces with short wires.
4. Run the wires along the channel into the screen box.
5. Light the strip now, before anything covers it. See [Test the LEDs](#test-the-leds).

## 4. Add the turf and goalposts

![Turf and goalposts](images/step-04-turf.png)

1. Glue the turf down inside the LED strip. It covers the strip's inner edge and leaves the lit part showing.
2. Push each goalpost into its slot, with the crossbar leaning over the field. The slots are 5 mm deep.

## 5. Build the stands

![Building the stands](images/step-05-stands.png)

1. Fix the eight **10 mm** spacers to the small holes in the base, two at each corner.
2. Lay the four **wide** strips on them. The mitred ends meet at the corners.
3. Add the eight **8 mm** spacers above the same holes.
4. Lay the four **narrow** strips on top and fasten them.

## 6. Join the case

![Joining the case](images/step-06-case.png)

1. Push 6 dowels into the ends of the case parts, 2 at each seam.
2. Glue the three parts together on a flat surface, and check that the frame is square.
3. Set it on the base without glue to make sure it fits.

## 7. Fit the stand LEDs and close the case

![Case and stand LEDs](images/step-07-case-leds.png)

1. Stick the second LED strip in the groove around the inside of the case, facing inwards.
2. Pass its wires through one of the three 10 mm holes into the screen box.
3. Put 9 dowels in the holes around the edge of the base.
4. Lower the case over the stands and onto the dowels. Check that no wire is trapped.
5. Glue it down once both strips have been tested.

## 8. Wire it up and fit the display

![Wiring](images/wiring.svg)

| From | To |
| --- | --- |
| 5 V and ground | Display and both LED strips |
| GPIO 32, through a resistor | Field strip data in |
| GPIO 25, through a resistor | Stand strip data in |
| Capacitor | Across 5 V and ground, near the strips. Match + and − |

The firmware limits the LEDs to 3 A at 5 V, and the display needs some power too. Use a 5 V, 10 A power block, which leaves plenty to spare. Never use one with a higher voltage.

> [!WARNING]
> Unplug the power before you change any wiring. Don't run the LED strips from a computer's USB port.

![Fitting the display](images/step-08-display.png)

1. Seat the power socket in its housing, facing the hole in the bottom of the base. Lead its wires out through the notch and screw on the lid.
2. Make the connections above and tuck the wires down beside the housing.
3. Screw the display to the four posts. Don't overtighten: the screws go straight into plastic.

### Test the LEDs

Connect the display over USB and power the strips from the 5 V supply, with the grounds joined. While USB is plugged in, leave the display's own 5 V wire disconnected from the supply. Then flash the test firmware:

```sh
cd code
pio run -e ledtest -t upload
```

Both strips should show red, green and blue, then random colours. Then flash the real firmware by following [First flash](../README.md#first-flash-usb).

## 9. Add the lid and top

![Lid and top](images/step-09-top.png)

1. Clean the inside, then peel the film off the acrylic.
2. Lay the acrylic on the ledge inside the case. It has about 2 mm of play on each side, so centre it.
3. Glue on the aluminium top. It has no screw holes. Keep the epoxy away from the acrylic and the screen.

> [!NOTE]
> The top is glued, so this is the last chance to reach the display and wiring. Run the finished display for a while first.

## 10. Add the side panels

![Side panels](images/step-10-sides.png)

1. Screw on the front, side and back panels with 8 screws.
2. Glue the three panels around the screen box, which have no holes.

## 11. Set it on the desk brackets

![Desk brackets](images/step-11-brackets.png)

1. Stick a rubber foot into each round recess, two on each bracket.
2. Stand the brackets apart with their lips facing you, and rest the display on them. It leans back at 30°, with its front edge against the lips.

![On the brackets](images/step-12-finished.png)

## 12. Set up the software

Connect to Wi-Fi and pick your teams by following [Setup on the screen](../README.md#setup-on-the-screen). Then calibrate the field LEDs so the markers line up with the lines you painted.
