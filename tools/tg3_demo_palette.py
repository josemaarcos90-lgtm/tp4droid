#!/usr/bin/env python3
"""Top Gear 3000, the attract demo for four after a race, in native mode: the right colours.

The race's line interrupt for the top half's road colours waits (WAI) for the end of its line.
Started late in that line, it waited past its interrupt until the NMI, which left the DMA's
size at 0: 64 KiB of the road colours went into the palette, and the picture stayed blue
until the next track (src/port3/irq_wait.c).
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import read_ppm

FIRST, LAST, EVERY = 15500, 20500, 100  # the demo after first_race.txt, past where it went blue


def blue(pic):
    """The share of the picture in strong blue (the wrong palette's sky, road and cars)."""
    w, h, px = pic
    n = 0
    for i in range(0, w * h * 3, 3):
        r, g, b = px[i], px[i + 1], px[i + 2]
        if b >= 100 and b > 2 * (r + g):
            n += 1
    return n / (w * h)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, "first_race.txt")) as f, open(script, "w") as out:
            out.write(f.read().rstrip("\n") + "\n15400 1 -\n")
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST), "--input", script,
                        "--shots-every", str(EVERY), "--shots-dir", d, "--shots-from", str(FIRST)],
                       check=True, stdout=subprocess.DEVNULL)
        bad = []
        for n in range(FIRST, LAST + 1, EVERY):
            share = blue(read_ppm(os.path.join(d, f"frame{n:06d}.ppm")))
            if share > 0.1:
                bad.append((n, round(share, 2)))
    if bad:
        print(f"FAIL: wrong palette (share of strong blue) at {bad[:8]}")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
