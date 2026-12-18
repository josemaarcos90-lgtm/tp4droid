#!/usr/bin/env python3
"""Top Gear 2, a network race with one player's view alone: the view is drawn like the
1-player race, and the race itself does not change.

The view used to be the half of the split screen, stretched or with the sky drawn above it:
objects were cut at the old line between the halves, and trees came out over the road and the
HUD. Now each picture's 1-player view is worked out by the game's own code on a copy of its
state (port2/solo_view.c), and the PPU draws the lines from the register writes it gives.

1. In 1-player races (4:3 and widescreen 42), TG_SOLO_CHECK makes that same pass for each
   picture and checks it against what the game draws: every line's PPU state (the HDMA and
   raster writes, the window edges on the wider screen) and the sprite list must be the
   game's. One picture before the start may differ by a pixel of the road's scroll.
2. In race_2p with each device's settings, at a high frame rate (player 1, the host:
   widescreen 42; player 2, the guest: 4:3 with the rival's window), every race picture is
   drawn as the 1-player view, and the console's memory at the end is the same as in the race
   without the view alone.
3. Player 2's view near frame 8000 of race_2p, where player 1's red car is a little ahead on
   the left: no red in the sky there. The 1-player view's list of road segments is longer
   than player 2's room for it, and it used to run over its own start: the car near player 2
   was drawn up in the sky (4 pictures of 102).
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from tg2_wide_views import read_ppm

SOLO_FRAMES = 8000   # first_race.txt: the start and most of the first laps
TWO_FRAMES = 14000   # race_2p.txt
MOST_BAD = 1         # pictures of a 1-player race that may differ (the one before the start)
LEAST_DRAWN = 11000  # pictures of race_2p drawn as the 1-player view (12,000 with the fix; none without)
SKY_FROM, SKY_LAST, SKY_EVERY = 7900, 8100, 4
SKY_ROWS, SKY_COLS = range(56, 93), range(66, 101)  # the sky right of the HUD's left panel


def run(args, d, name, script, frames, env, dump=None, shots=None):
    path = os.path.join(d, name + ".txt")
    with open(path, "w") as f:
        f.write(script)
    cmd = [args.bin, "--rom", args.rom, "--port", "native", "--frames", str(frames), "--input", path,
           "--interp-steps", "2"]
    if dump:
        cmd += ["--dump-wram", os.path.join(d, dump)]
    if shots:
        os.makedirs(shots)
        cmd += ["--shots-every", str(SKY_EVERY), "--shots-from", str(SKY_FROM), "--shots-dir", shots]
    p = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
                       env=dict(os.environ, **env), check=True)
    return p.stderr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--rom", required=True)
    ap.add_argument("--inputs", required=True)
    args = ap.parse_args()
    first = open(os.path.join(args.inputs, "first_race.txt")).read()
    two = open(os.path.join(args.inputs, "race_2p.txt")).read()
    ok = True
    with tempfile.TemporaryDirectory() as d, ThreadPoolExecutor(5) as pool:
        solo = {w: pool.submit(run, args, d, "solo%d" % w, "0 wide %d\n" % w + first, SOLO_FRAMES,
                               {"TG_SOLO_CHECK": "1"}) for w in (0, 42)}
        views = {v: pool.submit(run, args, d, "two" + v, "0 wide %d\n" % w + two, TWO_FRAMES,
                                {"TG_SOLO_CHECK": "1", "TG_SOLO": v}, "ram" + v)
                 for v, w in (("1", 42), ("2i", 0))}
        sky_dir = os.path.join(d, "sky")
        sky = pool.submit(run, args, d, "sky", "0 wide 0\n" + two, SKY_LAST, {"TG_SOLO": "2i"}, None, sky_dir)
        plain = {w: pool.submit(run, args, d, "plain%d" % w, "0 wide %d\n" % w + two, TWO_FRAMES, {}, "plain%d" % w)
                 for w in (0, 42)}
        for w, job in solo.items():
            lines = re.findall(r"solo check: frames (\d+) missed (\d+) bad (\d+) \(lines (\d+), sprite lists (\d+)\)",
                               job.result())
            if not lines:
                print("1-player race, wide %d: no check made" % w)
                ok = False
                continue
            frames, missed, bad, rows, lists = map(int, lines[-1])
            print("1-player race, wide %d: %d pictures, %d not found, %d differ (%d lines), %d sprite lists differ"
                  % (w, frames, missed, bad, rows, lists))
            ok &= missed == 0 and bad <= MOST_BAD and lists == 0
        for v, job in views.items():
            drawn = re.findall(r"solo drawn: (\d+)", job.result())
            n = int(drawn[-1]) if drawn else 0
            print("race_2p, view %s: %d pictures drawn as the 1-player view" % (v, n))
            ok &= n >= LEAST_DRAWN
        for job in plain.values():
            job.result()
        for v, w in (("1", 42), ("2i", 0)):
            same = open(os.path.join(d, "ram" + v), "rb").read() == open(os.path.join(d, "plain%d" % w), "rb").read()
            print("race_2p, view %s: memory at the end %s" % (v, "the same" if same else "DIFFERENT"))
            ok &= same
        sky.result()
        pics = red = 0
        for name in sorted(os.listdir(sky_dir)):
            if "inset" in name:
                continue
            w, _, px = read_ppm(os.path.join(sky_dir, name))
            pics += 1
            red += any(px[(y * w + x) * 3] > px[(y * w + x) * 3 + 1] + 60 for y in SKY_ROWS for x in SKY_COLS)
        print("race_2p, view 2: %d of %d pictures with red in the sky near player 2" % (red, pics))
        ok &= pics > 0 and red == 0
    print("OK" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
