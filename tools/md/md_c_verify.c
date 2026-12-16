// Verification of the C translation of the Mega Drive Top Gear 2's object
// sprite loop: runs the game with its own 68000 routines, snapshots the machine
// at the loop entry ($00B5D8) and at the loop exit ($00B634), then replays the
// same entry state through the C version at $00B5D8 and compares the registers,
// RAM and VRAM. The race script and window are fixed to the one in the
// briefing.
//
//   md_c_verify --rom <file> [--frames N] [--from A] [--to B] [--max P]
//               [--no-mask] [--out report.txt]
//
// The original loop is interrupted by the game's horizontal interrupts (the split-screen
// handler moves A5 and uses the stack). The comparison masks those interrupts for the
// duration of the original loop, so what is compared is the object routine itself; --no-mask
// runs the original with its interrupts and shows that timing difference too.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_race.h"

#define ENTRY_PC 0x00B5D8u
#define EXIT_PC  0x00B634u

typedef struct {
  uint8_t* entry;
  uint8_t* exit;
  long frame;
  int line;
} Pair;

typedef struct {
  Md* md;
  long from, to;
  int stateSize;
  Pair* pairs;
  int count, cap;
  bool capturing;
  uint8_t* entry;
  long entryFrame;
  int entryLine;
  long dumps;
  bool mask;
  bool masked;
  uint16_t savedSr;
} Verify;

static Verify* g;

static void onStep(void* arg, Md* md) {
  Verify* v = arg;
  (void) arg;
  uint32_t pc = md->cpu.pc;
  if(pc == ENTRY_PC && !v->capturing && md->frame >= v->from && md->frame < v->to &&
     v->count < v->cap) {
    v->entry = malloc((size_t) v->stateSize);
    if(v->entry == NULL) return;
    md_save_state(md, v->entry);
    v->capturing = true;
    v->entryFrame = md->frame;
    v->entryLine = md->vdp.line;
    v->dumps++;
    if(v->mask) { v->savedSr = md->cpu.sr; md->cpu.sr |= 0x0700; v->masked = true; }
  } else if(pc == EXIT_PC && v->capturing) {
    v->pairs[v->count].entry = v->entry;
    v->pairs[v->count].exit = malloc((size_t) v->stateSize);
    if(v->pairs[v->count].exit == NULL) { free(v->entry); v->entry = NULL; v->capturing = false; return; }
    md_save_state(md, v->pairs[v->count].exit);
    v->pairs[v->count].frame = v->entryFrame;
    v->pairs[v->count].line = v->entryLine;
    v->count++;
    v->entry = NULL;
    v->capturing = false;
    v->dumps++;
    if(v->masked) { md->cpu.sr = v->savedSr; v->masked = false; }
  }
}

static uint16_t buttonsAt(long frame, uint16_t* held) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  (void) held;
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  return b;
}

static const char* memMismatch(const Md* got, const Md* ex) {
  static char buf[256];
  for(int i = 0; i < 0x10000; i++)
    if(got->ram[i] != ex->ram[i]) {
      snprintf(buf, sizeof buf, "ram %04x %02x != %02x", i, got->ram[i], ex->ram[i]);
      return buf;
    }
  for(int i = 0; i < 0x10000; i++)
    if(got->vdp.vram[i] != ex->vdp.vram[i]) {
      snprintf(buf, sizeof buf, "vram %04x %02x != %02x", i, got->vdp.vram[i], ex->vdp.vram[i]);
      return buf;
    }
  return NULL;
}

static const char* regMismatch(const Md* got, const Md* ex) {
  static char buf[256];
  for(int i = 0; i < 8; i++) {
    if(got->cpu.d[i] != ex->cpu.d[i]) {
      snprintf(buf, sizeof buf, "d%d %08x != %08x", i, got->cpu.d[i], ex->cpu.d[i]);
      return buf;
    }
    if(got->cpu.a[i] != ex->cpu.a[i]) {
      snprintf(buf, sizeof buf, "a%d %08x != %08x", i, got->cpu.a[i], ex->cpu.a[i]);
      return buf;
    }
  }
  if(got->cpu.pc != ex->cpu.pc) {
    snprintf(buf, sizeof buf, "pc %06x != %06x", got->cpu.pc, ex->cpu.pc);
    return buf;
  }
  if((got->cpu.sr & 0xFFE0) != (ex->cpu.sr & 0xFFE0)) {
    snprintf(buf, sizeof buf, "sr %04x != %04x (flags masked)", got->cpu.sr, ex->cpu.sr);
    return buf;
  }
  return NULL;
}

