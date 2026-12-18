#!/usr/bin/env python3
"""Top Gear 3000, a network race with one player's view alone: the view is drawn like the
1-player race, so a tall tree near the car shows whole, and the race itself does not change.

The view used to be the half of the split screen, with the sky drawn above it. The DSP-4 drops
what passes the top of the half, so trees close to the car came out cut flat across the middle
of the picture.

Runs race_2p with each device's settings, at a high frame rate:
  player 1 (host), widescreen 42;  player 2 (guest), 4:3, with the rival's window.
Counts tree tops cut flat (a run of tree pixels with sky right above it) in the sky, in the
frames and the pictures between them. Then checks that the console's memory at the end is the
same as in the race without the view alone.
"""

import argparse
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from tg2_wide_views import read_ppm

FIRST, LAST, EVERY = 6500, 8600, 2  # in race_2p.txt: tall trees close to each car
SKY = bytes((140, 165, 231))
TREE = {bytes(c) for c in ((0, 0, 0), (24, 74, 41), (41, 115, 66), (66, 156, 99), (90, 198, 140))}
ROWS = range(72, 150)  # the sky and the old line between the halves; below are cars and the ground
WIDE = 8  # a cut top is at least this wide; a tree's own top is a few pixels
MOST = 2  # with the fix, none (without it: about 30 for each player)
RUNS = (("1", "0 wide 42\n"), ("2i", "0 wide 0\n"))


def cut_tops(pic):
    """(row, x) of each run of tree pixels with sky above it and tree below it."""
    w, h, px = pic
    out = []
    for y in ROWS:
        above, above2 = px[(y - 1) * w * 3:y * w * 3], px[(y - 2) * w * 3:(y - 1) * w * 3]
        row, below = px[y * w * 3:(y + 1) * w * 3], px[(y + 1) * w * 3:(y + 2) * w * 3]
        if SKY * w == above:
            continue
        run = 0
        for x in range(w + 1):
            k = x * 3
            if (x < w and above[k:k + 3] == SKY and above2[k:k + 3] == SKY and row[k:k + 3] in TREE
                    and below[k:k + 3] in TREE):
                run += 1
                continue
            if run >= WIDE:
                out.append((y, x - run))
            run = 0
    return out


def race(args, d, solo, setting, shots, view=None):
    script = os.path.join(d, f"input{solo}{view or ''}.txt")
    with open(os.path.join(args.inputs, "race_2p.txt")) as f, open(script, "w") as out:
        out.write("0 smooth on\n" + setting + f.read())
    cmd = [args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST), "--input", script, "--interp-steps", "2"]
    if shots:
        cmd += ["--shots-every", str(EVERY), "--shots-dir", shots, "--shots-from", str(FIRST)]
        os.makedirs(shots)
    r = subprocess.run(cmd, capture_output=True, text=True, env=dict(os.environ, TG_NET="1", TG_SOLO=solo))
    if r.returncode != 0:
        raise RuntimeError(f"tg_headless failed ({solo}): {r.stderr[-500:]}")
    return next((line.split()[1] for line in r.stderr.splitlines() + r.stdout.splitlines()
                 if line.startswith("wram ")), None)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        with ThreadPoolExecutor(4) as pool:
            # The same race and settings without the view alone.
            plain = {solo: pool.submit(race, args, d, "0", setting, None, solo) for solo, setting in RUNS}
            views = {solo: pool.submit(race, args, d, solo, setting, os.path.join(d, solo)) for solo, setting in RUNS}
            plain, views = {s: v.result() for s, v in plain.items()}, {s: v.result() for s, v in views.items()}
        failed = False
        for solo, _ in RUNS:
            if views[solo] is None or views[solo] != plain[solo]:
                print(f"FAIL: the race changed with view {solo}: wram {views[solo]}, without the view {plain[solo]}")
                failed = True
            shots = os.path.join(d, solo)
            cut = []
            names = [n for n in sorted(os.listdir(shots)) if n.endswith(".ppm") and "inset" not in n]
            for name in names:
                tops = cut_tops(read_ppm(os.path.join(shots, name)))
                cut += [(name, t) for t in tops]
            print(f"view {solo}: {len(names)} pictures, {len(cut)} tree tops cut flat {cut[:6]}")
            if len(cut) > MOST:
                print(f"FAIL: trees cut flat in view {solo}")
                failed = True
    if failed:
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
