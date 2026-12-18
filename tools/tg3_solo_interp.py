#!/usr/bin/env python3
"""Top Gear 3000, a network race with player 2's view alone, at a high frame rate: the pictures
between frames keep the player's own car whole.

With one view the race is still the 2-player race: each half of the game's sprite lists also
holds pieces of the other half, with the same identities. The pictures between frames matched
pieces by identity as if there were one view, and drew them with the earlier picture's art: the
car came apart, trees and signs in blocks.

Checks the car's box (4:3): a picture between two frames may only show there what one of them
shows, where the two agree.
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import read_ppm

FIRST, LAST = 7900, 7960  # in race_2p.txt, player 2 driving behind a car
BOX = (90, 175, 170, 215)  # x0, y0, x1, y1: the player's car
MOST = 800  # pixels in the box unlike both frames where they agree (with the fix: about 300 at most)


def made_up(a, b, i):
    """Pixels in BOX where a and b agree and i shows something else."""
    w = a[0]
    n = 0
    x0, y0, x1, y1 = BOX
    for y in range(y0, y1):
        for x in range(x0, x1):
            k = (y * w + x) * 3
            pa, pb, pi = a[2][k:k + 3], b[2][k:k + 3], i[2][k:k + 3]
            if pa == pb and pi != pa:
                n += 1
    return n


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
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST), "--input", script,
                        "--interp-steps", "2", "--shots-every", "1", "--shots-dir", d, "--shots-from", str(FIRST - 1)],
                       check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, TG_NET="1", TG_SOLO="2i"))
        bad = []
        for n in range(FIRST, LAST + 1):
            between = os.path.join(d, f"frame{n:06d}_1.ppm")
            if not os.path.exists(between):
                continue
            k = made_up(read_ppm(os.path.join(d, f"frame{n - 1:06d}.ppm")), read_ppm(os.path.join(d, f"frame{n:06d}.ppm")),
                        read_ppm(between))
            if k > MOST:
                bad.append((n, k))
    if bad:
        print(f"FAIL: the car comes apart between frames {bad[:8]}")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
