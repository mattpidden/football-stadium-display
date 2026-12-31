# Stadium light and power board

One flat circuit board that replaces the field LED strip, the loose wiring, the separate power socket, the capacitor and the resistors. The turf glues onto it. All 216 field LEDs arrive already soldered, three for every 5 yards, with one on every painted 5-yard line.

![The board seen from above](board.png)

Everything else is underneath. The plugs and their small parts, seen from underneath:

![The plugs seen from underneath](board-underside.png)

The power socket under midfield:

![The power socket seen from underneath](board-power.png)

**Status: checked by script, not yet built.** Order two, test them, then order more.

| | |
| --- | --- |
| Size | 284 × 150 mm, plus four screw tabs that make it 284 × 203 mm overall |
| Board | 2 layers, 1.6 mm FR-4, 1 oz copper, green |
| LEDs | 216, WS2812B type, one every 1.67 yards (3.75 mm) |
| Power | 5 V only, centre positive. The socket is rated 5 A and the firmware limits all the LEDs to 3 A |

## What plugs in where

| Ref | Plug | Pins used | Goes to |
| --- | --- | --- | --- |
| J1 | Power socket, 5.5 × 2.1 mm, under midfield | Centre 5 V, sleeve ground | 5 V power block |
| J2 | 4 pin, 1.25 mm | 1 = 5 V, 2 = ground. 3 and 4 (TX, RX) unconnected | Display **UART** |
| J3 | 4 pin, 1.25 mm | 2 = GPIO 32, 3 = GPIO 25. 1 (3.3 V) and 4 (ground) unconnected | Display **I2C** |
| J4 | 3 pin JST XH, 2.5 mm | 1 = 5 V, 2 = data, 3 = ground | Stadium (stand) LED strip |

Every plug is labelled on the underside with its number, where it goes and its pins, in the order you see them from underneath. The socket, resistors, chips and capacitors are labelled too.

Each data line goes from J3 through a 3.3 V to 5 V buffer, then a 330 Ω resistor, to the first LED: GPIO 32 to the field LEDs, GPIO 25 to J4. A 100 kΩ resistor holds each line low when the display is unplugged.

**Ground:** the bottom of the board is one sheet of ground that joins the power socket, J2, J4, every LED, the buffers and the capacitors. The display gets its ground through J2, so J2 must be plugged in for either set of lights to work.

**Capacitors:** three 330 µF (two beside the socket, one by the plugs), two 22 µF, and 100 nF at every LED.

**USB:** a diode (D1) stops USB power from the display flowing back into the lights, so J2 can stay plugged in while you flash it. The display runs at about 4.6 V as a result.

> [!WARNING]
> **Check both 4-pin cables with a meter before connecting the display.** These cables are sold in two versions, and in one the wires are reversed. 5 V must reach the pin the display marks 5 V (its UART pin 1), and ground its pin 2. J2 and J3 are the same plug, so label the cables: swapping them puts 5 V on the display's 3.3 V pin and can destroy it.

**Check your power plug.** J1 fits a 5.5 × **2.1** mm plug. If yours is 5.5 × **2.5** mm, change J1 to `PJ-102BH` (`C3095964`) in the BOM; confirm it has the same leg positions. The plug's body must be 12 mm thick or less.

## Order it from JLCPCB

The files are in [`order-files`](order-files).

