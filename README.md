# Football Stadium Display

![The stadium display on a desk, showing a live game](docs/images/hero.jpg)

A desk-sized American football stadium that follows your teams. A 4" touchscreen shows countdowns to the next games and live scores. LED strips light up the field and the stands. During a game, the field LEDs show the line of scrimmage and the first-down line, and the stands put on a light show when your team scores.

It covers NFL and college football, using ESPN's public scoreboard data.

**[Build your own: read the assembly guide](docs/assembly-guide.md)**

| | |
| --- | --- |
| ![Lit up in a dark room](docs/images/night.jpg) | ![Side view on the desk brackets](docs/images/profile.jpg) |
| ![Line of scrimmage and first-down LEDs](docs/images/field-lights.jpg) | ![Goalpost and end zone](docs/images/goalpost.jpg) |

*Images are renders of the CAD model with an example game on the screen.*

## Features

- **Home screen:** countdowns for up to 5 favourite teams, plus the College Football Playoff or the NFL playoffs.
- **Live game mode:** takes over when a favourite is playing.
  - Shows the score, the clock, down and distance, and timeouts.
  - Explains stoppages in big text, e.g. "TIMEOUT IOWA".
  - Runs animations for touchdowns, field goals, interceptions, sacks and wins.
- **Field LEDs:** a yellow first-down LED and a blue line-of-scrimmage LED on each sideline, which slide as the ball moves.
  - Big plays replay the drive up the field.
  - When there's no game, the field glows dimly.
- **Stand LEDs:** light up in the team colours, in time with the screen animations. When there's no game they glow a faint white to light the inside of the display.
- **TV delay:** holds the display back so it doesn't spoil what you see on TV.
- **Over-the-air updates:** the display installs new releases from this repo by itself overnight.

## Parts

### Electronics

| Part | Notes |
| --- | --- |
| Hosyond 4.0" 320×480 ESP32-32E display (LCDWiki E32R40T) | ST7796S screen and XPT2046 resistive touch, with an ESP32 built in. [Pinout](https://www.lcdwiki.com/4.0inch_ESP32-32E_Display) |
| 2 × BTF-Lighting FCOB WS2812B addressable LED strip, 180 LEDs | One for the field (cut to about 140 LEDs to fit around the sidelines) and one for the stands |
| 1 × capacitor | For the LED power supply |
| 2 × resistors | One on each LED strip's data line |
| Spare wire | Connecting the strips to the board and power |

### Build materials

| Part | Used for |
| --- | --- |
| White PETG printer filament | The 3D-printed base (`cad/base.3mf`) and the paint stencils (`cad/stencils.3mf`) |
| Yellow PETG printer filament | The yellow printed parts |
| White spray paint | Field lines and numbers |
| Spray paint in an end-zone colour | End zones |
| Two-part clear 5-minute epoxy | Gluing the build together |

The aluminium and clear acrylic parts are cut by [SendCutSend](https://sendcutsend.com/) from the drawings in `cad/drawings/`.

### Where I bought them

- https://www.amazon.com/dp/B0D62J37SX
- https://www.amazon.com/dp/B07M71YH9G
- https://www.amazon.com/dp/B0FGJJ24S1
- https://www.amazon.com/dp/B08FZKLYSB
- https://www.amazon.com/dp/B01D8FM4N4
- https://www.amazon.com/dp/B0CR82Z68B
- https://www.amazon.com/dp/B0DFCHWTXK
- Aluminium and acrylic: [SendCutSend](https://sendcutsend.com/)

## Assembly

The [assembly guide](docs/assembly-guide.md) goes through the build step by step, with a picture for each stage and a full list of parts and quantities.

![Exploded view of the stadium](docs/images/exploded.png)

## Wiring

![Wiring overview](docs/images/wiring.svg)

| LED strip | ESP32 pin |
| --- | --- |
| Field (sidelines) | GPIO 32 |
| Stands | GPIO 25 |

The field strip starts in the top-right corner of the field and runs clockwise. The firmware limits the LEDs to 3 A at 5 V.

## CAD files

| File | What it is |
| --- | --- |
| `cad/footballstadiumdisplay.step` | Full model of the stadium |
| `cad/base.3mf` | Base, ready to print |
| `cad/stencils.3mf` | Stencils for painting the field |
| `cad/drawings/*.dxf` | Flat parts for cutting: aluminium edges, sides and top, the acrylic lid, and the stands |

## Software

The firmware is in `code/`. It's a [PlatformIO](https://platformio.org/) project for the Arduino ESP32 core. The libraries it uses are TFT_eSPI, ArduinoJson, PNGdec and FastLED.

### First flash (USB)

1. Install VS Code with the PlatformIO extension, or the PlatformIO command line.
2. Plug the display in over USB and run:

   ```sh
   cd code
   pio run -e esp32-display -t upload
   ```

This is the only time USB is needed. After this, updates arrive over Wi-Fi.

### Setup on the screen

1. Pick your Wi-Fi network and type the password.
2. Choose your time zone.
3. Pick up to 5 favourite teams.

Then go to **Settings → Developer settings → Field LEDs** and line the LEDs up with your field:

- **Strip corners:** the first and last LED on each side of the field.
- **Yard lines:** which LED sits at each goal line and each 10-yard line, so the markers match the painted grass.

### Settings

| Setting | What it does |
| --- | --- |
| Change teams | Your favourite teams |
| Wi-Fi network | Which network the display connects to |
| Time zone | Used for kickoff times and countdowns |
| TV delay | Holds the display back to match your TV |
| Flip screen | Turns the screen 180° |
| Software update | Shows the version, checks for updates and installs them |
| Developer settings | Touch calibration, field LED calibration, previews of every animation, and clearing the logo cache |

All settings are kept through updates.

## Updates

The display checks this repo's latest GitHub release once a night, between 3 and 4 am. It only installs when no favourite is playing and none kicks off in the next 3 hours. You can also check by hand in **Settings → Software update**.

The update is downloaded securely from GitHub and checked against GitHub's SHA-256 checksum for the file. If the new version doesn't keep running, the display goes back to the previous one by itself.

### Publishing a release

1. Bump `FW_VERSION` in `code/src/version.h` (a whole number), then commit and push.
2. Tag the commit with the same number and push the tag:

   ```sh
   git tag v3
   git push origin v3
   ```

GitHub Actions (`.github/workflows/release.yml`) builds the firmware and publishes a release with `firmware.bin` attached. It refuses a tag that doesn't match `FW_VERSION`. Pushing commits without a tag doesn't build or release anything.

## Development tools

| Tool | What it does |
| --- | --- |
| `code/tools/screen.py` | Takes screenshots from the display over USB serial, and can tap the screen and open preview scenes |
| `code/tools/make_gfx_font.py` | Makes the fonts in `code/src/fonts/` |
| `pio run -e ledtest -t upload` | A separate test firmware that cycles both LED strips through colours |

## Credits

Scores and team data come from ESPN's public website data. This project isn't affiliated with ESPN, the NFL, the NCAA or any team. Team logos are downloaded by the display and aren't stored in this repo.
