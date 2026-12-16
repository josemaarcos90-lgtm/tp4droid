// The Mega Drive Top Gear 2 with its translated routines in native mode (src/md/md_lockstep.h):
// a whole race frame in C, in no time. The first race from power-on must look alive and end:
// its pictures come at the original's pace (one in three video frames), its colours are lit
// (the fade in ran), the car moves, no routine declines its call, and once the race is over
// the picture fades to black and the game goes on. The end is forced with the game's own flag
// (-$60D2(a3)), in the original too, to compare how long the fade takes.
// It needs the Mega Drive Top Gear 2 ROM; when the ROM is not given it skips.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_lockstep.h"
#include "md/md_tg2.h"

enum { kRaceEnd = 4200, kAfter = 120 };
#define VAR(off) (0x8408 - (off))   // a race variable in the RAM: off(a3), a3 = $FF8408

static int failed;
static void check(bool ok, const char* what, long value) {
  printf("%s %s (%ld)\n", ok ? "ok  " : "FAIL", what, value);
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
  return b;
}

typedef struct Run { long pictures, lit, distance, fade; } Run;

static bool run(const uint8_t* rom, size_t size, MdLockstep* ls, Run* r) {
  MdTg2* g = md_tg2_create(rom, size);
  if(g == NULL) return false;
  md_tg2_set_port(g, ls);
  Md* md = (Md*) md_tg2_md(g);   // the test plays the race's end
  memset(r, 0, sizeof *r);
  r->fade = -1;
  static int16_t sound[800 * 2];
  for(long f = 0; f < kRaceEnd + kAfter; f++) {
    if(f == kRaceEnd) {
      r->distance = (long) (md->ram[VAR(0x6B3E)] << 8 | md->ram[VAR(0x6B3E) + 1]);
      md->ram[VAR(0x60D2)] = 0;
      md->ram[VAR(0x60D2) + 1] = 1;
    }
    md_tg2_set_buttons(g, f < kRaceEnd ? buttonsAt(f) : 0);
    md_tg2_run_frame(g);
    md_tg2_get_samples(g, sound, 800, 48000);
    bool lit = false;
    for(int i = 0; i < 0x80; i++) lit |= md->vdp.cram[i] != 0;
    if(f >= 3600 && f < kRaceEnd) {
      r->pictures += md->ram[VAR(0x5FE2)] != 0;   // a picture sent by this frame's interrupt
      r->lit += lit;
    }
    // The fade's end: its state turns negative, the colours all black.
    if(f > kRaceEnd && r->fade < 0 && (md->ram[VAR(0x610E)] & 0x80) && !lit) r->fade = f - kRaceEnd;
  }
  md_tg2_free(g);
  return true;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);
  Run original, native;
  MdLockstep* ls = md_lockstep_create(MD_PORT_NATIVE);
  if(ls == NULL || !run(rom, size, NULL, &original) || !run(rom, size, ls, &native)) {
    fprintf(stderr, "cannot run the game\n");
    return 1;
  }
  md_lockstep_destroy(ls);
  long frames = kRaceEnd - 3600;
  printf("original: %ld pictures, %ld lit frames, segment %ld, fade %ld\n", original.pictures, original.lit,
    original.distance, original.fade);
  printf("native:   %ld pictures, %ld lit frames, segment %ld, fade %ld\n", native.pictures, native.lit,
    native.distance, native.fade);
  check(original.lit == frames && original.fade > 0, "the original's race is lit and fades out", original.fade);
  check(labs(native.pictures - original.pictures) <= original.pictures / 20, "native: the original's pace", native.pictures);
  check(native.lit == frames, "native: the race is lit", native.lit);
  check(native.distance > 0 && labs(native.distance - original.distance) <= 2, "native: the car gets as far",
    native.distance);
  check(native.fade > 0 && labs(native.fade - original.fade) <= 6, "native: the race fades out and ends", native.fade);
  return failed;
}