int main(int argc, char** argv) {
  const char* romPath = NULL;
  const char* outPath = NULL;
  long frames = 3630, from = 3600, to = 3630;
  int maxPairs = 256;
  int dumpPair = -1;
  bool mask = true;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--out") == 0 && next) outPath = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frames = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--from") == 0 && next) from = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--to") == 0 && next) to = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--max") == 0 && next) maxPairs = atoi(argv[++i]);
    else if(strcmp(argv[i], "--dump-pair") == 0 && next) dumpPair = atoi(argv[++i]);
    else if(strcmp(argv[i], "--mask") == 0) mask = true;
    else if(strcmp(argv[i], "--no-mask") == 0) mask = false;
    else { fprintf(stderr, "bad argument %s\n", argv[i]); return 2; }
  }
  if(romPath == NULL) { fprintf(stderr, "usage: md_c_verify --rom <file> [--out report.txt]\n"); return 2; }

  FILE* f = fopen(romPath, "rb");
  if(f == NULL) { perror(romPath); return 1; }
  fseek(f, 0, SEEK_END);
  size_t size = (size_t) ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* rom = malloc(size);
  if(rom == NULL || fread(rom, 1, size, f) != size) { fprintf(stderr, "cannot read rom\n"); return 1; }
  fclose(f);

  Md* md = md_create(rom, size);
  if(md == NULL) { fprintf(stderr, "out of memory\n"); return 1; }
  Verify v;
  memset(&v, 0, sizeof v);
  v.md = md;
  v.from = from;
  v.to = to;
  v.stateSize = md_save_state(md, NULL);
  v.mask = mask;
  v.cap = maxPairs;
  v.pairs = calloc((size_t) maxPairs, sizeof(Pair));
  if(v.pairs == NULL) { fprintf(stderr, "out of memory\n"); return 1; }
  g = &v;
  md->stepHook = onStep;
  md->stepCtx = &v;

  for(long i = 0; i < frames; i++) {
    md->padButtons[0] = buttonsAt(i, NULL);
    md_runFrame(md);
    if(v.count >= v.cap) break;
  }
  md->stepHook = NULL;
  md->stepCtx = NULL;

  FILE* out = outPath ? fopen(outPath, "w") : stdout;
  if(out == NULL) { perror(outPath); return 1; }
  int badMem = 0, badReg = 0;
  for(int i = 0; i < v.count; i++) {
    Pair* p = &v.pairs[i];
    if(!md_load_state(md, p->entry, v.stateSize)) {
      fprintf(out, "pair %d frame %ld: cannot load entry state\n", i, p->frame);
      badMem++;
      continue;
    }
    if(v.mask) md->cpu.sr |= 0x0700;
    md_race_objectLoop(md, 0);
    const Md* ex = (const Md*) p->exit;
    if(i == dumpPair) {
      const Md* en = (const Md*) p->entry;
      fprintf(out, "DUMP pair %d frame %ld line %d\n", i, p->frame, p->line);
      for(int r = 0; r < 8; r++)
        fprintf(out, "  d%d entry %08x exit %08x c %08x\n", r, en->cpu.d[r], ex->cpu.d[r], md->cpu.d[r]);
      for(int r = 0; r < 8; r++)
        fprintf(out, "  a%d entry %08x exit %08x c %08x\n", r, en->cpu.a[r], ex->cpu.a[r], md->cpu.a[r]);
      fprintf(out, "  pc entry %06x exit %06x c %06x  sr entry %04x exit %04x c %04x\n",
              en->cpu.pc, ex->cpu.pc, md->cpu.pc, en->cpu.sr, ex->cpu.sr, md->cpu.sr);
      char path[512];
      snprintf(path, sizeof path, "etapa6-dumps/verify_pair%d_entry_ram.bin", i);
      FILE* f = fopen(path, "wb"); if(f) { fwrite(en->ram, 1, sizeof en->ram, f); fclose(f); }
      snprintf(path, sizeof path, "etapa6-dumps/verify_pair%d_exit_ram.bin", i);
      f = fopen(path, "wb"); if(f) { fwrite(ex->ram, 1, sizeof ex->ram, f); fclose(f); }
      snprintf(path, sizeof path, "etapa6-dumps/verify_pair%d_c_ram.bin", i);
      f = fopen(path, "wb"); if(f) { fwrite(md->ram, 1, sizeof md->ram, f); fclose(f); }
    }
    const char* m = memMismatch(md, ex);
    if(m) {
      badMem++;
      if(badMem <= 30) fprintf(out, "pair %d frame %ld line %d MEM: %s\n", i, p->frame, p->line, m);
    }
    const char* r = regMismatch(md, ex);
    if(r) {
      badReg++;
      if(badReg <= 30) fprintf(out, "pair %d frame %ld line %d REG: %s\n", i, p->frame, p->line, r);
    }
  }
  fprintf(out, "pairs %d, memory mismatches %d, register mismatches %d, frames %ld..%ld, loop entries seen %ld, interrupts %s\n",
          v.count, badMem, badReg, from, to - 1, v.dumps, mask ? "masked" : "enabled");
  if(out != stdout) fclose(out);
  printf("%d pairs, %d memory mismatches, %d register mismatches\n", v.count, badMem, badReg);
  for(int i = 0; i < v.count; i++) { free(v.pairs[i].entry); free(v.pairs[i].exit); }
  free(v.pairs);
  md_free(md);
  free(rom);
  return badMem ? 1 : 0;
}
