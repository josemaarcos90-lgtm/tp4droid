# Original 16-bit style logo for TP4Droid: generic sunset road, a generic sports car and "TP".
from PIL import Image, ImageDraw
import sys, os

N = 128  # pixel-art canvas, scaled up with nearest neighbour

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

def scene(variant, W=128):
    im = Image.new("RGB", (W, N)); d = ImageDraw.Draw(im); cx = W // 2
    hz = 70  # horizon
    sky = [(28, 12, 60), (70, 20, 110), (150, 30, 120), (230, 70, 90), (255, 150, 60)]
    if variant == "night":
        sky = [(6, 8, 30), (14, 20, 60), (30, 40, 110), (80, 50, 140), (190, 70, 150)]
    bands = 10
    for i in range(bands):  # banded gradient, 16-bit style
        t = i / (bands - 1); seg = t * (len(sky) - 1); k = min(int(seg), len(sky) - 2)
        c = lerp(sky[k], sky[k + 1], seg - k)
        d.rectangle([0, i * hz // bands, W, (i + 1) * hz // bands], fill=c)
    if variant == "night":
        for x, y in [(10, 8), (30, 20), (52, 6), (90, 14), (112, 26), (70, 30), (20, 40), (104, 44)]:
            d.point((x, y), fill=(255, 255, 220))
    # sun with stripes
    sc = (cx, hz - 2); r = 26
    for y in range(sc[1] - r, sc[1] + 1):
        t = (y - (sc[1] - r)) / r
        col = lerp((255, 230, 90), (255, 70, 120), t)
        if variant == "night": col = lerp((240, 240, 255), (180, 140, 255), t)
        if t > 0.45 and (y // 3) % 2 == 0: continue
        w = int((r * r - (y - sc[1]) ** 2) ** 0.5)
        d.line([(sc[0] - w, y), (sc[0] + w, y)], fill=col)
    # mountains
    mcol = (60, 20, 80) if variant != "night" else (20, 18, 50)
    base = [(0, 58), (14, 50), (26, 60), (40, 52), (50, 62), (60, 64), (76, 62), (88, 50), (100, 58), (114, 46)]
    off = cx - 64; pts = [(0, hz)]
    for k in range(-3, 4):
        pts += [(x + off + 128 * k, y) for x, y in base]
    pts += [(W + 400, 56), (W + 400, hz)]
    d.polygon([(min(max(x, -1), W + 1), y) for x, y in pts], fill=mcol)
    # ground
    d.rectangle([0, hz, W, N], fill=(30, 110, 50) if variant != "night" else (14, 50, 30))
    for y in range(hz, N):  # grass stripes
        if ((y - hz) ** 1.3 // 4) % 2: d.line([(0, y), (W, y)], fill=(40, 135, 60) if variant != "night" else (20, 64, 38))
    # road in perspective
    for y in range(hz, N):
        t = (y - hz) / (N - hz)
        half = int(4 + t * 70)
        stripe = int(((1 - t) * 40) ** 1.4) % 2 == 0
        d.line([(cx - half, y), (cx + half, y)], fill=(70, 70, 80) if variant != "night" else (44, 44, 56))
        rw = max(1, int(t * 9))
        kerb = (230, 40, 40) if stripe else (240, 240, 240)
        d.line([(cx - half - rw, y), (cx - half, y)], fill=kerb)
        d.line([(cx + half, y), (cx + half + rw, y)], fill=kerb)
        if stripe and t > 0.05:
            cw = max(0, int(t * 2))
            d.line([(cx - cw, y), (cx + cw, y)], fill=(250, 220, 60))
    return im, d

def car(d, cx, by, body=(220, 30, 40)):
    dark = tuple(c * 6 // 10 for c in body); light = tuple(min(255, c + 60) for c in body)
    # tyres
    d.rectangle([cx - 22, by - 9, cx - 15, by], fill=(15, 15, 20))
    d.rectangle([cx + 15, by - 9, cx + 22, by], fill=(15, 15, 20))
    # lower body
    d.rectangle([cx - 20, by - 16, cx + 20, by - 4], fill=body)
    d.rectangle([cx - 20, by - 6, cx + 20, by - 4], fill=dark)
    # cabin
    d.polygon([(cx - 14, by - 16), (cx - 10, by - 25), (cx + 10, by - 25), (cx + 14, by - 16)], fill=dark)
    d.polygon([(cx - 12, by - 17), (cx - 9, by - 23), (cx + 9, by - 23), (cx + 12, by - 17)], fill=(40, 60, 100))
    d.line([(cx - 8, by - 22), (cx - 3, by - 22)], fill=(150, 190, 240))
    # spoiler
    d.rectangle([cx - 21, by - 19, cx + 21, by - 17], fill=(20, 20, 25))
    d.line([(cx - 20, by - 15), (cx + 20, by - 15)], fill=light)
    # tail lights and plate
    d.rectangle([cx - 18, by - 13, cx - 11, by - 10], fill=(255, 220, 80))
    d.rectangle([cx + 11, by - 13, cx + 18, by - 10], fill=(255, 220, 80))
    d.rectangle([cx - 4, by - 12, cx + 4, by - 9], fill=(235, 235, 235))
    # exhaust flame (nitro)
    d.point((cx - 7, by - 4), fill=(255, 200, 60)); d.point((cx - 7, by - 3), fill=(80, 180, 255))
    d.point((cx + 7, by - 4), fill=(255, 200, 60)); d.point((cx + 7, by - 3), fill=(80, 180, 255))

# blocky "TP", 5 units wide each, drawn as a mask then slanted
GLYPH = {
 "T": ["#####", "#####", "..#..", "..#..", "..#..", "..#..", "..#.."],
 "P": ["####.", "#####", "##.##", "#####", "####.", "##...", "##..."],
 "4": ["...##", "..###", ".##.#", "##..#", "#####", "...##", "...##"],
 "D": ["####.", "#####", "##.##", "##.##", "##.##", "#####", "####."],
 "R": ["####.", "#####", "##.##", "####.", "#####", "##.##", "##.##"],
 "O": [".###.", "#####", "##.##", "##.##", "##.##", "#####", ".###."],
 "I": ["#####", "#####", "..#..", "..#..", "..#..", "#####", "#####"],
}

def title(im, text, u, top, slant=True, palette="chrome", cx=64):
    W = im.size[0]
    gw = len(text) * 5 * u + (len(text) - 1) * u
    x0 = cx - gw // 2 - (7 * u // 6 if slant else 0)  # centre the slanted word
    mask = Image.new("L", (W, N)); md = ImageDraw.Draw(mask)
    for gi, ch in enumerate(text):
        for ry, row in enumerate(GLYPH[ch]):
            for rx, c in enumerate(row):
                if c == "#":
                    x = x0 + gi * 6 * u + rx * u; y = top + ry * u
                    md.rectangle([x, y, x + u - 1, y + u - 1], fill=255)
    h = 7 * u
    if slant:  # shear: top rows shift right
        sh = Image.new("L", (W, N))
        for y in range(N):
            off = max(0, (top + h - y)) // 3
            row = mask.crop((0, y, W, y + 1)); sh.paste(row, (off, y))
        mask = sh
    px = mask.load(); out = im.load()
    # outline 2px dark, then 1px light
    for y in range(N):
        for x in range(W):
            if px[x, y]: continue
            near = [(x + dx, y + dy) for dx in (-2, -1, 0, 1, 2) for dy in (-2, -1, 0, 1, 2)]
            if any(0 <= a < W and 0 <= b < N and px[a, b] for a, b in near):
                out[x, y] = (16, 8, 30)
    for y in range(N):
        for x in range(W):
            if not px[x, y]: continue
            t = (y - top) / h
            if palette == "chrome":
                if t < 0.48: c = lerp((255, 255, 255), (90, 200, 255), t / 0.48)
                elif t < 0.56: c = (30, 40, 110)
                else: c = lerp((255, 200, 80), (255, 70, 40), (t - 0.56) / 0.44)
            else:
                c = lerp((255, 240, 120), (255, 90, 30), t)
            out[x, y] = c
            if y > 0 and not px[x, y - 1]: out[x, y] = (255, 255, 255)

def build(variant, palette, path, size=512):
    im, d = scene(variant)
    car(d, 64, 122, body=(220, 30, 40) if variant != "night" else (40, 200, 230))
    title(im, "TP", 5, 9, palette=palette)
    im.resize((size, size), Image.NEAREST).save(path)

def icons(res):
    """Legacy mipmaps plus an adaptive icon: scenery as background, car and TP as foreground."""
    full, d = scene("sunset"); car(d, 64, 118); title(full, "TP", 6, 20)  # bigger letters, inside the round mask
    for name, px in [("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)]:
        os.makedirs(os.path.join(res, "mipmap-" + name), exist_ok=True)
        full.resize((px * 4, px * 4), Image.NEAREST).resize((px, px), Image.LANCZOS).save(os.path.join(res, "mipmap-" + name, "ic_launcher.png"))
        bg, _ = scene("sunset")
        art = full.convert("RGBA"); plain = bg.convert("RGB")
        a, p = art.load(), plain.load()
        for y in range(N):
            for x in range(N):
                if a[x, y][:3] == p[x, y]: a[x, y] = (0, 0, 0, 0)
        big = px * 9 // 4  # 108dp layer
        fg = Image.new("RGBA", (big, big))
        inner = px * 3 // 2  # 72dp safe area
        fg.paste(art.resize((inner * 4, inner * 4), Image.NEAREST).resize((inner, inner), Image.LANCZOS), ((big - inner) // 2, (big - inner) // 2))
        fg.save(os.path.join(res, "mipmap-" + name, "ic_launcher_foreground.png"))
        bg.resize((big * 4, big * 4), Image.NEAREST).resize((big, big), Image.LANCZOS).save(os.path.join(res, "mipmap-" + name, "ic_launcher_background.png"))
    full.resize((512, 512), Image.NEAREST).save("icon-512.png")

def banner(path, W=384):
    im, d = scene("sunset", W); car(d, W // 2, 122); title(im, "TP", 5, 9, cx=W // 2)
    im.resize((W * 4, N * 4), Image.NEAREST).save(path)

def wordmark(path):
    """TP4DROID for the desktop launcher's header, on magenta (see-through there), as a BMP."""
    im = Image.new("RGB", (112, N), (255, 0, 255))
    title(im, "TP4DROID", 2, 4, cx=54)
    im = im.crop((0, 0, 112, 22))
    im.resize((112 * 4, 22 * 4), Image.NEAREST).save(path)

def steam(out):
    """Steam library art for the "Add to Steam" button (Linux / Steam Deck): portrait capsule
    600x900, header 920x430, hero 1920x620, logo (see-through) and icon."""
    os.makedirs(out, exist_ok=True)
    def save(im, size, name):
        w, h = im.size
        k = max(size[0] // w + 1, size[1] // h + 1)
        big = im.resize((w * k, h * k), Image.NEAREST)
        sx, sy = size[0] / big.size[0], size[1] / big.size[1]
        s = max(sx, sy)  # cover, centred
        big = big.resize((int(big.size[0] * s + 0.5), int(big.size[1] * s + 0.5)), Image.LANCZOS)
        x, y = (big.size[0] - size[0]) // 2, (big.size[1] - size[1]) // 2
        big.crop((x, y, x + size[0], y + size[1])).save(os.path.join(out, name))
    # Portrait: TP big at the top, the car on the road.
    im, d = scene("sunset", 86); car(d, 43, 122); title(im, "TP", 4, 10, cx=43)
    save(im, (600, 900), "capsule.png")
    # Header (wide): the whole name over the sunset.
    im, d = scene("sunset", 274); car(d, 137, 122); title(im, "TP4DROID", 3, 12, cx=137)
    save(im, (920, 430), "header.png")
    # Hero: the scene alone (Steam puts the logo over it).
    im, d = scene("sunset", 396); car(d, 198, 122)
    save(im, (1920, 620), "hero.png")
    # Logo: TP4DROID on transparency.
    im = Image.new("RGB", (112, N), (255, 0, 255))
    title(im, "TP4DROID", 2, 4, cx=54)
    im = im.crop((0, 0, 112, 22)).convert("RGBA")
    px = im.load()
    for y in range(im.size[1]):
        for x in range(im.size[0]):
            if px[x, y][:3] == (255, 0, 255): px[x, y] = (0, 0, 0, 0)
    im.resize((112 * 8, 22 * 8), Image.NEAREST).save(os.path.join(out, "logo.png"))
    full, d = scene("sunset"); car(d, 64, 118); title(full, "TP", 6, 20)
    full.resize((256, 256), Image.NEAREST).save(os.path.join(out, "icon.png"))

if len(sys.argv) > 2 and sys.argv[1] == "steam":
    steam(sys.argv[2]); sys.exit()
if len(sys.argv) > 2 and sys.argv[1] == "wordmark":
    wordmark(sys.argv[2]); sys.exit()
if len(sys.argv) > 2 and sys.argv[1] == "icons":
    icons(sys.argv[2]); banner("banner.png"); sys.exit()
out = sys.argv[1]
build("sunset", "chrome", os.path.join(out, "logo-a-sunset.png"))
build("night", "chrome", os.path.join(out, "logo-b-night.png"))
build("sunset", "fire", os.path.join(out, "logo-c-fire.png"))
