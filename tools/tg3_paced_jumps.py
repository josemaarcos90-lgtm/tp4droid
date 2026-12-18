#!/usr/bin/env python3
"""Top Gear 3000 at 120 fps: no pieces of road edge in the grass in the pictures between.

The game shows a new picture every third frame. Before half way, a picture between is the
picture before, drawn with its art; the rows the game moves every frame go between the last
two frames. Where such a row jumped (the far road at a crest), it took the newer frame's
scroll whatever picture was being drawn, so a row of the new picture came out with the art of
the old: a short slanted dash of road edge floating in the grass, or a thin line with white
dashes right across the horizon (lakesnes ppu_full.c, blendPaced).

Runs the first race in widescreen at 120 fps, steering on its own, over two stretches: 0'26"
at the top of the long rise and 0'30" after the corner at the bottom left of the map. In each
picture between, counts:
- rows with a run of road edge (lavender) in the grass of the left half, with no asphalt
  near it on the row, that neither game frame around it has;
- rows of the horizon with a line of asphalt and three white dashes or more on it, left of
  the middle, where neither game frame has white on the rows around.
Without the fix: dashes in 7 pictures and the horizon line in 1.
"""

import argparse
import os
import subprocess
import sys
import tempfile

FIRST, LAST = 6600, 6930
MARGIN = 64
LAVENDER = (123, 123, 255)


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    parts, pos = [], 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        start = pos
        while not data[pos:pos + 1].isspace():
            pos += 1
        parts.append(data[start:pos])
    w = int(parts[1])
    pix = data[pos + 1:]
    return lambda x, y: tuple(pix[(y * w + x) * 3:(y * w + x) * 3 + 3])


def asphalt(c):
    return 55 < c[0] < 100 and 0 <= c[1] - c[0] < 15 and 0 <= c[2] - c[0] < 25


def white(c):
    return c[0] >= 220 and c[1] >= 220 and c[2] >= 220


def grass_dashes(p):
    """Rows (below the horizon, left half of the old screen) with a lavender run of 3 pixels
    or more and no asphalt within 10 pixels: an edge piece away from any road."""
    rows = 0
    for y in range(115, 160):
        run = 0
        for x in range(MARGIN + 8, MARGIN + 128):
            run = run + 1 if p(x, y) == LAVENDER else 0
            if run >= 3 and not any(asphalt(p(xx, y)) for xx in range(x - 12, min(x + 10, MARGIN + 256))):
                rows += 1
                break
    return rows


def white_runs(p, y):
    runs, inside = 0, False
    for x in range(0, MARGIN + 120):
        w = white(p(x, y))
        runs += w and not inside
        inside = w
    return runs


def horizon_lines(p, a, b):
    """Rows with a line of asphalt and three white dashes or more on it, left of the middle,
    where neither game frame has white on the rows around."""
    return sum(1 for y in range(95, 130)
               if white_runs(p, y) >= 3 and sum(asphalt(p(x, y)) for x in range(0, MARGIN + 120)) >= 40
               and all(white_runs(o, yy) == 0 for o in (a, b) for yy in range(y - 2, y + 3)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--rom", required=True)
    ap.add_argument("--inputs", required=True)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "race.txt")
        with open(os.path.join(args.inputs, "first_race.txt")) as f, open(script, "w") as out:
            out.write(f"0 wide {MARGIN}\n" + f.read())
        shots = os.path.join(d, "shots")
        os.mkdir(shots)
        env = dict(os.environ, TG_AUTOSTEER="5400", TG_AUTOSTEER_BAND="30")
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST + 1), "--input", script,
                        "--interp-steps", "2", "--shots-every", "1", "--shots-from", str(FIRST), "--shots-dir", shots],
                       check=True, capture_output=True, env=env)
        frame = lambda n, s="": read_ppm(os.path.join(shots, f"frame{n:06d}{s}.ppm"))
        dashes, lines = [], []
        for n in range(FIRST, LAST):
            a, b, m = frame(n), frame(n + 1), frame(n, "_1")
            g = grass_dashes(m)
            if g >= 3 and grass_dashes(a) < 3 and grass_dashes(b) < 3:
                dashes.append(n)
            if horizon_lines(m, a, b):
                lines.append(n)
    if dashes or lines:
        print(f"FAIL: pieces of road edge in the grass in the pictures after frames {dashes}, "
              f"a dashed line across the horizon after {lines}")
        return 1
    print(f"ok ({LAST - FIRST} pictures between, no dash in the grass nor line on the horizon)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
