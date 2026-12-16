// Smooth motion as the app runs it (md_tg2_set_smooth): the race in C, drawn from its state.
//
//   md_smooth_test <rom>
//
// Beside the same game without it, from power-on through the first race: the car gets as far,
// with buttons and with the stick and triggers part-way; every frame of the race has a picture,
// at each size; turning it on and off in a race, and a loaded state, never leave the race
// without one; and there is none outside a race.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_tg2.h"

static int failed;
static void check(bool ok, const char* what, long a, long b) {
  printf("%s %s (%ld, %ld)\n", ok ? "ok  " : "FAIL", what, a, b);
  if(!ok) failed = 1;
}

static uint16_t buttonsAt(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  if(frame >= 3700 && frame < 3790) b |= MD_RIGHT;
  if(frame >= 3950 && frame < 4060) b |= MD_LEFT;
  return b;
}

static void run(MdTg2* g, long frame) {
  static int16_t sound[800 * 2];
  md_tg2_set_buttons(g, buttonsAt(frame));
  md_tg2_run_frame(g);
  md_tg2_get_samples(g, sound, 800, 48000);
}

static long distance(const MdTg2* g) {   // of the car along the track, -$6B3E(a3), in 1/16 segments
  const uint8_t* p = md_tg2_ram(g) + 0x18CA;
  return (long) (p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]) >> 12;
}
static int turn(const MdTg2* g) {
  const uint8_t* p = md_tg2_ram(g) + 0x18CA + 0x10;
  return (int16_t) (p[0] << 8 | p[1]);
}

static bool shown(MdTg2* g, int width) {
  int w = 0;
  return md_tg2_md(g)->wide.race && md_tg2_wide_pixels(g, &w) != NULL && w == width;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);
  static const long kRace = 3073;        // the script's race begins

  for(int analog = 0; analog < 2; analog++) {
    MdTg2 *a = md_tg2_create(rom, size), *b = md_tg2_create(rom, size);
    if(a == NULL || b == NULL) return 1;
    md_tg2_set_smooth(a, true);
    long early = 0, missing = 0, apart = 0;
    int mostA = 0, mostB = 0;
    for(long i = 0; i < 4400; i++) {
      if(analog && i == 3480) { md_tg2_set_analog(a, 150, 40, 0); md_tg2_set_analog(b, 150, 40, 0); }
      run(a, i);
      run(b, i);
      if(i < kRace - 20) early += md_tg2_md(a)->wide.race || md_tg2_between(a, 0.5);
      if(i >= kRace + 10) missing += !shown(a, 256) || !md_tg2_between(a, 0.5);
      long d = labs(distance(a) - distance(b));
      if(i >= kRace && d > apart) apart = d;
      if(i >= 3480 && abs(turn(a)) > mostA) mostA = abs(turn(a));
      if(i >= 3480 && abs(turn(b)) > mostB) mostB = abs(turn(b));
    }
    printf("%s:\n", analog ? "stick and triggers part-way" : "buttons");
    check(early == 0, "no picture before the race", early, 0);
    check(missing == 0, "a picture in every frame of it", missing, 0);
    check(distance(b) > 400 && apart * 100 <= distance(b), "the car gets as far", distance(a), distance(b));
    check(mostA == mostB && (analog ? mostA < 16 : mostA > 16), "and turns as hard", mostA, mostB);

    if(!analog) {
      // Sizes, on and off, and a state, as the race goes on.
      md_tg2_set_wide(a, 43);
      md_tg2_set_full_height(a, true);
      long none = 0;
      for(long i = 4400; i < 4700; i++) {
        if(i % 37 == 0) md_tg2_set_smooth(a, i / 37 % 2);
        run(a, i);
        none += !shown(a, 342);
      }
      check(none == 0, "turned on and off: always a picture", none, 0);
      md_tg2_set_smooth(a, true);
      for(long i = 4700; i < 4710; i++) run(a, i);
      int n = md_tg2_save_state(a, NULL);
      uint8_t* state = malloc((size_t) n);
      if(state == NULL) return 1;
      md_tg2_save_state(a, state);
      MdTg2* c = md_tg2_create(rom, size);
      if(c == NULL) return 1;
      md_tg2_set_wide(c, 43);
      md_tg2_set_smooth(c, true);
      check(md_tg2_load_state(c, state, n), "loads the state", n, 0);
      none = 0;
      for(long i = 4710; i < 4800; i++) {
        run(a, i);
        run(c, i);
        none += !shown(c, 342);
      }
      check(none == 0, "a picture from the first frame", none, 0);
      check(memcmp(md_tg2_ram(a), md_tg2_ram(c), 0x10000) == 0, "and the same game", 0, 0);
      free(state);
      md_tg2_free(c);
    }
    md_tg2_free(a);
    md_tg2_free(b);
  }
  return failed;
}
