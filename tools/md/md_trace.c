// Investigation tool for the Mega Drive Top Gear 2: runs the game and traces what changes
// from frame to frame in the race (picture, OAM, scroll table, VRAM and RAM), plus the DMA
// transfers, so the way the game updates the picture can be measured instead of guessed.
//
//   md_trace --rom <file> [--press <script>] [--hold <button@frame>] --frames N
//            --from A --to B --out <prefix>
//
// For every frame A..B-1 the RAM and VRAM are written into <prefix>_ram.bin and
// <prefix>_vram.bin (64 KiB each, in frame order) and the OAM lists into <prefix>_oam.txt.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"

typedef struct { long frame; uint32_t src, len; uint16_t dest; bool fill; int code; uint32_t pc; } Dma;

typedef struct {
  Md* md;
  long from, to;            // frame window
  Dma* dma;
  int dmaCount, dmaCap;
  uint32_t prevPixels[320 * 224];
  uint8_t prevRam[0x10000];
  uint8_t prevVram[0x10000];
  bool haveDur;

  uint8_t prevOam[512];
  uint8_t prevScroll[1024];
  uint8_t prevCram[0x80];
  uint8_t prevVsram[0x50];
  uint8_t prevRegs[24];
  bool havePrev;
  bool tracing;
  FILE* oamOut;
} Trace;

static int oamBase(const MdVdp* v) { return (v->reg[5] & 0x7F) << 9; }

static int oamChainCount(const MdVdp* v, const uint8_t* oam, int* entries) {
  int index = 0, count = 0, used = 0;
  for(int n = 0; n < 80; n++) {
    if(index < 0 || index >= 64) break;
    const uint8_t* e = oam + index * 8;
    uint16_t w1 = (uint16_t) ((e[2] << 8) | e[3]);
    if((e[0] | e[1] | e[2] | e[3] | e[4] | e[5] | e[6] | e[7]) != 0) used++;
    count++;
    int link = w1 & 0x7F;
    if(link == 0 || link <= index) break;
    index = link;
  }
  if(entries) *entries = used;
  return count;
}

static void onDma(void* arg, Md* md, uint32_t src, uint32_t len, uint16_t dest, bool fill) {
  Trace* t = arg;
  if(!t->tracing) return;
  if(t->dmaCount == t->dmaCap) {
    t->dmaCap = t->dmaCap ? t->dmaCap * 2 : 128;
    Dma* p = realloc(t->dma, (size_t) t->dmaCap * sizeof(Dma));
    if(p == NULL) return;
    t->dma = p;
  }
  Dma* d = &t->dma[t->dmaCount++];
  d->frame = (long) md->frame;
  d->src = src;
  d->len = len;
  d->dest = dest;
  d->fill = fill;
  d->code = md->vdp.code & 0x0F;
  d->pc = md->cpu.pc;
}

