// The widescreen must not change the game: with it on or off, the app's MdTg2 is the plain
// Mega Drive running the original, the same RAM, VRAM and (narrow) picture on every frame of
// a race driven both ways. Four machines run side by side from the same ROM and input: the
// plain one, the app with the wide margin at 0, the app at the widest margin (96), and the
// app at 96 with the full height (whose second machine runs the road's routines again).
// A fifth, at full height without the margin, checks its race picture against the game's
// own on lines 8..207, which must be the same: only the lines the game doesn't show differ. It
// needs the Mega Drive Top Gear 2 ROM; when the ROM is not given it skips.
// One more runs the smooth motion (the race in C, drawn from its state every frame, wide and at
// full height; md_smooth_test looks closer): its race must show a new picture on most frames,
// never a black one. The original draws about one in three.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_tg2.h"

static uint16_t buttonsAt(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  // Steering both ways, so objects go past both edges.
  if((frame >= 3700 && frame < 3790) || (frame >= 4300 && frame < 4420)) b |= MD_RIGHT;
  if((frame >= 3950 && frame < 4060) || (frame >= 4600 && frame < 4700)) b |= MD_LEFT;
  return b;
}

static uint64_t hash(const uint8_t* p, size_t n) {
  uint64_t h = UINT64_C(1469598103934665603);
  for(size_t i = 0; i < n; i++) { h ^= p[i]; h *= UINT64_C(1099511628211); }
  return h;
}

static uint64_t hashPixels(const uint32_t* p, int width, int stride) {
  uint64_t h = UINT64_C(1469598103934665603);
  for(int y = 0; y < 224; y++) {
    const uint8_t* row = (const uint8_t*) (p + (size_t) y * stride);
    for(size_t i = 0; i < (size_t) width * 4; i++) {
      h ^= row[i];
      h *= UINT64_C(1099511628211);
    }
  }
  return h;
}

