// The Mega Drive Top Gear 2 in Portuguese (md_lang.h, md_tg2_set_portuguese).
//
//   md_lang_test <rom>
//
// In English the cartridge is the player's, byte for byte, also after a change of language and
// back. In Portuguese the game starts (it adds up its cartridge and stops if the sum is wrong,
// so also with the language changed while it does) and reaches the first race; and a race goes on
// as in English from the same start: the whole RAM matches, but for the stack and where the
// dashboard's pictures are in the cartridge.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_lang.h"
#include "md/md_tg2.h"

static int failed;
static void check(bool ok, const char* what, long a, long b) {
  printf("%s %s (%ld, %ld)\n", ok ? "ok  " : "FAIL", what, a, b);
  if(!ok) failed = 1;
}

enum {
  kFrames = 4300, kStart = 3200,
  kNames = 0x1674,                       // player 2's, then 1's
  kList = 0x874E, kListEnd = 0x88E0,     // what the dashboard sends to the screen, and from where
  kStack = 0xFE00,
};

static void run(MdTg2* g, long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  static int16_t sound[800 * 2];
  uint16_t b = frame >= 3480 ? MD_B : 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  md_tg2_set_buttons(g, b);
  md_tg2_run_frame(g);
  md_tg2_get_samples(g, sound, 800, 48000);
}

static long differences(const uint8_t* a, const uint8_t* b, size_t from, size_t to) {
  long n = 0;
  for(size_t i = from; i < to; i++) n += a[i] != b[i];
  return n;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { printf("can't open %s\n", argv[1]); return 1; }
  static uint8_t rom[MD_LANG_ROM + 1];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);
  check(size == MD_LANG_ROM, "the ROM's size", (long) size, MD_LANG_ROM);
  if(failed) return 1;

  MdTg2* en = md_tg2_create(rom, size);
  MdTg2* pt = md_tg2_create(rom, size);
  if(en == NULL || pt == NULL) { printf("FAIL not the game\n"); return 1; }
  const uint8_t* cart = md_tg2_md(pt)->rom;
  check(differences(md_tg2_md(en)->rom, rom, 0, size) == 0, "English: the player's ROM", 0, 0);
  md_tg2_set_portuguese(pt, true);
  long changed = differences(cart, rom, 0, size);
  check(changed > 150 && changed < 500, "Portuguese: bytes changed", changed, 0);
  check(differences(cart, rom, 0x2C00, 0x25000) == changed, "... all in the code and the menus' texts", changed, 0);
  uint16_t sum = 0;
  for(size_t a = 0x200; a < size; a += 2) sum = (uint16_t) (sum + (cart[a] << 8 | cart[a + 1]));
  check(sum == (rom[0x18E] << 8 | rom[0x18F]), "... with the header's sum", sum, 0);
  md_tg2_set_portuguese(pt, false);
  check(differences(cart, rom, 0, size) == 0, "back in English: the player's ROM", 0, 0);

  // Changed in the middle of the game's sum (frames 2 to about 140): it waits.
  uint8_t* start = NULL;
  int startSize = 0;
  for(long t = 0; t < kFrames; t++) {
    if(t == kStart) {
      startSize = md_tg2_save_state(en, NULL);
      start = malloc((size_t) startSize);
      if(start == NULL) return 1;
      md_tg2_save_state(en, start);
    }
    if(t == 30) md_tg2_set_portuguese(pt, true);
    if(t == 31) check(differences(cart, rom, 0, size) == 0, "no change during the game's sum", t, 0);
    run(en, t);
    run(pt, t);
  }
  check(differences(cart, rom, 0, size) == changed, "... but after it", 0, 0);
  const uint8_t *a = md_tg2_ram(en), *b = md_tg2_ram(pt);
  check(md_tg2_race_updates(en) > 500, "in the race", (long) md_tg2_race_updates(en), (long) md_tg2_race_updates(pt));
  check(memcmp(b + kNames, "PILOTO 2....PILOTO 1....", 24) == 0, "the names", 0, 0);
  check(md_tg2_race_updates(pt) > 500, "... both", (long) md_tg2_race_updates(pt), 0);

  // The same race (the menus before it may take a frame more or less to load).
  check(md_tg2_load_state(en, start, startSize) && md_tg2_load_state(pt, start, startSize), "the race's start", kStart, startSize);
  check(differences(cart, rom, 0, size) == changed, "... still in Portuguese", 0, 0);
  for(long t = kStart; t < kFrames; t++) { run(en, t); run(pt, t); }
  long before = differences(a, b, 0, kList), after = differences(a, b, kListEnd, kStack);
  check(before + after == 0, "the same race", before, after);
  free(start);
  md_tg2_free(en);
  md_tg2_free(pt);
  return failed;
}
