#!/usr/bin/env python3
"""Drive the display over USB serial (the board must be running the firmware).

    python3 tools/screen.py shot out.png              # screenshot -> PNG
    python3 tools/screen.py demo 3                    # play preview scene 3
    python3 tools/screen.py tap 240 160               # simulate a tap
    python3 tools/screen.py demo 3 wait 12 shot td.png  # chain commands

Scenes: 0 kickoff, 1 live midfield, 2 red zone (tap: opponent TD), 3 touchdown (+ CANES),
4 field goal, 5 pick six, 6 interception + turnover chain, 7 interception
(no lore), 8 sack/fumble/block, 9 safety + 2-pt, 10 Miami first down,
11 opponent 3rd down, 12 4th quarter, 13 halftime, 14 final + roundup,
15 game day Miami, 16 Coogs touchdown + paws up, 17 game day Coogs, 18 game day Texans,
19 Texans welcome/TD/sack/win, 20 other banners, 21 loading screens (tap through), 22 turnover on downs, 23 colour clashes + stoppages.
A scene holds its last screen until tapped ("tap 1 1").

Needs pyserial. PlatformIO's Python already has it:
    ~/.platformio/penv/bin/python tools/screen.py shot out.png
Close the PlatformIO serial monitor first (only one program can use the port).
Opening the port restarts the board, so start with e.g. "wait 25" to let it boot.
"""
import glob
import struct
import sys
import time
import zlib

import serial

BAUD = 115200


def find_port():
    ports = glob.glob("/dev/cu.usbserial-*") + glob.glob("/dev/ttyUSB*")
    if not ports:
        sys.exit("No board found (looked for /dev/cu.usbserial-* and /dev/ttyUSB*)")
    return ports[0]


def open_port(port):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, BAUD, 1
    s.dtr = s.rts = False  # don't reset the ESP32 when opening
    s.open()
    return s


def write_png(path, w, h, rgb):
    raw = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def screenshot(s, path):
    s.reset_input_buffer()
    s.write(b"shot\n")
    deadline = time.time() + 15
    while True:
        line = s.readline().decode(errors="replace").strip()
        if line.startswith("SHOT "):
            break
        if time.time() > deadline:
            sys.exit("No screenshot reply (is the firmware running?)")
    _, w, h = line.split()
    w, h = int(w), int(h)
    rgb = bytearray()
    total = w * h
    s.timeout = 5
    while len(rgb) < total * 3:
        run = s.read(3)
        if len(run) < 3:
            sys.exit("Screenshot data stopped early")
        n, c = run[0], (run[1] << 8) | run[2]
        c = ((c & 0xFF) << 8) | (c >> 8)  # readRect returns byte-swapped RGB565
        r, g, b = (c >> 11) << 3, ((c >> 5) & 0x3F) << 2, (c & 0x1F) << 3
        rgb += bytes((r | r >> 5, g | g >> 6, b | b >> 5)) * n
    s.timeout = 1
    write_png(path, w, h, bytes(rgb))
    print(f"saved {path} ({w}x{h})")


def main(args):
    s = open_port(find_port())
    time.sleep(0.2)
    i = 0
    while i < len(args):
        cmd = args[i]
        if cmd == "shot":
            screenshot(s, args[i + 1])
            i += 2
        elif cmd == "tap":
            s.write(f"tap {args[i + 1]} {args[i + 2]}\n".encode())
            i += 3
        elif cmd == "demo":
            s.write(f"demo {args[i + 1]}\n".encode())
            i += 2
        elif cmd == "wait":
            time.sleep(float(args[i + 1]))
            i += 2
        else:
            sys.exit(f"unknown command: {cmd}\n{__doc__}")
        time.sleep(0.3)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1:])
