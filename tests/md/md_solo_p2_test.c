// A network race seen by player 2 (who joined): the view drawn as a race for one
// (md_draw_between_solo) puts player 2's things where a race for one has player 1's. What it
// must not take along of player 1's (seen on a device, the 120 fps build "teste15"):
// - its own car drawn again as a sprite, in the rival's place in the cars list, on top of the
//   car in plane A (which turns as the player steers; the sprite didn't);
// - the rival's car drawn with the player's own car's picture (a blue car for the red one);
// - a red background in a tunnel: the road's background colour comes from player 2's block,
//   where the same words are something else;
// - its own car, where it's drawn as sprites (by tunnels and gantries), from the tiles a race
//   for two keeps of one picture: the car straight, whichever way it turned;
// - its race messages from player 1's tiles ("3 LAPS LEFT" in pieces of other messages);
// - its car and dashboard from the tiles this copy's own race frame uploads again: the console
//   sends a car's tiles over several frames, so they were of an older picture under the new
//   map: the car's pose stuck for a moment, often, and a crashing car in pieces (teste18). The
//   car must be the one in the console's own plane A (player 2's half) of the last frames.
// Both steer left and right. The message is checked against player 1's view of the same race,
// where player 1 passes the line much later (then player 1's tiles still hold none).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "md/md.h"
#include "md/md_tg2.h"

enum { kDrive = 3500, kTo = 8400, kTo2 = 9620 };
static uint8_t rom[0x200000];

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
  // Later the stick and the analog accelerator, the two players a little apart.
  if(frame >= 4500) b |= 150u << 16 | (player == 1 ? 40u : 50u) << 24;
  return b;
}

// What is checked, in frames of this race (player 2's car).
enum {
  kOwnFrom = 4050, kOwnTo = 5150,       // no own car as a sprite (tunnels and the start's
                                        // gantry draw the car as sprites: not in here)
  kRivalFrom = 4037, kRivalTo = 4122,   // the rival ahead and near: red
  kTunnelFrom = 5200, kTunnelTo = 5450, // in a tunnel
  kTurnFrom = 5250, kTurnTo = 5320,     // nearing it, the car as sprites, steering right
  kMessageFrom = 7340,                  // "3 LAPS LEFT"
  kPoseFrom = 4000, kPoseTo = 4560,     // driving: the car as the console has it
  kCrashFrom = 9550, kCrashTo = 9610,   // ... and as it spins after a crash
};

typedef struct Count {
  long ownSprite;            // pictures with a big sprite where the own car is
  long rival, rivalRed;      // pictures, and those with the rival's red car
  long redSky;               // pictures with a red background
  long turn, turned;         // pictures, and those with the car turned (not symmetric)
  long pose, poseOff;        // pictures with the car in its place, and those of another car
  long message;              // pictures with a message, and its shape (the first)
  int messageW, messageH;
  uint8_t mask[64][256];
} Count;

static bool red(uint32_t c) { return (c >> 16 & 255) > 180 && (c >> 8 & 255) < 70 && (c & 255) < 70; }
static bool yellow(uint32_t c) { return (c >> 16 & 255) > 180 && (c >> 8 & 255) > 180 && (c & 255) < 90; }

// The console's plane A, player 2's half (x from 256), as the screen's colours: -1 where clear.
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

// The picture's car (columns 96 to 159) against the car in one VRAM's plane A (rows 7 to 10),
// at the best of the vertical places: the car's pixels off, or -1 with the car elsewhere
// (rolling through the air: sprites).
static long carOff(const uint32_t* p, int w, int margin, const MdVdp* v) {
  long best = -1;
  for(int k = 0; k < 512; k++) {
    long off = 0, on = 0;
    for(int y = 150; y < 216 && (best < 0 || off < best); y++)
      for(int x = 96; x < 160; x++) {
        uint32_t rgb;
        int ry = (y + k) & 511;
        if(ry < 56 || ry >= 88 || consolePixel(v, 256 + x, ry, &rgb) < 0) continue;
        on++;
        off += (p[y * w + margin + x] & 0xFFFFFF) != rgb;
      }
    if(on >= 300 && (best < 0 || off < best)) best = off;
  }
  return best;
}

