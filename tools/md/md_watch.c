// Investigation tool for the Mega Drive Top Gear 2: runs the game and records the 68000
// instructions that read or write a chosen RAM range, through the CPU's bus callbacks.
// This finds the routines that build the sprite list, the scroll table and the object
// tables, and where objects are cut off.
//
//   md_watch --rom <file> [--press <script>] [--hold <button@frame>] --frames N
//            --from A --to B --watch lo:hi [--watch ...] [--op read|write|both]
//            [--max N] --out <file>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"

typedef struct { uint32_t lo, hi; } Range;

typedef struct {
  Md* md;
  long from, to;
  Range watch[16];
  int watchCount;
  int op;                 // 1 read, 2 write, 3 both
  long maxLines, lines;
  FILE* out;
  bool active;
  uint32_t entryAddr;
  long entries;
} Watch;

static Watch* g;
static uint32_t* coverage;   // --coverage: how often each ROM instruction address ran (by word)

static void logAccess(uint32_t pc, uint32_t adr, uint32_t val, int op, int size) {
  Watch* w = g;
  if(!w->active) return;
  if(!(w->op & op)) return;
  for(int i = 0; i < w->watchCount; i++)
    if(adr >= w->watch[i].lo && adr <= w->watch[i].hi) {
      if(w->lines < w->maxLines) {
        fprintf(w->out, "frame %d pc %06x %s%d adr %06x val %04x", w->md->frame, pc,
                op == 1 ? "r" : "w", size, adr, val);
        fprintf(w->out, " d0 %08x d1 %08x d2 %08x d3 %08x d4 %08x d5 %08x d6 %08x d7 %08x",
                w->md->cpu.d[0], w->md->cpu.d[1], w->md->cpu.d[2], w->md->cpu.d[3],
                w->md->cpu.d[4], w->md->cpu.d[5], w->md->cpu.d[6], w->md->cpu.d[7]);
        fprintf(w->out, " a0 %08x a1 %08x a2 %08x a3 %08x a4 %08x a5 %08x a6 %08x a7 %08x\n",
                w->md->cpu.a[0], w->md->cpu.a[1], w->md->cpu.a[2], w->md->cpu.a[3],
                w->md->cpu.a[4], w->md->cpu.a[5], w->md->cpu.a[6], w->md->cpu.a[7]);
      }
      w->lines++;
      return;
    }
}

static uint16_t watchRead16(void* ctx, uint32_t adr) {
  Md* md = ctx;
  logAccess(md->cpu.pc, adr, 0, 1, 16);
  return md_read16(md, adr);
}

static uint8_t watchRead8(void* ctx, uint32_t adr) {
  Md* md = ctx;
  logAccess(md->cpu.pc, adr, 0, 1, 8);
  return md_read8(md, adr);
}

static void watchWrite16(void* ctx, uint32_t adr, uint16_t val) {
  Md* md = ctx;
  logAccess(md->cpu.pc, adr, val, 2, 16);
  md_write16(md, adr, val);
}

static void watchWrite8(void* ctx, uint32_t adr, uint8_t val) {
  Md* md = ctx;
  logAccess(md->cpu.pc, adr, val, 2, 8);
  md_write8(md, adr, val);
}

static void onStep(void* ctx, Md* md) {
  (void) ctx;
  Watch* w = g;
  if(coverage && w->active && md->cpu.pc < 0x400000) coverage[md->cpu.pc >> 1]++;
  if(!w->active || w->entryAddr == 0 || md->cpu.pc != w->entryAddr) return;
  uint32_t sp = md->cpu.a[7];
  uint32_t ret = ((uint32_t) md_read16(md, sp) << 16) | md_read16(md, sp + 2);
  if(w->entries < 100000) {
    fprintf(w->out, "entry frame %d pc %06x ret %06x d0 %08x d1 %08x d2 %08x d6 %08x a0 %08x a1 %08x a4 %08x a5 %08x",
            md->frame, md->cpu.pc, ret, md->cpu.d[0], md->cpu.d[1], md->cpu.d[2],
            md->cpu.d[6], md->cpu.a[0], md->cpu.a[1], md->cpu.a[4], md->cpu.a[5]);
    for(int k = 4; k <= 36; k += 4) {
      uint32_t v = ((uint32_t) md_read16(md, sp + k) << 16) | md_read16(md, sp + k + 2);
      fprintf(w->out, " s%02x=%06x", k, v);
    }
    fprintf(w->out, "\n");
  }
  w->entries++;
}

static uint16_t buttonOf(const char* name) {
  if(strcmp(name, "a") == 0) return MD_A;
  if(strcmp(name, "b") == 0) return MD_B;
  if(strcmp(name, "c") == 0) return MD_C;
  if(strcmp(name, "x") == 0) return MD_X;
  if(strcmp(name, "y") == 0) return MD_Y;
  if(strcmp(name, "z") == 0) return MD_Z;
  if(strcmp(name, "mode") == 0) return MD_MODE;
  if(strcmp(name, "up") == 0) return MD_UP;
  if(strcmp(name, "down") == 0) return MD_DOWN;
  if(strcmp(name, "left") == 0) return MD_LEFT;
  if(strcmp(name, "right") == 0) return MD_RIGHT;
  if(strcmp(name, "start") == 0) return MD_START;
  return 0;
}

