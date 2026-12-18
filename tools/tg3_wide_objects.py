#!/usr/bin/env python3
"""Top Gear 3000, one player, widescreen: the far trees show as on the old screen.

The DSP-4 chip keeps the SNES's limits: 128 sprites in all and about 33 on each line. The
wider window let the side areas' objects take that room, so far objects in the middle went
missing or came out in part. In widescreen the chip now leaves the side areas' sprites out
of the line budgets and the sprites past the 128th go into extra OAM entries (lakesnes
dsp4.c, port3/dsp_objects.c, ppu.c).

Runs the first race to the open stretch at 0'26" in 4:3 and with `wide 64`, steering on
its own, and counts in each picture the dark pixels (the trees' outlines and trunks) of the
4:3 view that the middle of the wide view lacks. Without the fix: up to about 160 a frame.
"""

import argparse
import os
import subprocess
import sys
import tempfile

FIRST, LAST = 6630, 6700  # the stretch of capture 48 (tp4droid-release/capturas-tg3-teste12)
MARGIN = 64
ROWS = (88, 198)    # the view between the course map and the speedometer
COLS = (8, 230)     # of the old screen: not its masked first column nor the gauge
DARK = 150          # r + g + b below this: an outline or trunk
LIMIT = 20          # dark pixels a frame may lack (sprites ordered by depth differ a little)


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    parts, pos = [], 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            while data[pos:pos + 1] not in (b"\n", b""):
                pos += 1
            continue
        start = pos
        while not data[pos:pos + 1].isspace():
            pos += 1
        parts.append(data[start:pos])
    w, h = int(parts[1]), int(parts[2])
    return w, h, data[pos + 1:]


def dark(pixels, w, x, y):
    i = (y * w + x) * 3
    return pixels[i] + pixels[i + 1] + pixels[i + 2] < DARK


def run(args, d, name, extra):
    script = os.path.join(d, name + ".txt")
    with open(os.path.join(args.inputs, "first_race.txt")) as f, open(script, "w") as out:
        out.write(extra + f.read())
    shots = os.path.join(d, name)
    os.mkdir(shots)
    env = dict(os.environ, TG_AUTOSTEER="5400", TG_AUTOSTEER_BAND="30")
    subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST), "--input", script,
                    "--shots-every", "1", "--shots-from", str(FIRST), "--shots-dir", shots],
                   check=True, capture_output=True, env=env)
    return shots


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        narrow = run(args, d, "narrow", "")
        wide = run(args, d, "wide", f"0 wide {MARGIN}\n")
        worst, bad = (0, 0), 0
        for frame in range(FIRST, LAST + 1):
            name = f"frame{frame:06d}.ppm"
            nw, _, n = read_ppm(os.path.join(narrow, name))
            ww, _, wpix = read_ppm(os.path.join(wide, name))
            if ww != nw + 2 * MARGIN:
                print(f"FAIL: the wide picture is {ww} pixels wide, not {nw + 2 * MARGIN}")
                return 1
            lacking = 0
            for y in range(*ROWS):
                for x in range(*COLS):
                    if dark(n, nw, x, y) and not dark(wpix, ww, x + MARGIN, y):
                        lacking += 1
            if lacking > LIMIT:
                bad += 1
            worst = max(worst, (lacking, frame))
    if bad:
        print(f"FAIL: {bad} frames of {LAST - FIRST + 1} lack far trees in widescreen "
              f"(the most: {worst[0]} dark pixels, frame {worst[1]})")
        return 1
    print(f"ok (the most lacking: {worst[0]} dark pixels, frame {worst[1]})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
