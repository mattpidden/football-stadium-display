# Simulator

Runs the display in a window on a Mac. Click the screen as if you were touching it.

It's the real firmware from `code/src`, compiled for the Mac with the same graphics library. Only the hardware is pretend: the screen, touch panel, LED strips, Wi-Fi and storage. Change the firmware, start the simulator again, and you see the change.

## Start it

Double-click **`Simulator.command`**, or run this from the `code` folder:

```bash
make -C simulator run
```

It needs Apple's command line tools (`xcode-select --install`), and the firmware built once with PlatformIO so its libraries are there.

The first time, it behaves like a new display: pick a Wi-Fi network, a time zone and your teams. It remembers them after that.

## Trying things out

- **Schedules, scores and logos are real**, downloaded from ESPN.
- **Game animations:** gear icon > Developer > Preview screens.
- **Wi-Fi networks are made up.** "Home Wi-Fi" takes any password. "Wrong password test" and "Out of range test" always fail, so you can see those messages.

In the **Display** menu at the top of the screen:

| Menu item | What it does |
| --- | --- |
| Restart | Like unplugging it and plugging it back in |
| Wi-Fi router on | Untick it to lose the connection. The "NO WI-FI" badge appears after 10 seconds |
| Turned round on the desk | Turns the unit upside down, for checking Flip screen |
| Save a picture | Saves the window as a PNG |
| Start again as a new display | Erases the simulator's saved settings and shows first-time setup |

It also reports to Firestore like a real display, with the chip ID `5151AD000001`.

## What it can't tell you

- **Speed and memory.** A Mac is far faster and has far more memory. Slow drawing, slow downloads and running out of memory only show on a real board.
- **Exact light colours and brightness.** The lights show which LEDs are on and roughly what colour. The field strip is drawn with 140 LEDs, as in v1, and where the stand strip starts is a guess from the photos.
- **Updates.** Checking for updates works, but installing one stops with a message.

## For scripts

Type these in the terminal it runs in: `touch 240 160`, `picture out.png`, `wifi off`, `wifi on`, `turn`, `restart`. The firmware's own console commands work too, such as `demo 3` (while the preview menu is open). To keep a separate set of saved settings, run `build/simulator some-folder`. To make every download slower, like on the real board, start it with `SIM_SLOW=1200 build/simulator` (milliseconds).

Settings are kept in `data/`. Neither that nor `build/` is saved to git.
