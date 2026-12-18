// A race for two at 120 fps, the screen for two: over a crest the game shows the sky and the
// city only while the horizon is a dozen lines into the view. The pictures between frames must
// not turn them off and on again: each keeps the last frame's. (Player 1's view, the top half.
// One player's view alone, in a network race, is drawn as a race for one: md_solo_view.)
#include <stdio.h>
#include <stdlib.h>
#include "md/md.h"
#include "md/md_tg2.h"

enum { kDrive = 3500, kFrom = 4100, kTo = 4170, kSteps = 4 };
static uint8_t rom[0x200000];

static uint32_t buttonsAt(int player, long frame) {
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
  return b;
}

// Player 1's view shows the sky: enough of its lavender.
static bool skyShown(MdTg2* g) {
  int w = 0;
  const uint32_t* p = md_tg2_wide_pixels(g, &w);
  if(p == NULL) return false;
  int n = 0;
  for(int i = w * MD_VIEW1_TOP; i < w * MD_VIEW1_END; i++) {
    int r = p[i] >> 16 & 255, gr = p[i] >> 8 & 255, b = p[i] & 255;
    if(b > r + 25 && b > gr + 15 && r > 100) n++;
  }
  return n > 200;   // (none: about 60, of other things)
}

int main(int argc, char** argv) {
  FILE* f = argc > 1 ? fopen(argv[1], "rb") : NULL;
  if(f == NULL) { printf("skipped: no ROM\n"); return 0; }
  size_t n = fread(rom, 1, sizeof rom, f);
  fclose(f);
  MdTg2* g = md_tg2_create(rom, n);
  md_tg2_set_smooth(g, true);
  md_tg2_set_two_paced(g, true);
  md_tg2_set_wide(g, 64);
  md_tg2_set_solo(g, 0, false);
  int bad = 0, changes = 0;
  bool last = false;
  for(long fr = 0; fr < kTo; fr++) {
    for(int p = 1; p <= 2; p++) md_tg2_set_player_buttons(g, p, (uint16_t) buttonsAt(p, fr));
    md_tg2_run_frame(g);
    if(fr < kFrom - 1) continue;
    for(int k = 1; k < kSteps && fr >= kFrom; k++)
      if(md_tg2_between(g, (double) k / kSteps) && skyShown(g) != last) {
        printf("frame %ld, %d/%d: the sky %s between frames\n", fr, k, kSteps, last ? "goes" : "comes");
        bad++;
      }
    md_tg2_between(g, 1.0);
    bool now = skyShown(g);
    if(fr >= kFrom && now != last) changes++;
    last = now;
  }
  md_tg2_free(g);
  // The crest is there: the sky goes and comes back in whole frames.
  if(changes < 2) { printf("FAIL: no crest (%d changes)\n", changes); return 1; }
  if(bad) { printf("FAIL: %d pictures\n", bad); return 1; }
  printf("ok: %d changes, all in whole frames\n", changes);
  return 0;
}