int main(int argc, char** argv) {
  const char* romPath = argc > 1 ? argv[1] : getenv("TG2_MD_ROM");
  if(romPath == NULL || *romPath == 0) {
    printf("skip: no Top Gear 2 (Mega Drive) ROM\n");
    return 0;
  }
  FILE* f = fopen(romPath, "rb");
  if(f == NULL) {
    printf("skip: cannot open %s\n", romPath);
    return 0;
  }
  fseek(f, 0, SEEK_END);
  size_t size = (size_t) ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* rom = malloc(size);
  if(rom == NULL || fread(rom, 1, size, f) != size) { fclose(f); printf("skip: cannot read ROM\n"); return 0; }
  fclose(f);

  Md* plain = md_create(rom, size);
  MdTg2* apps[4] = {md_tg2_create(rom, size), md_tg2_create(rom, size), md_tg2_create(rom, size),
                    md_tg2_create(rom, size)};
  if(plain == NULL || apps[0] == NULL || apps[1] == NULL || apps[2] == NULL || apps[3] == NULL) {
    printf("fail: could not create the machines\n");
    return 1;
  }
  md_tg2_set_wide(apps[0], 0);
  md_tg2_set_wide(apps[1], 96);
  md_tg2_set_wide(apps[2], 96);
  md_tg2_set_full_height(apps[2], true);
  md_tg2_set_full_height(apps[3], true);
  MdTg2* smooth = md_tg2_create(rom, size);
  if(smooth == NULL) { printf("fail: could not create the machines\n"); return 1; }
  md_tg2_set_wide(smooth, 96);
  md_tg2_set_full_height(smooth, true);
  md_tg2_set_smooth(smooth, true);
  long smoothRace = 0, smoothNew = 0, plainRace = 0, plainNew = 0;
  uint32_t smoothList = 0, plainList = 0;
  long sameFrames = 0;
  long fullFrames = 0;

  const long first = 0, last = 4900;
  long wideFrames = 0;
  uint64_t hp = 0, hr = 0, hv = 0;
  int16_t audio[2 * 2048];
  for(long i = 0; i <= last; i++) {
    uint16_t b = buttonsAt(i);
    plain->padButtons[0] = b;
    md_runFrame(plain);
    for(int k = 0; k < 4; k++) {
      md_tg2_set_buttons(apps[k], b);
      md_tg2_run_frame(apps[k]);
      md_tg2_get_samples(apps[k], audio, 800, 48000);
    }
    md_tg2_set_buttons(smooth, b);
    md_tg2_run_frame(smooth);
    md_tg2_get_samples(smooth, audio, 800, 48000);
    // A new picture: the game swaps the road's lists ($FF231A).
    const uint8_t* pr = md_tg2_ram(apps[1]);
    uint32_t pl = (uint32_t) pr[0x231A] << 24 | pr[0x231B] << 16 | pr[0x231C] << 8 | pr[0x231D];
    if(i >= 4000 && md_tg2_md(smooth)->wide.race) {
      smoothRace++;
      int sw = 0;
      const uint32_t* sp = md_tg2_wide_pixels(smooth, &sw);
      uint32_t lit = 0, sl = 2166136261u;
      for(int k = 0; sp && k < sw * 224; k++) { lit |= sp[k] & 0xC0C0C0; sl = (sl ^ sp[k]) * 16777619u; }
      if(sl != smoothList) smoothNew++;
      smoothList = sl;
      if(lit == 0) { printf("fail frame %ld: the smooth picture is black\n", i); return 1; }
    }
    if(i >= 4000 && md_tg2_md(apps[1])->wide.race) {
      plainRace++;
      if(pl != plainList) plainNew++;
    }
    plainList = pl;
    int ww = 0;
    if(md_tg2_wide_pixels(apps[1], &ww) && md_tg2_md(apps[1])->wide.race) wideFrames++;
    uint16_t fl[4];
    if(md_tg2_full_line(apps[2], 223, fl)) fullFrames++;
    int fw = 0;
    const uint32_t* full = md_tg2_wide_pixels(apps[3], &fw);
    if(full && fw == 256 && md_tg2_md(apps[3])->wide.race) {
      int bw = 0;
      const uint32_t* base = md_tg2_pixels(apps[3], &bw);
      for(int y = 8; y < 208; y++)
        if(memcmp(full + (size_t) y * 256, base + (size_t) y * 320, 256 * 4) != 0) {
          printf("fail frame %ld: the full height picture's line %d is not the game's\n", i, y);
          return 1;
        }
      sameFrames++;
    }
    if(i < first) continue;
    int plainW = (plain->vdp.reg[12] & 0x01) ? 320 : 256;
    for(int k = 0; k < 3; k++) {
    MdTg2* app = apps[k];
    int appW = 0;
    const uint32_t* appPixels = md_tg2_pixels(app, &appW);
    const Md* m = md_tg2_md(app);
    if(plainW != appW) {
      printf("fail frame %ld: picture width %d != %d\n", i, plainW, appW);
      return 1;
    }
    if(memcmp(plain->ram, m->ram, sizeof plain->ram) != 0) {
      for(size_t j = 0; j < sizeof plain->ram; j++)
        if(plain->ram[j] != m->ram[j]) {
          printf("fail frame %ld app %d: RAM %04zx %02x != %02x\n", i, k, j, plain->ram[j], m->ram[j]);
          break;
        }
      return 1;
    }
    if(memcmp(plain->vdp.vram, m->vdp.vram, sizeof plain->vdp.vram) != 0) {
      for(size_t j = 0; j < sizeof plain->vdp.vram; j++)
        if(plain->vdp.vram[j] != m->vdp.vram[j]) {
          printf("fail frame %ld: VRAM %04zx %02x != %02x\n", i, j, plain->vdp.vram[j], m->vdp.vram[j]);
          break;
        }
      return 1;
    }
    for(int y = 0; y < 224; y++) {
      const uint32_t* a = plain->pixels + (size_t) y * 320;
      const uint32_t* c = appPixels + (size_t) y * 320;
      if(memcmp(a, c, (size_t) plainW * 4) != 0) {
        printf("fail frame %ld: picture line %d\n", i, y);
        return 1;
      }
    }
    }
    hp = hashPixels(plain->pixels, plainW, 320);
    hr = hash(plain->ram, sizeof plain->ram);
    hv = hash(plain->vdp.vram, sizeof plain->vdp.vram);
  }
  if(smoothRace < 800 || smoothNew * 100 < smoothRace * 80 || plainNew * 5 > smoothNew * 2 ||
     plainNew * 2 > plainRace) {
    printf("fail: smooth motion drew %ld new pictures in %ld race frames (the original %ld in %ld)\n",
           smoothNew, smoothRace, plainNew, plainRace);
    return 1;
  }
  if(sameFrames < 1000) {
    printf("fail: the full height picture was compared in only %ld frames\n", sameFrames);
    return 1;
  }
  if(fullFrames < 1000) {
    printf("fail: the full height had its own lines in only %ld frames\n", fullFrames);
    return 1;
  }
  if(wideFrames < 1000) {
    printf("fail: the wide picture was on in only %ld frames (no race?)\n", wideFrames);
    return 1;
  }
  printf("wide 0, 96 and 96 at full height: frames %ld..%ld equal to the original (wide picture in %ld, full height in %ld, its lines 8..207 the game's in %ld); smooth: %ld new pictures in %ld race frames (original %ld in %ld), pixels %016llx RAM %016llx VRAM %016llx\n",
         first, last, wideFrames, fullFrames, sameFrames, smoothNew, smoothRace, plainNew, plainRace, (unsigned long long) hp, (unsigned long long) hr, (unsigned long long) hv);
  md_free(plain);
  md_tg2_free(apps[0]);
  md_tg2_free(apps[1]);
  md_tg2_free(apps[2]);
  md_tg2_free(apps[3]);
  md_tg2_free(smooth);
  free(rom);
  return 0;
}
