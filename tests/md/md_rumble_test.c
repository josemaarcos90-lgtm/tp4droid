// The skid the controller rumbles for (md_rumble.h), against the moments the original asks for
// the tyres' squeal ($D63C), from power-on through the first race with hard steering.
//
//   md_rumble_test <rom>

#include <stdio.h>
#include <stdlib.h>

#include "md/md.h"
#include "md/md_rumble.h"

typedef struct { bool raced, squeal; } Seen;

static void onStep(void* ctx, Md* md) {
  Seen* s = ctx;
  if(md->cpu.pc == 0xCD84) s->raced = true;
  if(md->cpu.pc == 0xD63C && (md->cpu.a[4] & 0xFFFF) == 0x18CA) s->squeal = true;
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
  // One way, then hard the other, over and over.
  if(frame >= 3900) b |= frame / 55 % 2 ? MD_RIGHT : MD_LEFT;
  return b;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);
  Md* md = md_create(rom, size);
  if(md == NULL) return 1;
  Seen seen;
  md->stepHook = onStep;
  md->stepCtx = &seen;
  long squeals = 0, missed = 0, skids = 0, runs = 0, early = 0, alone = 0, lastSqueal = -1000, start = 0;
  bool was = false, heard = false;
  for(long i = 0; i < 8000; i++) {
    seen = (Seen) {false, false};
    md->padButtons[0] = buttonsAt(i);
    md_runFrame(md);
    uint8_t hit, nitro, skid;
    md_race_rumble(md->ram, seen.raced, 0, &hit, &nitro, &skid);
    if(seen.squeal) { squeals++; missed += !skid; lastSqueal = i; heard = true; }
    skids += skid;
    if(i < 3480) early += skid;
    if(skid && !was) { runs++; start = i; heard = seen.squeal; }
    // The squeal is asked for once in four frames or so: a skid of any length has one.
    if(!skid && was && i - start > 16 && !heard) alone++;
    was = skid;
  }
  (void) lastSqueal;
  printf("squeals %ld, skidding %ld frames in %ld runs; squeals without it %ld, long skids unheard %ld, before the race %ld\n",
    squeals, skids, runs, missed, alone, early);
  md_free(md);
  return !(squeals >= 5 && missed == 0 && alone == 0 && early == 0);
}
