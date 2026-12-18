#!/usr/bin/env python3
"""Top Gear 2 in widescreen: the HUD's speed once the nitros are gone, and two players side by side.

1. With no nitro left the speed and "MPH" must be at the left with the speedometer, not where the
   original has them, just inside the middle.
2. Side by side, every picture must have the road at the bottom of both views (it was gone for 25
   frames before a tunnel), and the sky above, not the start banner's red, at the top.
3. The same at the start for one player's view alone (a network race), 4:3 and wide, where the
   sky must also be empty: the other cars were drawn in it.
"""

import argparse
import glob
import os
import subprocess
import sys
import tempfile


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    header = data.split(b"\n", 3)
    w, h = (int(v) for v in header[1].split())
    return w, h, header[3]


def pixel(pic, x, y):
    w, _, px = pic
    i = (y * w + x) * 3
    return px[i], px[i + 1], px[i + 2]


def run(args, name, options, frames, start, every, wide=64, solo=None):
    with tempfile.TemporaryDirectory() as d:
        script = os.path.join(d, "input.txt")
        with open(os.path.join(args.inputs, name)) as f, open(script, "w") as out:
            out.write(f"0 smooth on\n0 wide {wide}\n" + options + f.read())
        subprocess.run([args.bin, "--rom", args.rom, "--port", "native", "--frames", str(frames), "--input", script,
                        "--shots-every", str(every), "--shots-dir", d, "--shots-from", str(start)],
                       check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, **({"TG_SOLO": solo} if solo else {})))
        return [(int(os.path.basename(p)[5:11]), read_ppm(p)) for p in sorted(glob.glob(os.path.join(d, "frame??????.ppm")))]


def is_yellow(c):
    return c[0] > 180 and c[1] > 130 and c[2] < 90


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--rom", required=True)
    ap.add_argument("--inputs", required=True, help="tests/inputs/topgear2")
    args = ap.parse_args()
    bad = 0

    pics = run(args, "nitro_empty.txt", "", 7200, 6000, 100)
    for n, pic in pics:
        # The digits and "MPH" (x 72 to 92 of the original's 256) and where they belong.
        middle = sum(is_yellow(pixel(pic, x, y)) for y in range(28, 58) for x in range(64 + 62, 64 + 110))
        side = sum(is_yellow(pixel(pic, x, y)) for y in range(28, 58) for x in range(62, 110))
        if middle > 20 or side < 40:
            print(f"frame {n}: the speed is in the middle ({middle} pixels there, {side} at the side)")
            bad += 1
    checked = len(pics)

    pics = run(args, "race_2p.txt", "0 sidebyside on\n", 3560, 2300, 4)
    for n, pic in pics:
        w, h, _ = pic
        for v in (0, 1):
            xs = range(v * w // 2 + 10, (v + 1) * w // 2 - 10, 3)
            road = [pixel(pic, x, y) for y in range(h - 40, h - 5, 3) for x in xs]
            if sum(c != road[0] for c in road) < len(road) * 0.15:
                print(f"frame {n}: view {v + 1} has no road")
                bad += 1
            top = [pixel(pic, x, y) for y in range(2, 70, 3) for x in xs]
            if sum(c[0] > 200 and c[1] < 40 for c in top) > len(top) * 0.2:
                print(f"frame {n}: view {v + 1} has the banner's colour for a sky")
                bad += 1
    checked += len(pics)

    for solo, wide in (("1", 0), ("2i", 0), ("1i", 64), ("2", 64)):
        pics = run(args, "race_2p.txt", "", 2440, 2340, 10, wide, solo)
        for n, pic in pics:
            # Between the dashboard and the map, under the messages, over the city (the banner and
            # the road's top were here).
            c = [pixel(pic, x, y) for y in range(66, 130, 2) for x in range(wide + 64, wide + 180, 3)]
            if sum(max(abs(a - b) for a, b in zip(p, c[0])) > 24 for p in c) or (c[0][0] > 200 and c[0][1] < 40):
                print(f"frame {n}: view {solo} alone, {wide} wide: the sky isn't empty")
                bad += 1
        checked += len(pics)
    print(f"{checked} pictures checked, {bad} wrong")
    return 1 if bad or checked < 300 else 0


if __name__ == "__main__":
    sys.exit(main())
