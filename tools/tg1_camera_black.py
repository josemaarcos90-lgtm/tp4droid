#!/usr/bin/env python3
"""Top Gear, full view in widescreen with camera smoothing, over Scandinavia's hills: no black band
between the scenery and the hill.

Over a hill, the scenery's lowest rows reach the game's border above the view, or the view's top
rows. The game gives them their colours only where they meet the road, so drawn there they came
out as a black band, shown for seconds while the smoothed camera caught up.
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import read_ppm

FIRST, LAST = 7645, 7815  # in country_scandinavia.txt, over the hills (the race in C from NATIVE on)
NATIVE = 6502


def black_band(pic):
    """The first of 3 rows in a row (30 to 199) that are black across most of the middle, or None."""
    w, h, px = pic
    m = (w - 256) // 2
    run = 0
    for y in range(30, 200):
        black = 0
        for x in range(m + 8, m + 248):
            i = (y * w + x) * 3
            black += px[i] == 0 and px[i + 1] == 0 and px[i + 2] == 0
        run = run + 1 if black >= 200 else 0
        if run == 3:
            return y - 2
    return None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, "country_scandinavia.txt")) as f, open(script, "w") as out:
            out.write("0 smooth on\n0 fullview on\n0 wide 64\n" + f.read())
        subprocess.run([args.bin, "--rom", args.rom, "--port", "off", "--native-from", str(NATIVE), "--frames", str(LAST),
                        "--input", script, "--shots-every", "1", "--shots-dir", d, "--shots-from", str(FIRST)],
                       check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, TG_CAMERA="1"))
        bad = []
        for n in range(FIRST, LAST + 1):
            y = black_band(read_ppm(os.path.join(d, f"frame{n:06d}.ppm")))
            if y is not None:
                bad.append((n, y))
    if bad:
        print(f"FAIL: a black band (frame, row) {bad[:8]}")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
