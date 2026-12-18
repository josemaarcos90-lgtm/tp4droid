#!/usr/bin/env python3
"""The race paused (Top Gear 2 and 3000): its picture must stay as it was, only with the words on it.

Paused, one player's view alone (a network race) went back to its half of the screen in Top Gear 2
and to the split screen in Top Gear 3000, side by side went back to one over the other, and Top
Gear 3000's wide picture to the narrow one.
"""

import argparse
import os
import subprocess
import sys
import tempfile

from tg2_wide_views import pixel, read_ppm

# The pause starts some frames before the second picture, the first is from just before it.
CASES = {
    "2": [("pause_2p.txt", None, 3098, 3130, solo, wide, side)
          for solo, wide, side in (("1i", 0, 0), ("2i", 0, 0), ("1", 64, 0), ("2", 64, 0), (None, 64, 1))],
    "3": [("race_2p.txt", 7000, 6999, 7040, solo, wide, 0) for solo, wide in (("1i", 0), ("2i", 0), ("1", 64), (None, 64))] +
         [("steer_race.txt", 6600, 6599, 6640, None, 64, 0)],
}


def shot(args, game, name, press, frame, solo, wide, side, d):
    script = os.path.join(d, "input.txt")
    with open(os.path.join(args.inputs, name)) as f, open(script, "w") as out:
        out.write(f"0 smooth on\n0 wide {wide}\n" + ("0 sidebyside on\n" if side else ""))
        for line in f:
            if press and line[:1].isdigit() and int(line.split()[0]) >= press:
                break
            out.write(line)
        if press:
            out.write(f"{press} 1 START\n{press + 12} 1 -\n")
    subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(frame[1] + 1), "--input", script,
                    "--shots-every", "1", "--shots-dir", d, "--shots-from", str(frame[0])],
                   check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, **({"TG_SOLO": solo} if solo else {})))
    return [read_ppm(os.path.join(d, f"frame{n:06d}.ppm")) for n in frame]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--rom", required=True)
    ap.add_argument("--inputs", required=True, help="the game's folder in tests/inputs")
    ap.add_argument("--game", required=True, choices=CASES)
    args = ap.parse_args()
    bad = 0
    for name, press, before, paused, solo, wide, side in CASES[args.game]:
        with tempfile.TemporaryDirectory() as d:
            a, b = shot(args, args.game, name, press, (before, paused), solo, wide, side, d)
        points = [(x, y) for y in range(4, a[1] - 4, 3) for x in range(2, a[0], 3)]
        moved = sum(max(abs(p - q) for p, q in zip(pixel(a, *at), pixel(b, *at))) > 40 for at in points) / len(points)
        ok = a[:2] == b[:2] and moved < 0.25
        print(f"{name}, view {solo or 'both'}, {wide} wide{', side by side' if side else ''}: {moved:.0%} of the picture changed{'' if ok else '  WRONG'}")
        bad += not ok
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
