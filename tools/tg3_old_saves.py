#!/usr/bin/env python3
"""Top Gear 3000: championships saved by earlier builds still race (native mode).

The saved machine keeps the DSP-4's resume point. Before state version 4 that was a line
number of third_party/lakesnes/dsp4.c, and lines added to it on 2026-12-17 moved every point.
A championship saved before then loaded with the chip stopped: the grid's order (a multiply
on the chip) came back wrong, the player's car had no place on the grid, the camera started
before the track, and the road ahead in C went into a handler that never returns (abort).

Each save is played from the shop into the race: the run must end normally, the 20 cars
must be on the grid in order with the player's first ($1E6A), and the camera's step ($0226)
must stay on the track and move on.
- save_1_0.state: saved by 1.0.x (15/12, the RP6), the numbering kept since version 4;
- save_teste18.state: saved by a 1.1 test build (17/12), the later line numbers;
- the first one saved again by this build (version 4) and loaded back.
The two saves are machine states made from the game, kept out of git (.gitignore *.state):
copies are in tp4droid-release/patches/tg3-save-largada-saves/.
"""

import argparse
import os
import struct
import subprocess
import sys
import tempfile

GRID, STEP, LENGTH = 0x1E6A, 0x0226, 0x019A
FRAMES = 1500
GRID_AT = 400  # the grid is set at the race's start (frame 369 of shop_exit.txt)


def play(args, state):
    """Runs the save from the shop; returns the problems found."""
    words = [STEP, LENGTH] + [GRID + 2 * i for i in range(20)]
    env = dict(os.environ, TG_WATCH=",".join("%04X" % w for w in words), TG_WATCH_EVERY="100")
    run = subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--resume", state,
                          "--input", os.path.join(args.inputs, "shop_exit.txt"), "--frames", str(FRAMES)],
                         capture_output=True, text=True, env=env)
    name = os.path.basename(state)
    if run.returncode != 0 or "never got back" in run.stderr or "not a saved state" in run.stderr:
        tail = run.stderr.strip().splitlines()[-1:] or [""]
        return ["%s: the run failed (exit %d) %s" % (name, run.returncode, tail[0])]
    seen = {}
    for line in run.stdout.splitlines():
        if not line.startswith("frame ") or "=" not in line:
            continue
        parts = line.split()
        seen[int(parts[1])] = {int(k, 16): int(v, 16) for k, v in (p.split("=") for p in parts[2:])}
    problems = []
    grid = [seen[GRID_AT][GRID + 2 * i] for i in range(20)] if GRID_AT in seen else []
    if grid != [0x35 * i for i in range(20)]:
        problems.append("%s: the grid at frame %d is %s" % (name, GRID_AT, " ".join("%04X" % g for g in grid)))
    steps = [(f, w[STEP], w[LENGTH]) for f, w in sorted(seen.items()) if f >= GRID_AT]
    off = [(f, s) for f, s, n in steps if s >= n]
    if off:
        problems.append("%s: the camera off the track (frame %d, step %04X)" % (name, off[0][0], off[0][1]))
    if not steps or steps[-1][1] == steps[0][1]:
        problems.append("%s: the car didn't move" % name)
    return problems


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    problems = []
    for save in ("save_1_0.state", "save_teste18.state"):
        problems += play(args, os.path.join(args.inputs, save))
    with tempfile.TemporaryDirectory() as d:
        again = os.path.join(d, "saved_again.state")
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native",
                        "--resume", os.path.join(args.inputs, "save_1_0.state"),
                        "--input", os.path.join(args.inputs, "shop_exit.txt"), "--frames", "60",
                        "--state-out", again], capture_output=True, text=True)
        if not os.path.exists(again):
            problems.append("saved_again.state: not written")
        else:
            with open(again, "rb") as f:
                version = struct.unpack("<I", f.read(8)[4:8])[0]
            if version != 4:
                problems.append("saved_again.state: state version %d, wanted 4" % version)
            problems += play(args, again)
    for line in problems:
        print(line)
    print("old saves: %s" % ("ok" if not problems else "%d problems" % len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