typedef struct { long frame; uint16_t button; int count; } Press;
typedef struct { uint16_t button; long from; } Hold;

int main(int argc, char** argv) {
  const char* romPath = NULL;
  const char* outPath = NULL;
  long frames = 3700, from = 3600, to = 3610;
  Press press[64];
  int ocTimes = 1;
  long ocFrom = 0;
  const char* coveragePath = NULL;
  int pressCount = 0;
  Hold hold[8];
  int holdCount = 0;
  Watch w;
  memset(&w, 0, sizeof w);
  w.op = 3;
  w.maxLines = 200000;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--out") == 0 && next) outPath = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frames = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--from") == 0 && next) from = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--to") == 0 && next) to = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--max") == 0 && next) w.maxLines = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--entry") == 0 && next) w.entryAddr = (uint32_t) strtoul(argv[++i], NULL, 16);
    else if(strcmp(argv[i], "--op") == 0 && next) {
      const char* s = argv[++i];
      w.op = strcmp(s, "read") == 0 ? 1 : strcmp(s, "write") == 0 ? 2 : 3;
    }
    else if(strcmp(argv[i], "--watch") == 0 && next && w.watchCount < 16) {
      char* s = argv[++i];
      char* colon = strchr(s, ':');
      if(colon == NULL) continue;
      *colon = 0;
      w.watch[w.watchCount].lo = (uint32_t) strtoul(s, NULL, 16);
      w.watch[w.watchCount].hi = (uint32_t) strtoul(colon + 1, NULL, 16);
      w.watchCount++;
    }
    else if(strcmp(argv[i], "--press") == 0 && next) {
      char* spec = argv[++i];
      char* p = spec;
      while(*p && pressCount < 64) {
        char name[16];
        int n = 0;
        while(*p && *p != '@' && n < 15) name[n++] = *p++;
        name[n] = 0;
        long at = 0;
        if(*p == '@') { p++; at = strtol(p, &p, 10); }
        press[pressCount].frame = at;
        press[pressCount].button = buttonOf(name);
        press[pressCount].count = 6;
        pressCount++;
        if(*p == ',') p++;
      }
    }
    else if(strcmp(argv[i], "--hold") == 0 && next) {
      char* spec = argv[++i];
      char* at = strchr(spec, '@');
      char name[16];
      size_t n = at ? (size_t) (at - spec) : strlen(spec);
      if(n > 15) n = 15;
      memcpy(name, spec, n);
      name[n] = 0;
      hold[holdCount].button = buttonOf(name);
      hold[holdCount].from = at ? strtol(at + 1, NULL, 10) : 0;
      holdCount++;
    }
    else if(strcmp(argv[i], "--oc") == 0 && next) {   // n@frame: the 68000 n times as fast from then
      ocTimes = atoi(argv[++i]);
      const char* at = strchr(argv[i], '@');
      ocFrom = at ? atol(at + 1) : 0;
    }
    else if(strcmp(argv[i], "--coverage") == 0 && next) coveragePath = argv[++i];
    else { fprintf(stderr, "bad argument %s\n", argv[i]); return 2; }
  }
  if(romPath == NULL || outPath == NULL || w.watchCount == 0) {
    fprintf(stderr, "usage: md_watch --rom <file> --out <file> --watch lo:hi [--frames N]\n");
    return 2;
  }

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
  w.md = md;
  w.from = from;
  w.to = to;
  w.out = fopen(outPath, "w");
  g = &w;
  md->cpu.read16 = (uint16_t (*)(void*, uint32_t)) watchRead16;
  md->cpu.write16 = (void (*)(void*, uint32_t, uint16_t)) watchWrite16;
  md->cpu.read8 = watchRead8;
  md->cpu.write8 = watchWrite8;
  md->stepHook = onStep;
  if(coveragePath) coverage = calloc(0x200000, sizeof *coverage);
  md->stepCtx = NULL;

  for(long i = 0; i < frames; i++) {
    uint16_t held = 0;
    for(int k = 0; k < pressCount; k++)
      if(i >= press[k].frame && i < press[k].frame + press[k].count) held |= press[k].button;
    for(int k = 0; k < holdCount; k++)
      if(i >= hold[k].from) held |= hold[k].button;
    md->padButtons[0] = held;
    md->overclock = i >= ocFrom ? ocTimes : 1;
    w.active = (i >= from && i < to);
    md_runFrame(md);
    w.active = false;
  }
  printf("frame range %ld..%ld: %ld watched accesses\n", from, to - 1, w.lines);
  if(coverage && coveragePath) {
    FILE* cf = fopen(coveragePath, "w");
    for(uint32_t k = 0; cf && k < 0x200000; k++)
      if(coverage[k]) fprintf(cf, "%06x %u\n", k * 2, coverage[k]);
    if(cf) fclose(cf);
  }
  fclose(w.out);
  md_free(md);
  free(rom);
  return 0;
}
