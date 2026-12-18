// A network race as recorded on a device (teste19, the Retroid Pocket Nova as player 2, 4:3,
// its own view with the other's window, 120 fps): by tunnels and the finish line the race for
// two draws player 2's car as sprites, its pose in their tiles ($2D9 straight, $2E9 on turned)
// and plane A's car left straight. Player 2's own view drew those sprites from plane A: the car
// stuck straight while turning, where the player saw it. Each of its car's sprites must be the
// console's own (the same tiles, the same pose) as drawn, from the start to the end of the
// recording.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "input_script.h"
#include "md/md.h"
#include "md/md_tg2.h"

static uint8_t rom[0x200000];

static uint16_t mdButtons(uint32_t b) {
  uint16_t m = 0;
  if(b & TG_BTN_UP) m |= MD_UP;
  if(b & TG_BTN_DOWN) m |= MD_DOWN;
  if(b & TG_BTN_LEFT) m |= MD_LEFT;
  if(b & TG_BTN_RIGHT) m |= MD_RIGHT;
  if(b & TG_BTN_Y) m |= MD_A;
  if(b & TG_BTN_B) m |= MD_B;
  if(b & TG_BTN_A) m |= MD_C;
  if(b & TG_BTN_START) m |= MD_START;
  return m;
}

// A 4 by 4 tiles sprite's pixel (x, y from its corner) in a VRAM, as the screen's colour: -1
// where clear.
static int spritePixel(const MdVdp* v, uint16_t tile, int x, int y, uint32_t* rgb) {
  int tx = tile & 0x0800 ? 31 - x : x, ty = tile & 0x1000 ? 31 - y : y;
  uint32_t t = (uint32_t) ((tile & 0x7FF) + (tx >> 3) * 4 + (ty >> 3)) * 32;
  uint8_t b = v->vram[(t + (uint32_t) ((ty & 7) * 4 + ((tx & 7) >> 1))) & 0xFFFF];
  int px = tx & 1 ? b & 15 : b >> 4;
  if(px == 0) return -1;
  int i = (tile >> 13 & 3) * 16 + px;
  uint16_t c = (uint16_t) (v->cram[2 * i] << 8 | v->cram[2 * i + 1]);
  *rgb = (uint32_t) ((c >> 1 & 7) * 255 / 7) << 16 | (uint32_t) ((c >> 5 & 7) * 255 / 7) << 8 | (uint32_t) ((c >> 9 & 7) * 255 / 7);
  return 1;
}

// The console's sprite of player 2's car (its half: lines 112 on; palette 1) nearest across to
// x, or 0.
static uint16_t consoleCar(const MdVdp* v, int x) {
  uint32_t sat = (uint32_t) (v->reg[5] & 0x7F) << 9;
  int n = 0, best = 16;
  uint16_t found = 0;
  for(int i = 0; i < 80; i++) {
    uint32_t o = (sat + 8u * (uint32_t) n) & 0xFFFF;
    int y = ((v->vram[o] << 8 | v->vram[o + 1]) & 0x3FF) - 128;
    uint16_t tile = (uint16_t) (v->vram[o + 4] << 8 | v->vram[o + 5]);
    int sx = (v->vram[o + 6] << 8 | v->vram[o + 7]) & 0x1FF;
    if((v->vram[o + 2] & 15) == 15 && (tile & 0x7FF) >= 0x2D9 && (tile & 0x7FF) < 0x339 && (tile >> 13 & 3) == 1 && y >= 112 && abs(sx - x) < best) {
      best = abs(sx - x);
      found = tile;
    }
    n = v->vram[o + 3] & 0x7F;
    if(n == 0) break;
  }
  return found;
}

