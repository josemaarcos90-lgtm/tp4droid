// A race for two on one screen at 120 fps (smooth motion at the console's pace): the pictures
// are drawn from the state, a copy running the race frame and its upload again (drawTwo). The
// console sends a car's tiles and the rows of plane A it sits in (from $FF88C6) over several
// frames, one car a frame, so the copy's plane A had an older car's tiles under the new map: a
// car crashing in pieces, and its pose stuck for a moment. Each car must be the one in the
// console's own plane A (its half) of the last frames, as both drive and as player 2 crashes.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "md/md.h"
#include "md/md_tg2.h"

enum { kDrive = 3500, kTo = 9620 };
static uint8_t rom[0x200000];

// The inputs of md_solo_p2: both steer left and right, later with the stick.
static uint32_t buttons(int player, long frame) {
  static const struct { long frame; int players; uint16_t button; } press[] = {
    {1700, 1, MD_START}, {1800, 1, MD_START},
    {1840, 1, MD_DOWN}, {1870, 1, MD_DOWN}, {1900, 1, MD_DOWN}, {1930, 1, MD_DOWN}, {1960, 1, MD_START},
    {2150, 3, MD_START}, {2350, 3, MD_START}, {2550, 3, MD_START}, {2750, 3, MD_START},
  };
  uint32_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if((press[i].players & player) && frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame < kDrive) return b;
  b |= MD_B;
  long t = (frame + 77 * player) % 400;
  if(t < 60) b |= MD_LEFT;
  else if(t >= 200 && t < 270) b |= MD_RIGHT;
  if(frame >= 4500) b |= 150u << 16 | (player == 1 ? 40u : 50u) << 24;
  return b;
}

// The console's plane A as the screen's colours: -1 where clear.
static int consolePixel(const MdVdp* v, int x, int y, uint32_t* rgb) {
  uint32_t base = (uint32_t) (v->reg[2] & 0x38) << 10;
  uint32_t o = base + 2u * (uint32_t) (((y & 511) >> 3) * 64 + ((x & 511) >> 3));
  uint16_t e = (uint16_t) (v->vram[o & 0xFFFF] << 8 | v->vram[(o + 1) & 0xFFFF]);
  int tx = e & 0x0800 ? 7 - (x & 7) : x & 7, ty = e & 0x1000 ? 7 - (y & 7) : y & 7;
  uint8_t b = v->vram[((uint32_t) (e & 0x7FF) * 32 + (uint32_t) (ty * 4 + (tx >> 1))) & 0xFFFF];
  int px = tx & 1 ? b & 15 : b >> 4;
  if(px == 0) return -1;
  int i = (e >> 13 & 3) * 16 + px;
  uint16_t c = (uint16_t) (v->cram[2 * i] << 8 | v->cram[2 * i + 1]);
  *rgb = (uint32_t) ((c >> 1 & 7) * 255 / 7) << 16 | (uint32_t) ((c >> 5 & 7) * 255 / 7) << 8 | (uint32_t) ((c >> 9 & 7) * 255 / 7);
  return 1;
}

// One half's car (lines top to top + 112, columns 96 to 159) against the car in one VRAM's
// plane A (rows 7 to 10 of that half), at the best of the vertical places: the car's pixels
// off, or -1 with the car elsewhere (rolling through the air).
static long carOff(const uint32_t* p, int w, int margin, int top, int half, const MdVdp* v) {
  long best = -1;
  for(int k = 0; k < 512; k++) {
    long off = 0, on = 0;
    for(int y = top; y < top + 112 && (best < 0 || off < best); y++)
      for(int x = 96; x < 160; x++) {
        uint32_t rgb;
        int ry = (y + k) & 511;
        if(ry < 56 || ry >= 88 || consolePixel(v, half + x, ry, &rgb) < 0) continue;
        on++;
        off += (p[y * w + margin + x] & 0xFFFFFF) != rgb;
      }
    if(on >= 300 && (best < 0 || off < best)) best = off;
  }
  return best;
}

static bool checked(long fr) {
  return (fr >= 4000 && fr < 4560) || (fr >= 9550 && fr < kTo);   // driving; player 2 crashing
}

int main(int argc, char** argv) {
  FILE* f = argc > 1 ? fopen(argv[1], "rb") : NULL;
  if(f == NULL) { printf("skipped: no ROM\n"); return 0; }
  size_t n = fread(rom, 1, sizeof rom, f);
  fclose(f);
  bool log = getenv("MD_TWO_CARS_LOG") != NULL;
  MdTg2* g = md_tg2_create(rom, n);
  md_tg2_set_smooth(g, true);
  md_tg2_set_two_paced(g, true);
  md_tg2_set_wide(g, 64);
  md_tg2_set_full_height(g, true);
  static MdVdp kept[4];   // the console's VDP after each of the last four frames
  int keptCount = 0;
  long pictures[2] = {0, 0}, off[2] = {0, 0};
  for(long fr = 0; fr < kTo; fr++) {
    for(int p = 1; p <= 2; p++) {
      uint32_t b = buttons(p, fr);
      md_tg2_set_player_buttons(g, p, (uint16_t) b);
      md_tg2_set_player_analog(g, p, (int) (b >> 16 & 0xFF), (int) (b >> 24), 0);
    }
    md_tg2_run_frame(g);
    kept[keptCount++ & 3] = md_tg2_md(g)->vdp;
    if(!checked(fr) || !md_tg2_between(g, 1.0)) continue;
    int w = 0;
    const uint32_t* p = md_tg2_wide_pixels(g, &w);
    if(p == NULL || w < 256) continue;
    for(int h = 0; h < 2; h++) {
      // The console's car of this frame or one of the three before (the pictures are a frame
      // behind, and the car turns at the console's pace): a few pixels differ always.
      long best = -1;
      for(int i = 0; i < 4 && i < keptCount; i++) {
        long o = carOff(p, w, (w - 256) / 2, h * 112, h * 256, &kept[(keptCount - 1 - i) & 3]);
        if(o >= 0 && (best < 0 || o < best)) best = o;
      }
      if(best < 0) continue;
      if(log && best > 120) printf("frame %ld, player %d: the car %ld pixels off the console's\n", fr, h + 1, best);
      pictures[h]++;
      off[h] += best > 120;
    }
  }
  md_tg2_free(g);
  int fails = 0;
  for(int h = 0; h < 2; h++) {
    printf("player %d's car as the console has it: %ld of %ld pictures off\n", h + 1, off[h], pictures[h]);
    fails += pictures[h] < 300 || off[h] != 0;
  }
  if(fails) { printf("FAIL\n"); return 1; }
  printf("ok\n");
  return 0;
}
