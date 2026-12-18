#!/usr/bin/env python3
"""Top Gear, full view in widescreen at 120 fps, on Los Angeles (USA, race 2): the horizon.

--check flyover: in the flight before the start, the grass above the road is one green. The
    black scenery rows at the view's top were filled from the first row below them, as over a
    hill, though the game's added colour had made them that same green: a band of darker grass
    went on and off.
--check crest: at 2 s, up the first hill, no black lines between the hills and the grass (in the
    pictures in between, up to 11). The sky the full view kept was the grass of the flight, so
    the hill's rows were drawn as road; and the pictures in between put the scenery at a place
    between the two frames, over the road of the frame after.
--check hills: at 14 s, over the next crest, the hills don't jump (from 38 rows tall to 19 as
    the sky came back), and each picture in between lies between the two frames around it
    (before, a step further, ahead of the frame after).
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import read_ppm

CHECKS = {"flyover": (3615, 3720), "crest": (4155, 4180), "hills": (4965, 5025)}
COURSE = ",".join(f"{n}:1F06:1" for n in range(2300, 2561))  # Los Angeles


def pictures(d, first, last):
    """The pictures in the order they are shown: frameN_1 comes between N-1 and N."""
    out = []
    for n in range(first, last + 1):
        if n > first:
            out.append((f"{n}_1", read_ppm(os.path.join(d, f"frame{n:06d}_1.ppm"))))
        out.append((str(n), read_ppm(os.path.join(d, f"frame{n:06d}.ppm"))))
    return out


def column(pic, x0=20):
    w, h, px = pic
    x = (w - 256) // 2 + x0
    return [tuple(px[(y * w + x) * 3:(y * w + x) * 3 + 3]) for y in range(h)]


def black_rows(pic):
    """Rows (8 to 199) black across most of the middle."""
    w, h, px = pic
    m = (w - 256) // 2
    rows = []
    for y in range(8, 200):
        black = 0
        for x in range(m + 8, m + 248, 2):
            i = (y * w + x) * 3
            black += px[i] < 16 and px[i + 1] < 16 and px[i + 2] < 16
        if black >= 100:
            rows.append(y)
    return rows


def flyover(pics):
    bad = []
    for name, pic in pics:
        runs = []
        prev = None
        for c in column(pic):
            if c != prev:
                runs.append(0)
                prev = c
            runs[-1] += 1
        if len(runs) > 2 and runs[1] >= 16:  # under the first green, another for 16 rows
            bad.append((name, runs[0], runs[1]))
    return bad


def crest(pics):
    return [(name, rows[0], len(rows)) for name, pic in pics if (rows := black_rows(pic))]


def hills(pics):
    """The hills' band (from the sky's bottom to the grass) and the grass's top, down column 20."""
    bad = []
    last = None
    for name, pic in pics:
        col = column(pic)
        grass = next((y for y, (r, g, b) in enumerate(col) if g > 0x50 and r < 0x20 and b < 0x20), None)
        sky = [y for y, (r, g, b) in enumerate(col[:grass or 0]) if b > 0xc0]
        if grass is None:
            last = None
            continue
        band = grass - (sky[-1] + 1 if sky else 0)
        if last is not None:
            if abs(band - last[1]) > 4:
                bad.append((name, "hills", last[1], band))
            if grass < last[2] - 1:
                bad.append((name, "back up", last[2], grass))
        last = (name, band, grass)
    return bad


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    p.add_argument("--check", required=True, choices=sorted(CHECKS))
    args = p.parse_args()
    first, last = CHECKS[args.check]
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, "la_1p.txt")) as f, open(script, "w") as out:
            out.write("0 smooth on\n0 fullview on\n0 wide 64\n" + f.read())
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(last), "--input", script,
                        "--interp-steps", "2", "--shots-every", "1", "--shots-dir", d, "--shots-from", str(first)],
                       check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, TG_POKE=COURSE))
        bad = globals()[args.check](pictures(d, first, last))
    if bad:
        print(f"FAIL ({len(bad)}): {bad[:8]}")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
