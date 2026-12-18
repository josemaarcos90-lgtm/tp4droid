#!/usr/bin/env python3
"""Top Gear 3000, one player, widescreen, at a high frame rate: the pictures between frames
move each roadside object as one.

The objects get their identity from their record in the track's list and their side offset
(dsp_objects.c), and two objects of a picture could come to the same one: a tree on each side
of the road. The PPU took them for one object, its pieces spread across the road, and moved
them by where that was in the other picture: trees jumped about, bits of them were left
floating, some showed only in part.

Counts the objects between pictures whose pieces were two objects apart (TG_OBJ_SPLIT).
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile

FIRST, LAST = 5400, 6000  # in first_race.txt, at full speed among trees


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bin", required=True)
    p.add_argument("--rom", required=True)
    p.add_argument("--inputs", required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, "first_race.txt")) as f, open(script, "w") as out:
            out.write("0 smooth on\n0 wide 48\n" + f.read())
        env = dict(os.environ, TG_OBJ_SPLIT="1", TG_INTERP_SCORE="2", TG_INTERP_SCORE_MIN="99999999")
        run = subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(LAST), "--input", script,
                              "--interp-steps", "2", "--shots-from", str(FIRST)],
                             check=True, capture_output=True, text=True, env=env)
    m = re.search(r"obj split (\d+)", run.stdout)
    if m is None:
        print("FAIL: no count")
        return 1
    if int(m.group(1)) > 0:
        print(f"FAIL: {m.group(1)} objects between pictures were two objects apart")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