static void writeOamList(FILE* o, long frame, const MdVdp* v, const uint8_t* oam) {
  fprintf(o, "frame %ld\n", frame);
  int index = 0;
  for(int n = 0; n < 80; n++) {
    if(index < 0 || index >= 64) break;
    const uint8_t* e = oam + index * 8;
    uint16_t w0 = (uint16_t) ((e[0] << 8) | e[1]);
    uint16_t w1 = (uint16_t) ((e[2] << 8) | e[3]);
    uint16_t w2 = (uint16_t) ((e[4] << 8) | e[5]);
    uint16_t w3 = (uint16_t) ((e[6] << 8) | e[7]);
    fprintf(o, " %2d  y=%3d x=%3d tile=%4d h=%d w=%d pri=%d link=%d\n", index,
            (int) (w0 & 0x3FF) - 128, (int) (w3 & 0x3FF) - 128, w2 & 0x7FF,
            ((w1 >> 8) & 3) + 1, ((w1 >> 10) & 3) + 1, (w2 >> 15) & 1, w1 & 0x7F);
    int link = w1 & 0x7F;
    if(link == 0 || link <= index) break;
    index = link;
  }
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
  const char* outPrefix = NULL;
  long frames = 3700, from = 3600, to = 3610;
  bool nodump = false;
  Press press[64];
  int pressCount = 0;
  Hold hold[8];
  int holdCount = 0;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--out") == 0 && next) outPrefix = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frames = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--from") == 0 && next) from = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--to") == 0 && next) to = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--nodump") == 0) nodump = true;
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
    else { fprintf(stderr, "bad argument %s\n", argv[i]); return 2; }
  }
  if(romPath == NULL || outPrefix == NULL) {
    fprintf(stderr, "usage: md_trace --rom <file> --out <prefix> --frames N --from A --to B\n");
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
  Trace t;
  memset(&t, 0, sizeof t);
  t.md = md;
  t.from = from;
  t.to = to;
  md->dmaHook = onDma;
  md->dmaCtx = &t;

  char path[1024];
  snprintf(path, sizeof path, "%s_oam.txt", outPrefix);
  t.oamOut = fopen(path, "w");
  snprintf(path, sizeof path, "%s_ram.bin", outPrefix);
  FILE* ramOut = nodump ? NULL : fopen(path, "wb");
  snprintf(path, sizeof path, "%s_vram.bin", outPrefix);
  FILE* vramOut = nodump ? NULL : fopen(path, "wb");

  for(long i = 0; i < frames; i++) {
    uint16_t held = 0;
    for(int k = 0; k < pressCount; k++)
      if(i >= press[k].frame && i < press[k].frame + press[k].count) held |= press[k].button;
    for(int k = 0; k < holdCount; k++)
      if(i >= hold[k].from) held |= hold[k].button;
    md->padButtons[0] = held;

    t.tracing = (i >= from && i < to);
    int dmaStart = t.dmaCount;
    md_runFrame(md);
    t.tracing = false;

    if(i < from || i >= to) continue;
    if(ramOut) fwrite(md->ram, 1, sizeof md->ram, ramOut);
    if(vramOut) fwrite(md->vdp.vram, 1, sizeof md->vdp.vram, vramOut);

    const MdVdp* v = &md->vdp;
    int ob = oamBase(v);
    uint8_t oam[512];
    memcpy(oam, v->vram + ob, sizeof oam);
    int chainUsed = 0;
    int chain = oamChainCount(v, oam, &chainUsed);
    int sb = (v->reg[13] & 0x3F) << 10;

    long pixChanges = 0;
    if(t.havePrev) {
      for(int y = 0; y < 224; y++)
        for(int x = 0; x < 256; x++)
          if(t.prevPixels[y * 320 + x] != md->pixels[y * 320 + x]) pixChanges++;
    }
    int oamChanged = 0;
    if(t.havePrev && memcmp(t.prevOam, oam, sizeof oam) != 0) oamChanged = 1;
    int scrollChanged = 0;
    if(t.havePrev && memcmp(t.prevScroll, v->vram + sb, 1024) != 0) scrollChanged = 1;
    int cramChanged = 0, vsramChanged = 0, regsChanged = 0;
    if(t.havePrev) {
      if(memcmp(t.prevCram, v->cram, sizeof t.prevCram) != 0) cramChanged = 1;
      if(memcmp(t.prevVsram, v->vsram, sizeof t.prevVsram) != 0) vsramChanged = 1;
      if(memcmp(t.prevRegs, v->reg, sizeof t.prevRegs) != 0) regsChanged = 1;
    }

    int vramChanged = 0, ramChanged = 0;
    if(t.havePrev) {
      for(int a = 0; a < 0x10000; a++) {
        if(t.prevVram[a] != v->vram[a]) vramChanged++;
        if(t.prevRam[a] != md->ram[a]) ramChanged++;
      }
    }

    printf("frame %ld: pixChanges %ld oam %d (chain %d, used %d) scroll %d cram %d vsram %d regs %d vramChanged %d ramChanged %d\n",
           i, pixChanges, oamChanged, chain, chainUsed, scrollChanged, cramChanged, vsramChanged,
           regsChanged, vramChanged, ramChanged);

    // The VRAM ranges that changed, merged and capped: what the game wrote this frame.
    if(t.havePrev) {
      int shown = 0, a = 0;
      while(a < 0x10000 && shown < 12) {
        if(t.prevVram[a] == v->vram[a]) { a++; continue; }
        int start = a;
        while(a < 0x10000 && t.prevVram[a] != v->vram[a]) a++;
        int end = a;
        printf("  vram changed $%04x-$%04x (%d)\n", start, end - 1, end - start);
        shown++;
      }
      if(shown == 12) printf("  (more)\n");
    }

    if(i >= to - 3) writeOamList(t.oamOut, i, v, oam);

    for(int k = dmaStart; k < t.dmaCount; k++) {
      Dma* d = &t.dma[k];
      printf("  dma %s src $%06x len %u dest $%04x code %d pc $%06x\n",
             d->fill ? "fill" : "copy", d->src, d->len, d->dest, d->code, d->pc);
    }

    memcpy(t.prevPixels, md->pixels, sizeof(uint32_t) * 320 * 224);
    memcpy(t.prevOam, oam, sizeof oam);
    memcpy(t.prevScroll, v->vram + sb, 1024);
    memcpy(t.prevCram, v->cram, sizeof t.prevCram);
    memcpy(t.prevVsram, v->vsram, sizeof t.prevVsram);
    memcpy(t.prevRegs, v->reg, sizeof t.prevRegs);
    memcpy(t.prevVram, v->vram, sizeof v->vram);
    memcpy(t.prevRam, md->ram, sizeof md->ram);
    t.havePrev = true;
  }

  if(ramOut) fclose(ramOut);
  if(vramOut) fclose(vramOut);
  if(t.oamOut) fclose(t.oamOut);

  // Save the last traced state for the tools that look at RAM tables.
  char last[1024];
  snprintf(last, sizeof last, "%s_last_ram.bin", outPrefix);
  FILE* lr = fopen(last, "wb");
  if(lr) { fwrite(md->ram, 1, sizeof md->ram, lr); fclose(lr); }
  snprintf(last, sizeof last, "%s_last_vram.bin", outPrefix);
  FILE* lv = fopen(last, "wb");
  if(lv) { fwrite(md->vdp.vram, 1, sizeof md->vdp.vram, lv); fclose(lv); }

  free(t.dma);
  md_free(md);
  free(rom);
  return 0;
}
