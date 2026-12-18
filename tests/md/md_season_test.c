// When the championship is saved (Top Gear 2, Mega Drive): at the menu after every race, the
// last one of a country too, though the game clears the points there; never before the first
// race; and what was saved carries on from the next country.
//
//   md_season_test <Top Gear 2 (Mega Drive)>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_tg2.h"

enum {
  RACE = 0x16BE, POINTS = 0x21A4, PLACE = 0x199C, RACE_OVER = 0x2336,   // RAM words
};

static int failed;

static void check(bool ok, const char* what, long a, long b) {
  printf("  %s %s (%ld, %ld)\n", ok ? "ok  " : "FAIL", what, a, b);
  if(!ok) failed = 1;
}

static unsigned word(const uint8_t* r, int a) { return (unsigned) (r[a] << 8 | r[a + 1]); }
static void setWord(uint8_t* r, int a, unsigned v) { r[a] = (uint8_t) (v >> 8); r[a + 1] = (uint8_t) v; }

static unsigned points(const uint8_t* r) {
  unsigned s = 0;
  for(int k = 0; k < 20; k++) s += word(r, POINTS + 6 * k);
  return s;
}

// The routine called from `ret` (its return address) is running.
static bool in(MdTg2* g, uint32_t ret) {
  const uint8_t* r = md_tg2_ram(g);
  for(unsigned a = md_tg2_md(g)->cpu.a[7] & 0xFFFE; a < 0xFFFC; a += 2)
    if((uint32_t) (word(r, (int) a) << 16 | word(r, (int) a + 2)) == ret) return true;
  return false;
}

// START pressed again and again, and every race won as soon as it's under way.
static int raceFrames;
static void frame(MdTg2* g, long i) {
  uint8_t* r = (uint8_t*) md_tg2_ram(g);
  bool race = in(g, 0x1E82);
  raceFrames = race ? raceFrames + 1 : 0;
  if(raceFrames == 900) setWord(r, RACE_OVER, 1);
  if(raceFrames >= 900 || in(g, 0x1E88)) setWord(r, PLACE, 1);
  md_tg2_set_buttons(g, race ? MD_B : i % 90 < 6 ? MD_START : 0);
  md_tg2_run_frame(g);
}

// From the title to the season's first race, as the other tests of this game go.
static void menus(MdTg2* g, long i) {
  static const struct { int at, button; } kPress[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  int b = 0;
  for(size_t k = 0; k < sizeof kPress / sizeof kPress[0]; k++) if(i >= kPress[k].at && i < kPress[k].at + 6) b = kPress[k].button;
  md_tg2_set_buttons(g, b);
  md_tg2_run_frame(g);
}

// On to the next time the championship is saved; -1: it isn't within `most` frames.
static long toCheckpoint(MdTg2* g, long most) {
  for(long i = 0; i < most; i++) {
    frame(g, i);
    if(md_tg2_checkpoint(g)) return i;
  }
  return -1;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == 0) { printf("no ROM given\n"); return 77; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);

  MdTg2* g = md_tg2_create(rom, size);
  const uint8_t* r = md_tg2_ram(g);
  long i = 0;
  bool early = false;
  for(; i < 6000 && !in(g, 0x1E82); i++) { menus(g, i); early |= md_tg2_checkpoint(g); }
  check(i < 6000, "a season's first race starts", i, word(r, RACE));
  check(!early, "nothing saved before it", 0, 0);
  // The fourth country's third race, then its last.
  setWord((uint8_t*) r, RACE, 14);
  i = toCheckpoint(g, 4000);
  check(i >= 0 && word(r, RACE) == 15 && points(r) > 0, "saved between two races", i, word(r, RACE));
  i = toCheckpoint(g, 4000);
  check(i >= 0, "saved after a country's last race", i, 0);
  check(word(r, RACE) == 16, "  at the next country's first race", word(r, RACE), 16);
  check(points(r) == 0, "  where the points start again", points(r), 0);
  int n = md_tg2_save_state(g, NULL);
  uint8_t* file = malloc((size_t) n);
  md_tg2_save_state(g, file);
  i = toCheckpoint(g, 4000);
  check(i >= 0 && word(r, RACE) == 17 && points(r) > 0, "saved after the next race", i, word(r, RACE));
  md_tg2_free(g);

  g = md_tg2_create(rom, size);
  r = md_tg2_ram(g);
  check(md_tg2_load_state(g, file, n) && word(r, RACE) == 16, "the saved country opens", word(r, RACE), 16);
  i = toCheckpoint(g, 4000);
  check(i >= 0 && word(r, RACE) == 17, "  and goes on to its second race", i, word(r, RACE));
  md_tg2_free(g);
  free(file);
  return failed;
}
