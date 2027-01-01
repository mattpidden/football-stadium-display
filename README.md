# Football Stadium Display

![The stadium display on a desk, showing a live game](docs/images/hero.jpg)

A desk-sized American football stadium that follows your teams. A 4" touchscreen shows countdowns to the next games and live scores. LED strips light up the field and the stands. During a game, the field LEDs show the line of scrimmage and the first-down line, and the stands put on a light show when your team scores.

It covers NFL and college football, using ESPN's public scoreboard data.

**Watch the showcase video on YouTube** (34 seconds, with sound; contains flashing lights):

[![Play the showcase video](docs/video/showcase-poster.jpg)](https://www.youtube.com/watch?v=m4zgsTUP4Lg)

**[Build your own: read the assembly guide](docs/assembly-guide.md)**

| | |
| --- | --- |
| ![Lit up in a dark room](docs/images/night.jpg) | ![Side view on the desk brackets](docs/images/profile.jpg) |
| ![Line of scrimmage and first-down LEDs](docs/images/field-lights.jpg) | ![Goalpost and end zone](docs/images/goalpost.jpg) |

*The pictures above are renders of the CAD model with an example game on the screen. Photos of the finished display are below.*

## The real build

| | |
| --- | --- |
| ![The finished display lit in both teams' colours](docs/images/build/finished-live-game.jpg) | ![The finished display counting down to kickoff](docs/images/build/finished-game-day.jpg) |
| Live game screen, with the stands in each team's colour | Game-day countdown, with the stands lit white |

A drive and a touchdown, played from the built-in animation previews (contains flashing lights):

[![A drive down the field ending in a touchdown light show](docs/images/build/touchdown-animation.gif)](docs/images/build/touchdown-animation.mp4)

[Watch it in higher quality](docs/images/build/touchdown-animation.mp4)

### Out in the real world

On a desk during a live game, 31 December 2026.

| | |
| --- | --- |
| ![The display on a wooden desk during a live game, seen from above](docs/images/build/on-the-desk.jpg) | ![The display on a desk by a window high above a city](docs/images/build/city-view.jpg) |
| 3rd and 1, with the ball and the first-down line marked on the field | At home on an office desk |

[![A slow move around the display on the desk](docs/images/build/on-the-desk.gif)](docs/images/build/on-the-desk.mp4)

[Watch it in higher quality](docs/images/build/on-the-desk.mp4)

### How it came together

Photos from 17 to 24 December 2026, in order.

| | |
| --- | --- |
| ![Countdown screen running on the bare display board](docs/images/build/01-screen-prototype.jpg) | ![Printed stencils, turf and electronics on a desk](docs/images/build/02-stencils-and-turf.jpg) |
| **1.** The countdown screen running on the bare board | **2.** Printed stencils, turf and the first electronics |
| ![Turf laid on the white printed base](docs/images/build/03-printed-base.jpg) | ![LED strips being fitted around the field](docs/images/build/04-fitting-leds.jpg) |
| **3.** Checking the turf against the printed base | **4.** Fitting the LED strip around the field, with dowels ready for the case |
| ![The printed case with both LED strips in place](docs/images/build/05-case-and-led-strips.jpg) | ![Wiring behind the display](docs/images/build/06-wiring.jpg) |
| **5.** The case on, with both LED strips in place | **6.** Power and data wiring behind the screen |
| ![Painted end zone and yellow goalpost](docs/images/build/07-end-zone-and-goalpost.jpg) | ![Turf with freshly painted yard lines](docs/images/build/08-painting-the-field.jpg) |
| **7.** Painted end zone, goalpost and stand spacers | **8.** Yard lines sprayed onto the turf through the stencil |
| ![The display running with the field lit](docs/images/build/09-first-lights.jpg) | ![Aluminium stands around the field](docs/images/build/10-aluminium-stands.jpg) |
| **9.** Screen and field lights running together | **10.** Aluminium stands fitted around the field |
| ![Aluminium side panels on and the lid in its protective film](docs/images/build/11-side-panels-and-lid.jpg) | ![The finished display with the stands lit in both teams' colours](docs/images/build/finished-live-game.jpg) |
| **11.** Aluminium side panels on, and the lid still in its protective film | **12.** Finished: the film off, the aluminium top on, and a live game lighting up the stands |
| ![The finished display lit white and counting down to kickoff](docs/images/build/finished-game-day.jpg) | |
| **13.** Game day: counting down to kickoff with the stadium lights on | |

## The engineering behind it

I took this from a blank page to a finished object, which meant working across four disciplines and making them fit together.

| Discipline | What I did | Where to look |
| --- | --- | --- |
| **Embedded software** | Wrote the C++ firmware for the ESP32: a touchscreen interface, live data over Wi-Fi, and a separate FreeRTOS task that runs the lights at about 60 fps. Updates install over the air, are checked with SHA-256, and roll back by themselves if they fail. | [`code/src`](code/src), [`ota.cpp`](code/src/ota.cpp), [`leds.cpp`](code/src/leds.cpp) |
| **Electrical** | Chose the parts and wired two addressable LED strips and the display to one 5 V supply, with a capacitor on the LED power and a resistor on each data line. The firmware caps the LEDs at 3 A. | [Wiring](#wiring), [`ledtest`](code/src/ledtest) |
| **Mechanical** | Modelled the whole assembly in Fusion 360. The base and case are split into three printed parts each and lined up with dowels, and the aluminium and acrylic are drawn as flat parts for cutting. | [`hardware`](hardware/README.md), [Assembly guide](docs/assembly-guide.md) |
| **Product design** | Designed the look, the screens and the light animations, plus stencils for painting the field. It sets up on its own screen, needs no app, and can delay itself to match your TV. | [Features](#features), [Owner's guide](docs/print/user-manual.pdf) |

The interesting problems were where these meet:

- **Lights that match the paint.** The LEDs are evenly spaced, but the yard lines are painted by hand. An on-screen calibration tool maps each 10-yard line to its nearest LED, so the first-down marker lands in the right place.
- **Big data on a small chip.** The ESP32 has very little memory, so the game data is filtered as it arrives and only the fields the display needs are kept.
- **Updates that can't spoil a game.** The display updates itself overnight, and only when no game of yours is on or about to kick off.

## Features

- **Home screen:** the next 4 games in kickoff order, with a big countdown to the first. Your favourites (up to 5: teams, the College Football Playoff or the NFL playoffs) and any games you've picked share one list, so whatever is soonest is what you see. A favourite with nothing coming up isn't shown until its next game is scheduled.
- **Picked games:** tap **Add game** on the home screen for every NFL and college game over the next 3 days, tick up to 10, and tap Done. They count down and show live like a favourite's game. Untick one to remove it. If one clashes with another game, the display asks which to show. Each one is removed by itself once it's over.
- **Game day:** for the last 30 minutes before the next kickoff, a countdown with marquee lights and a ticker of the preview, the betting line, the moneyline and how the odds have moved, ESPN's win predictor, recent form, injury reports and team news headlines.
- **Kickoff show:** games rarely start right on time, so when the countdown hits zero the display puts on a show until the first play.
  - A map of the US with a pin for each team, a flight to where the game is, and a zoom in on the city.
  - A welcome to the stadium, then the national anthem with a waving flag, the words, a flyover and a bald eagle. The stands turn red, white and blue.
  - Cards on the stadium, the weather, each team's key players, the season so far, recent form, the prediction and the odds, until the ball is kicked.
  - If kickoff is delayed it says so, and if the game moves to a new time the countdown comes back. Tap to skip a scene.
- **Live game mode:** takes over at the first play of a favourite's or a picked game.
  - Shows the score, the clock, down and distance, and timeouts.
  - Explains stoppages in big text, e.g. "TIMEOUT IOWA".
  - Runs animations for touchdowns, field goals, interceptions, sacks and wins.
- **Betting odds:** the spread and over/under from ESPN, on the home screen, in the Add game list and before kickoff. While play is stopped, at halftime and at the end, the display says who's covering the spread and how the points compare with the over/under, and calls out an upset.
- **Field LEDs:** a yellow first-down LED and a blue line-of-scrimmage LED on each sideline, which slide as the ball moves.
  - Big plays replay the drive up the field.
  - When there's no game, the field glows dimly.
- **Stand LEDs:** light up in the team colours, in time with the screen animations. When there's no game they glow a faint white to light the inside of the display.
- **TV delay:** holds the display back so it doesn't spoil what you see on TV.
- **Off-season:** when none of your teams plays for weeks, a countdown to the new season, team news (the draft, signings, transfers) and lore, with the stand LEDs as a calendar: one LED per day to go.
- **No Wi-Fi badge:** shows when the connection drops, and everything refreshes when it's back.
- **Night mode:** overnight (11 PM to 6 AM by default), when no game is on, the stadium lights go off or to a faint glow and the screen dims. Games still show as normal. Tap the screen to wake it.
- **Over-the-air updates:** the display installs new releases from this repo by itself overnight.

## Parts

![Every part laid out flat](docs/images/all-parts.jpg)

### Electronics

| Part | Notes |
| --- | --- |
| Hosyond 4.0" 320×480 ESP32-32E display (LCDWiki E32R40T) | ST7796S screen and XPT2046 resistive touch, with an ESP32 built in. [Pinout](https://www.lcdwiki.com/4.0inch_ESP32-32E_Display) |
| 2 × BTF-Lighting FCOB WS2812B addressable LED strip, 180 LEDs | One for the field (cut to about 140 LEDs to fit around the sidelines) and one for the stands |
| 1 × 5 V, 10 A power block | Powers the display and both LED strips. Its plug must fit your power socket |
| 1 × capacitor | For the LED power supply |
| 2 × resistors | One on each LED strip's data line |
| Spare wire | Connecting the strips to the board and power |

### Build materials

| Part | Used for |
| --- | --- |
| White PETG printer filament | The 3D-printed base and case (`hardware/v1/base-and-case.3mf`) and the paint stencils (`hardware/shared/stencils.3mf`) |
| Yellow PETG printer filament | The yellow printed parts |
| White spray paint | Field lines and numbers |
| Spray paint in an end-zone colour | End zones |
| Two-part clear 5-minute epoxy | Gluing the build together |

The aluminium and clear acrylic parts are cut by [SendCutSend](https://sendcutsend.com/) from the drawings in `hardware/v1/cut-parts/`.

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

The field strip starts in the top-right corner of the field and runs clockwise. The firmware limits the LEDs to 3 A at 5 V. Power everything from a 5 V, 10 A power block.

## Hardware files

This page and the assembly guide describe **v1**, the version in the photos. **v2** swaps the LED strip and loose wiring around the field for one circuit board. It hasn't been built yet. See [`hardware`](hardware/README.md) for what's different.

| File | What it is |
| --- | --- |
| `hardware/v1/base-and-case.3mf` | v1 base and case, ready to print |
| `hardware/v1/step/`, `hardware/v2/step/` | Base and case pieces as STEP files |
| `hardware/v1/full-model.step`, `hardware/v2/full-model.step` | Full model of the stadium |
| `hardware/v2/base-and-case.3mf` | v2 base and case, ready to print |
| `hardware/v2/light-board/` | v2 circuit board, with its order files |
| `hardware/v2/turf-print/` | Artwork for printed turf |
| `hardware/shared/step/` | Goalposts, dowels, desk brackets and stencils as STEP files |
| `hardware/shared/stencils.3mf` | Stencils for painting the field |
| `hardware/v1/cut-parts/`, `hardware/v2/cut-parts/` | DXF drawings of the flat parts for cutting: aluminium edges, sides and top, the acrylic lid, and the stands |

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
3. Pick up to 5 favourites.

Then go to **Settings → Developer settings → Field LEDs** and line the LEDs up with your field:

- **Strip corners:** the first and last LED on each side of the field.
- **Yard lines:** which LED sits at each goal line and each 10-yard line, so the markers match the painted grass.

### Settings

| Setting | What it does |
| --- | --- |
| Name | What this display is called, here and online. Its chip ID is next to it |
| Change teams | Your favourite teams |
| Add game | Tick or untick individual games over the next 3 days, even while one is on |
| Wi-Fi network | Which network the display connects to |
| Time zone | Used for kickoff times and countdowns |
| TV delay | Holds the display back to match your TV |
| Screen & night | Screen brightness, and night mode: hours, stadium lights (off or faint) and the screen overnight |
| Software update | Shows the version, checks for updates and installs them |
| Developer settings | Touch calibration, field LED calibration, previews of every animation, clearing the logo cache, and flipping the screen 180° |

All settings are kept through updates.

### Looking after a display from afar

Each display keeps a document in a [Firestore](https://firebase.google.com/docs/firestore) database (collection `units`), so its owner can be helped without being there. Open it in the Firebase console and edit:

| Field | What to type |
| --- | --- |
| `name` | Up to 20 characters |
| `teams` | A list, in order: `NFL: Chiefs`, `College: Texas A&M`, `CFP`, `NFL Playoffs` |
| `games` | A list. `College: USC` or `NFL: BUF` adds that team's next game, or the one it's playing now. Use the short name shown with the game (`MISS`, `KC`) or the usual name (`Ole Miss`, `Chiefs`). Add `, show first` to put it ahead of the favourite teams when both are on |
| `settings` | Time zone, TV delay (seconds), brightness, and night mode |

The display looks for edits when it starts and at :00, :15, :30 and :45. It then writes back each team and game in full, and `message` says `OK` or what it couldn't understand. Changes made on the display are saved within seconds. If the same thing was changed in both places, the display's version is kept.

It also reports its version, chip ID, when it was last online and its free picture space. It never sends the Wi-Fi name or password. Each display signs in by itself, and [the rules](code/tools/firestore.rules) only let it reach its own document.

**Building your own?** Put your own project in [cloud_config.h](code/src/cloud_config.h) (Firestore, with anonymous sign-in turned on and those rules), or set the key to `""` to turn this off. Otherwise your display reports to mine.

## Updates

The display checks this repo's latest GitHub release every hour overnight, 15 minutes after it's plugged in, and at least once a day. It installs a new version at the first quiet moment overnight (1 to 6 am local time), when nothing it's showing is on or kicks off in the next 3 hours. If the nights are busy, for example outside the US where games are on overnight, it installs at the first quiet moment once the update has waited a day. You can also check by hand in **Settings → Software update**.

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
| [`code/simulator/`](code/simulator/README.md) | Runs the display in a window on a Mac, with clicks as touches: no board needed |
| `pio run -e ledtest -t upload` | A separate test firmware that cycles both LED strips through colours |

## Credits

Scores and team data come from ESPN's public website data. This project isn't affiliated with ESPN, the NFL, the NCAA or any team. Team logos are downloaded by the display and aren't stored in this repo.