1. At [jlcpcb.com](https://jlcpcb.com), choose **Order now** and upload `1-gerbers.zip`. It should show 2 layers and about 284 × 203 mm.
2. Leave the board options at their defaults: FR-4, 1.6 mm, green, 1 oz. Set the quantity to 5, the minimum. For the surface finish, pick **lead-free HASL**. If they ask where the order number goes, choose **Specify a location**; the spot is already marked under the turf.
3. Turn on **PCB Assembly**. Choose **Standard**, because this LED can't be placed on the Economic service. Assemble **both sides**, quantity **2**.
4. Upload `2-bom.csv` and `3-placement.csv`. Confirm every part is found and in stock. The power socket (J1) has legs through the board, so they may add a hand-soldering fee. You can also leave it out and solder it yourself.
5. **Check the 3D placement preview before you pay.** This is the step that matters most:
   - each LED's marked corner should be at pin 1, and all the LEDs on one side should face the same way
   - on the **bottom**, J2, J3 and J4 should open **out** toward the board's top edge, and J1 toward the bottom edge
   - the **+** end of C301, C302 and C303 should match the + printed on the board, and D1's band the printed line
   - U1 and U2 should sit squarely on their pads. Bottom parts are the ones most often shown turned the wrong way, so check these twice
6. In the order notes, write: "Please confirm LED polarity against the footprint. Pin 1 is GND."

The page shows the exact price at step 4, before you pay.

Any maker that accepts Gerber files can build the board. The part numbers in the BOM are for LCSC/JLCPCB, so another assembler would match them by name.

### Keep the cost down

- Keep green, 1.6 mm and 1 oz. Other choices often add a fee.
- Parts on both sides cost about $34 more per order than one side: $25.56 setup and $8.21 stencil on [JLCPCB's price list](https://jlcpcb.com/help/article/pcb-assembly-price) in December 2026. It's charged per order, not per board. They may also charge for a holding fixture.
- Assembly has fixed setup costs, so two boards cost much more each than ten.
- If you'd rather not pay for two assembled boards yet, order a few bare boards first (Gerbers only) and check the fit in the case.

## Changes needed around it

**Base:** the cuts are already made in [`base-and-case.3mf`](../base-and-case.3mf). The v1 file still suits the LED strip version. The Fusion design has the same cuts, made by editing the `LED Field Groove` sketch and the extrudes that use it (64, 65, 81 and 82), plus three new features for the cable ramp and its chamfer, and one, `Screw Head Pockets`, for the case.

| Cut | What it's for | Size | Depth |
| --- | --- | --- | --- |
| `BOARD` | The board drops in and lines itself up, with 0.3 mm of play all round. The turf stays at today's height | 284.6 × 150.6 mm | 1.6 mm |
| `TAB1` to `TAB4` | The board's four screw tabs, which reach under the case walls | 16 × 26.7 mm | 1.6 mm |
| `SCREWS` | One screw in each tab | 2.75 mm holes | 8.6 mm |
| `PLUGS1`, `PLUGS2` | J2, J3, J4 and their small parts | 50 × 49.5 mm, less a corner for a screw | 8.6 mm |
| `CAP1`, `CAP2` | The capacitors beside the socket | 12.5 × 9 mm | 8.6 mm |
| `POWER` | The power socket and your plug, from underneath. One slot with rounded ends | 18 × 56 mm | Right through |
| Cable ramp | Leads the power cable out: the front of that slot slopes down to the underside, with a 1.5 mm chamfer round the whole bottom edge | 18 × 22 mm | Sloped, from below |
| `CHANNEL` | Cables, straight back from the plugs, under the display box's front wall and up inside it | 20 × 31 mm | 5 mm |

The four corner pockets for soldering the old strip, the old wire channel and the old power hole are gone, and the strip's groove disappears into the recess. `order-files/board-outline.dxf` has the cuts as outlines.

- The socket is 11 mm tall, so it sits about **2.6 mm below** the base. That's fine on the desk brackets, but the display no longer lies flat without them.
- If you print the base with its underside down, turn on supports for the cable ramp. It's a shallow slope that hangs over empty space.
- Fix the board with four **M3 × 6 mm** pan-head screws, one in each tab, straight into the plastic: the same screws as the rest of the display. 8 mm ones fit too, but don't go longer. The heads must be 6 mm wide or less and no more than 3 mm tall.
- The case walls sit on top of the tabs. Each has a closed pocket underneath, 9 mm wide and 3.5 mm tall, that hides the screw head. **The case has changed too**, so print all three case pieces from `base-and-case.3mf` as well. To reuse a case you've already printed, drill the four pockets by hand: their centres are 6 mm in from the wall's inner face.
- Only the corners are screwed down. Put a few strips of thin double-sided tape under the middle of the board so it can't bow up.
- Plug in the three cables, lower the board in, screw it down, lay the turf, then fit the case. To get the board out again, the case has to come off first.
- The outer turf crosses the opening behind the plugs, 42 mm wide and 9 mm front to back. Cover it with thin card or tape first so the turf can't sag.

**Turf:** both pieces stick straight down, the painted field inside the lights and the plain border outside them. The board sits level with the base, so the border lies flat across both. Don't glue the border over the join if you want the board to lift out later. J1's three legs come through under midfield. Trim them flush after soldering, and nick the turf's backing if they show.

**Diffuser:** it can't be part of the circuit board, because the LEDs sit on top of it. They stand about 0.6 mm proud, so a separate frosted strip goes over them: a thin white PETG print, or frosted acrylic cut to a ring. A gap of a few millimetres above the LEDs blends the dots much better than resting on them.

**Firmware:** the strip runs in the same order, clockwise from the top right corner, and the firmware now drives up to 216 field LEDs (`FIELD_MAX` in `code/src/leds.h`). Flash that version first: older ones stop at LED 180. Run both field calibrations on the screen once it's fitted.

One thing to test first: this LED's datasheet asks for slightly longer pulses (0.3 and 0.9 µs) than FastLED's WS2812B setting sends (0.25 and 0.875 µs). It often works anyway. If the colours flicker, send 0.3 / 0.6 / 0.3 µs, which also suits the old strip.

## Test before gluing the turf

1. With nothing connected, measure between 5 V and ground. It must not be a short.
2. Plug in the power block with nothing on J2, J3 or J4. The board shouldn't get warm.
3. Unplug the power and check pins 1 and 2 of the J2 cable with a meter, as above. Connect the display and the stand strip, then run the LED test: `pio run -e ledtest -t upload` from `code`.
4. If the lights stop partway round, the fault is at the first dark LED or the one before it.
5. Leave it on white for 30 minutes and feel for hot spots.

Then glue the painted field inside the printed line, and the plain border outside the lights.

## Change the design

```bash
python3 make_board.py order-files
```

That rewrites every file in `order-files`. Then run `check_board.py make_board.py order-files`, which rebuilds the copper from the finished Gerbers and looks for broken connections, shorts, tight gaps, grounds or 5 V points that don't join up, labels printed over pads or parts, and parts that miss their pocket or are too tall for it (needs `pip install gerbonara shapely`). `preview.py` draws the pictures above.

It hasn't been opened in KiCad, and there's no KiCad project: `make_board.py` is the design.