static MdVdp kept[4];   // the console's VDP after each of the last four frames
static int keptCount;

static void look(MdTg2* g, Count* c, long fr, int player) {
  int w = 0;
  const uint32_t* p = md_tg2_wide_pixels(g, &w);
  if(p == NULL || w < 256) return;
  int margin = (w - 256) / 2;   // the game's 256 columns in the middle
  bool log = getenv("MD_P2_LOG") != NULL;
  if(player == 2 && fr >= kOwnFrom && fr < kOwnTo) {
    // The own car's place: the bottom middle, two sprites of 4 by 4 tiles.
    uint16_t s[4];
    bool dash, own = false;
    for(int n = 0; md_tg2_draw_sprite(g, n, s, &dash); n++) {
      int top = (s[0] & 0x1FF) - 128, x = (int16_t) s[3] - 128;
      if(!dash && (s[1] >> 8 & 15) == 15 && top >= 170 && top <= 178 && (x == 96 || x == 128)) own = true;
    }
    if(own && log) printf("frame %ld: own car as a sprite\n", fr);
    c->ownSprite += own;
  }
  if(player == 2 && fr >= kRivalFrom && fr < kRivalTo) {
    // Red between the horizon and the own car's lights.
    int horizon = -1, side, row;
    for(int y = 0; y < 224 && horizon < 0; y++)
      if(md_tg2_draw_line(g, y, &side, &row)) horizon = y;
    long n = 0;
    for(int y = horizon < 0 ? 224 : horizon; y < 168; y++)
      for(int x = 0; x < 256; x++) n += red(p[y * w + margin + x]);
    if(log) printf("frame %ld: rival red %ld\n", fr, n);
    c->rival++;
    c->rivalRed += n >= 6;
  }
  if(player == 2 && fr >= kTunnelFrom && fr < kTunnelTo) {
    // Lines red across the screen.
    int lines = 0;
    for(int y = 96; y < 224; y++) {
      int n = 0;
      for(int x = 0; x < 256; x++) n += red(p[y * w + margin + x]);
      lines += n >= 240;
    }
    if(lines && log) printf("frame %ld: %d red lines\n", fr, lines);
    c->redSky += lines >= 8;
  }
  if(player == 2 && fr >= kTurnFrom && fr < kTurnTo) {
    // The car's blue, each side against the other (the car straight is symmetric).
    long n = 0;
    for(int y = 174; y < 206; y++)
      for(int x = 96; x < 128; x++) {
        uint32_t l = p[y * w + margin + x], r = p[y * w + margin + 255 - x];
        bool bl = (l & 255) > (l >> 16 & 255) + 60, br = (r & 255) > (r >> 16 & 255) + 60;
        n += bl != br;
      }
    if(log) printf("frame %ld: car %ld pixels off its mirror\n", fr, n);
    c->turn++;
    c->turned += n >= 60;
  }
  if(player == 2 && ((fr >= kPoseFrom && fr < kPoseTo) || (fr >= kCrashFrom && fr < kCrashTo))) {
    // The console's car of this frame or one of the three before (the pictures are a frame
    // behind, and the car turns at the console's pace): a few pixels differ always.
    long best = -1;
    for(int i = 0; i < 4 && i < keptCount; i++) {
      long off = carOff(p, w, margin, &kept[(keptCount - 1 - i) & 3]);
      if(off >= 0 && (best < 0 || off < best)) best = off;
    }
    if(best >= 0) {
      if(log && best > 120) printf("frame %ld: the car %ld pixels off the console's\n", fr, best);
      c->pose++;
      c->poseOff += best > 120;
    }
  }
  if(fr >= kMessageFrom) {
    // A message: yellow letters, kept by their shape.
    int x0 = 256, x1 = -1, y0 = 224, y1 = -1;
    for(int y = 96; y < 224; y++)
      for(int x = 0; x < 256; x++)
        if(yellow(p[y * w + margin + x])) {
          if(x < x0) x0 = x;
          if(x > x1) x1 = x;
          if(y < y0) y0 = y;
          if(y > y1) y1 = y;
        }
    if(x1 - x0 >= 60 && x1 - x0 < 256 && y1 - y0 < 16 && c->message == 0) {
      if(log) printf("player %d, frame %ld: message at %d,%d, %d by %d\n", player, fr, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
      c->messageW = x1 - x0 + 1;
      c->messageH = y1 - y0 + 1;
      for(int y = 0; y < c->messageH; y++)
        for(int x = 0; x < c->messageW; x++) c->mask[y][x] = yellow(p[(y0 + y) * w + margin + x0 + x]);
    }
    if(x1 - x0 >= 60 && x1 - x0 < 256 && y1 - y0 < 16) c->message++;
  }
}

static void race(size_t n, int player, long to, Count* c) {
  memset(c, 0, sizeof *c);
  keptCount = 0;
  MdTg2* g = md_tg2_create(rom, n);
  md_tg2_set_smooth(g, true);
  md_tg2_set_two_paced(g, true);
  md_tg2_set_wide(g, 64);
  md_tg2_set_full_height(g, true);
  md_tg2_set_solo(g, player, false);
  for(long fr = 0; fr < to; fr++) {
    for(int p = 1; p <= 2; p++) {
      uint32_t b = buttons(p, fr);
      md_tg2_set_player_buttons(g, p, (uint16_t) b);
      md_tg2_set_player_analog(g, p, (int) (b >> 16 & 0xFF), (int) (b >> 24), 0);
    }
    md_tg2_run_frame(g);
    kept[keptCount++ & 3] = md_tg2_md(g)->vdp;
    if(fr >= kOwnFrom - 100 && md_tg2_between(g, 1.0)) look(g, c, fr, player);
  }
  md_tg2_free(g);
}

int main(int argc, char** argv) {
  FILE* f = argc > 1 ? fopen(argv[1], "rb") : NULL;
  if(f == NULL) { printf("skipped: no ROM\n"); return 0; }
  size_t n = fread(rom, 1, sizeof rom, f);
  fclose(f);
  static Count one, two;
  race(n, 1, kTo, &one);
  race(n, 2, kTo2, &two);
  int fails = 0;
  printf("own car drawn again as a sprite: %ld pictures\n", two.ownSprite);
  fails += two.ownSprite != 0;
  printf("the rival's car red: %ld of %ld pictures\n", two.rivalRed, two.rival);
  fails += two.rival == 0 || two.rivalRed * 10 < two.rival * 8;
  printf("the car turned by the tunnel: %ld of %ld pictures\n", two.turned, two.turn);
  fails += two.turn == 0 || two.turned * 2 < two.turn;
  printf("a red background in the tunnel: %ld pictures\n", two.redSky);
  fails += two.redSky != 0;
  printf("the car as the console has it: %ld of %ld pictures off\n", two.poseOff, two.pose);
  fails += two.pose < 300 || two.poseOff != 0;
  long differ = 0;
  if(one.message && two.message && one.messageW == two.messageW && one.messageH == two.messageH)
    for(int y = 0; y < one.messageH; y++)
      for(int x = 0; x < one.messageW; x++) differ += one.mask[y][x] != two.mask[y][x];
  else differ = -1;
  printf("\"3 LAPS LEFT\": player 1's %dx%d, player 2's %dx%d, %ld pixels apart\n",
         one.messageW, one.messageH, two.messageW, two.messageH, differ);
  fails += differ != 0;
  if(fails) { printf("FAIL\n"); return 1; }
  printf("ok\n");
  return 0;
}
