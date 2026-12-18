#!/usr/bin/env python3
"""Top Gear 2, widescreen with camera smoothing: no grass or clouds in a strip at the top of the
screen.

The game draws its scenery and sky layers as they are, starting at the top row of their maps.
When the smoothed camera moves the picture down, the rows above the game's top row went on with
the bottom of the maps (grass, clouds); now they show the top rows again, upside down.
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import read_ppm

FIRST, LAST = 2240, 2300  # in country0B_race00.txt, over a crest


def green_top(pic):
    """Pixels in the top 14 rows that are clearly green."""
    w, _, px = pic
    n = 0
    for i in range(0, w * 14 * 3, 3):
        r, g, b = px[i], px[i + 1], px[i + 2]
        n += g > r + 40 and g > b + 40
    return n


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, "country0B_race00.txt")) as f, open(script, "w") as out:
            out.write("0 smooth on\n0 wide 64\n" + f.read())
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST), "--input", script,
                        "--shots-every", "1", "--shots-dir", d, "--shots-from", str(FIRST)],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=dict(os.environ, TG_CAMERA="1"))
        bad = []
        for n in range(FIRST, LAST + 1):
            g = green_top(read_ppm(os.path.join(d, f"frame{n:06d}.ppm")))
            if g > 200:
                bad.append((n, g))
    if bad:
        print(f"FAIL: grass at the top of the screen (frame, pixels) {bad[:8]}")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