int main(int argc, char** argv) {
  FILE* f = argc > 2 ? fopen(argv[1], "rb") : NULL;
  if(f == NULL) { printf("skipped: no ROM\n"); return 0; }
  size_t n = fread(rom, 1, sizeof rom, f);
  fclose(f);
  TgInputScript script;
  char err[256];
  if(!tg_input_script_load(argv[2], &script, err, sizeof err)) { printf("%s\nFAIL\n", err); return 1; }
  bool log = getenv("MD_NET_P2_POSE_LOG") != NULL;
  MdTg2* g = md_tg2_create(rom, n);
  md_tg2_set_wide(g, 0);   // the Nova's screen: 4:3
  md_tg2_set_full_height(g, true);
  md_tg2_set_portuguese(g, true);
  md_tg2_set_solo(g, 2, true);
  static MdVdp kept[4];
  int keptCount = 0;
  long pictures = 0, off = 0, sprites = 0;
  for(long fr = 0; fr < 5760; fr++) {
    tg_input_script_advance(&script, (uint32_t) fr);
    md_tg2_set_smooth(g, script.smooth);
    md_tg2_set_two_paced(g, script.smooth && script.highFps);
    for(int p = 1; p <= 2; p++) {
      uint32_t b = script.state[p];
      md_tg2_set_player_buttons(g, p, mdButtons(b));
      md_tg2_set_player_analog(g, p, (int) ((b & TG_STEER_MASK) >> TG_STEER_SHIFT), (int) ((b & TG_GAS_MASK) >> TG_GAS_SHIFT),
                               (int) ((b & TG_BRAKE_MASK) >> TG_BRAKE_SHIFT));
    }
    md_tg2_run_frame(g);
    kept[keptCount++ & 3] = md_tg2_md(g)->vdp;
    if(!md_tg2_between(g, 1.0)) continue;
    int w = 0;
    const uint32_t* p = md_tg2_wide_pixels(g, &w);
    if(p == NULL || w != 256) continue;
    uint16_t s[4];
    bool dash, any = false, bad = false;
    for(int k = 0; md_tg2_draw_sprite(g, k, s, &dash); k++) {
      // The player's car: palette 1 (the rival's, near it, has tiles from $2E9 too, palette 3).
      if(dash || (s[1] >> 8 & 15) != 15 || (s[2] & 0x7FF) < 0x2D9 || (s[2] & 0x7FF) >= 0x339 || (s[2] >> 13 & 3) != 1) continue;
      int x = s[3] & 0x1FF, top = (s[0] & 0x3FF) - 128;
      // Against the console's car of this frame or one of the three before (the pictures are a
      // frame behind, and the car turns at the console's pace): the fewest pixels off.
      // Where one of them had the car in plane A (coming to a tunnel or leaving it), the picture
      // can have that one: the other checks' part.
      long best = -1;
      bool plane = false;
      for(int i = 0; i < 4 && i < keptCount; i++) {
        const MdVdp* v = &kept[(keptCount - 1 - i) & 3];
        uint16_t tile = consoleCar(v, x);
        if(tile == 0) { plane = true; break; }
        long o = 0;
        for(int y = 0; y < 32; y++)
          for(int c = 0; c < 32; c++) {
            uint32_t rgb;
            int sy = top + y, sx = x - 128 + c;
            if(sy < 0 || sy >= 224 || sx < 0 || sx >= 256 || spritePixel(v, tile, c, y, &rgb) < 0) continue;
            o += (p[sy * w + sx] & 0xFFFFFF) != rgb;
          }
        if(best < 0 || o < best) best = o;
      }
      if(plane || best < 0) continue;
      any = true;
      sprites++;
      if(best > 60) {
        bad = true;
        if(log) printf("frame %ld: the car's sprite at x %d, %ld pixels off the console's\n", fr, x, best);
      }
    }
    pictures += any;
    off += bad;
  }
  md_tg2_free(g);
  printf("player 2's car as the console's sprites: %ld of %ld pictures off (%ld sprites)\n", off, pictures, sprites);
  if(pictures < 400 || off != 0) { printf("FAIL\n"); return 1; }
  printf("ok\n");
  return 0;
}
