#!/usr/bin/env python3
"""Top Gear 3000, one player's view alone (a network race), 4:3: every frame a new picture.

The sky over a hill is drawn from a line state kept from an earlier frame, which carried that
frame's parity: the lines after it went to the other half of the picture buffer, and every other
frame showed an old picture (the road jumping back and forth).
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import read_ppm

FIRST, LAST = 7880, 7930  # in race_2p.txt, over a hill


def small(pic):
    """The picture in 16x16 blocks of grey."""
    w, h, px = pic
    out = []
    for by in range(0, h - 15, 16):
        for bx in range(0, w - 15, 16):
            s = 0
            for y in range(by, by + 16, 4):
                for x in range(bx, bx + 16, 4):
                    i = (y * w + x) * 3
                    s += px[i] + px[i + 1] + px[i + 2]
            out.append(s / 48)
    return out


def diff(a, b):
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, "race_2p.txt")) as f, open(script, "w") as out:
            out.write("0 smooth on\n0 wide 0\n" + f.read())
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST + 1), "--input", script,
                        "--shots-every", "1", "--shots-dir", d, "--shots-from", str(FIRST)],
                       check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, TG_SOLO="1i"))
        pics = [small(read_ppm(os.path.join(d, f"frame{n:06d}.ppm"))) for n in range(FIRST, LAST + 1)]
    back = [FIRST + i + 1 for i in range(len(pics) - 2)
            if diff(pics[i + 1], pics[i + 2]) > 5 and diff(pics[i], pics[i + 2]) < diff(pics[i + 1], pics[i + 2]) * 0.4]
    if back:
        print(f"FAIL: an old picture shown at frames {back[:8]}")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
