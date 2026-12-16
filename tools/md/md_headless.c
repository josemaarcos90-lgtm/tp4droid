// Runs the Mega Drive ROM without a window, for tests and investigation.
//
//   md_headless --rom <file> [--frames N] [--vram out.bin] [--trace]
//
// Prints how far the game's own code gets: how many instructions it ran, which parts of the
// ROM it fetched instructions from, the VDP registers it set and the interrupts it took.
// This is the measurement tool of the machine's first stage: the picture is not drawn yet.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"

  #define MAX_DMA 32
typedef struct {
  Md* md;
  unsigned long dmaCount;
  struct { uint32_t src, len; uint16_t dest; bool fill; } dma[MAX_DMA];
  uint8_t* code;     // one flag per 256 bytes of ROM, set when an instruction came from there
  size_t size;
  unsigned long steps;
  unsigned long crashes;   // instructions that started at an exception handler
  uint32_t lastPc[16];     // the last few instructions, to see what led to a fault
  int lastPcPos;
  bool reported;
  uint32_t vecIllegal, vecLineA, vecLineF, vecError;
} Run;

static uint32_t vectorOf(const uint8_t* rom, size_t size, int n) {
  size_t o = (size_t) n * 4;
  if(o + 4 > size) return 0xFFFFFFFF;
  return ((uint32_t) rom[o] << 24) | ((uint32_t) rom[o + 1] << 16) | ((uint32_t) rom[o + 2] << 8) | rom[o + 3];
}

static void onDma(void* ctx, Md* md, uint32_t src, uint32_t len, uint16_t dest, bool fill) {
  Run* r = ctx;
  (void) md;
  if(r->dmaCount < MAX_DMA) {
    r->dma[r->dmaCount].src = src;
    r->dma[r->dmaCount].len = len;
    r->dma[r->dmaCount].dest = dest;
    r->dma[r->dmaCount].fill = fill;
  }
  r->dmaCount++;
}

static void onStep(void* ctx, Md* md) {
  Run* r = ctx;
  uint32_t pc = md->cpu.pc;
  r->steps++;
  if(pc / 256 < r->size / 256) r->code[pc / 256] = 1;
  r->lastPc[r->lastPcPos & 15] = pc;
  r->lastPcPos++;
  if(pc == r->vecIllegal || pc == r->vecLineA || pc == r->vecLineF || pc == r->vecError) {
    r->crashes++;
    if(!r->reported) {
      r->reported = true;
      printf("  first fault at pc $%06x, after:", pc);
      for(int i = 1; i <= 10; i++) printf(" %06x", r->lastPc[(r->lastPcPos - 1 - i) & 15]);
      printf("\n");
    }
  }
}

// Prints the runs of ROM with code in them, as "start-end".
static void printCodeRanges(const Run* r) {
  size_t pages = (r->size + 255) / 256;
  size_t i = 0;
  int printed = 0;
  while(i < pages) {
    if(!r->code[i]) { i++; continue; }
    size_t j = i;
    while(j + 1 < pages && r->code[j + 1]) j++;
    printf("  %06zx-%06zx", i * 256, (j + 1) * 256 - 1);
    printed++;
    if(printed % 4 == 0) printf("\n");
    else printf("  ");
    i = j + 1;
  }
  if(printed % 4 != 0) printf("\n");
}

static void dumpVdp(const Md* md) {
  const MdVdp* v = &md->vdp;
  printf("  vdp registers:");
  for(int i = 0; i < 24; i++) printf(" %02x=%02x", i, md->vdp.reg[i]);
  printf("\n");
  int vramUsed = 0, vramLast = 0, cramUsed = 0, vsramUsed = 0;
  for(int i = 0; i < 0x10000; i++) if(md->vdp.vram[i]) { vramUsed++; vramLast = i; }
  for(int i = 0; i < 0x80; i++) if(md->vdp.cram[i]) cramUsed++;
  for(int i = 0; i < 0x80; i++) if(md->vdp.vsram[i]) vsramUsed++;
  printf("  cram colours 0-7:");
  for(int i = 0; i < 8; i++) printf(" %04x", (v->cram[i * 2] << 8) | v->cram[i * 2 + 1]);
  printf("\n");
  printf("  vsram $00-$0F:");
  for(int i = 0; i < 16; i++) printf(" %02x", v->vsram[i]);
  printf("\n  vsram $40-$4F:");
  for(int i = 0x40; i < 0x50; i++) printf(" %02x", v->vsram[i]);
  printf("\n");
  printf("  vram: %d bytes written (last at $%04x of 65536); cram: %d of 128; vsram: %d of 128\n",
    vramUsed, vramLast, cramUsed, vsramUsed);
}

int main(int argc, char** argv) {
  const char* romPath = NULL;
  const char* vramOut = NULL;
  const char* ramOut = NULL;
  const char* shot = NULL;
  uint16_t buttons = 0;
  long pressFrom = -1;
  bool holdStart = false;
  uint16_t heldButton = 0;
  long heldFrom = -1;
  // A short script of presses: "up@1400,start@1440". Each one lasts six frames.
  struct { long frame; uint16_t button; } script[64];
  int scriptCount = 0;
  long frames = 60;
  const char* wavPath = NULL;  // the sound, from frame wavFrom on
  long wavFrom = 0;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frames = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--vram") == 0 && next) vramOut = argv[++i];
    else if(strcmp(argv[i], "--ram") == 0 && next) ramOut = argv[++i];
    else if(strcmp(argv[i], "--shot") == 0 && next) shot = argv[++i];
    else if(strcmp(argv[i], "--wav") == 0 && next) wavPath = argv[++i];
    else if(strcmp(argv[i], "--wav-from") == 0 && next) wavFrom = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--start") == 0) buttons = MD_START;
    else if(strcmp(argv[i], "--press-start") == 0 && next) { buttons = MD_START; pressFrom = strtol(argv[++i], NULL, 10); }
    else if(strcmp(argv[i], "--hold-start") == 0 && next) { buttons = MD_START; pressFrom = strtol(argv[++i], NULL, 10); holdStart = true; }
    else if(strcmp(argv[i], "--hold") == 0 && next) {
      // "--hold a@3100": keeps a button down from that frame to the end.
      char* spec = argv[++i];
      char* at = strchr(spec, '@');
      uint16_t b = 0;
      if(strncmp(spec, "a", 1) == 0) b = MD_A;
      else if(strncmp(spec, "b", 1) == 0) b = MD_B;
      else if(strncmp(spec, "c", 1) == 0) b = MD_C;
      else if(strncmp(spec, "x", 1) == 0) b = MD_X;
      else if(strncmp(spec, "y", 1) == 0) b = MD_Y;
      else if(strncmp(spec, "z", 1) == 0) b = MD_Z;
      else if(strncmp(spec, "mode", 4) == 0) b = MD_MODE;
      else if(strncmp(spec, "up", 2) == 0) b = MD_UP;
      else if(strncmp(spec, "down", 4) == 0) b = MD_DOWN;
      else if(strncmp(spec, "left", 4) == 0) b = MD_LEFT;
      else if(strncmp(spec, "right", 5) == 0) b = MD_RIGHT;
      else if(strncmp(spec, "start", 5) == 0) b = MD_START;
      heldButton = b;
      heldFrom = at ? strtol(at + 1, NULL, 10) : 0;
    }
    else if(strcmp(argv[i], "--press") == 0 && next) {
      char* spec = argv[++i];
      char* p = spec;
      while(*p && scriptCount < 64) {
        char name[16];
        int n = 0;
        while(*p && *p != '@' && n < 15) name[n++] = *p++;
        name[n] = 0;
        long at = 0;
        if(*p == '@') { p++; at = strtol(p, &p, 10); }
        uint16_t b = 0;
        if(strcmp(name, "up") == 0) b = MD_UP;
        else if(strcmp(name, "down") == 0) b = MD_DOWN;
        else if(strcmp(name, "left") == 0) b = MD_LEFT;
        else if(strcmp(name, "right") == 0) b = MD_RIGHT;
        else if(strcmp(name, "a") == 0) b = MD_A;
        else if(strcmp(name, "b") == 0) b = MD_B;
        else if(strcmp(name, "c") == 0) b = MD_C;
        else if(strcmp(name, "x") == 0) b = MD_X;
        else if(strcmp(name, "y") == 0) b = MD_Y;
        else if(strcmp(name, "z") == 0) b = MD_Z;
        else if(strcmp(name, "mode") == 0) b = MD_MODE;
        else if(strcmp(name, "start") == 0) b = MD_START;
        script[scriptCount].frame = at;
        script[scriptCount].button = b;
        scriptCount++;
        if(*p == ',') p++;
      }
    }
    else { fprintf(stderr, "usage: md_headless --rom <file> [--frames N] [--vram out.bin]\n"); return 2; }
  }
  if(romPath == NULL) { fprintf(stderr, "no --rom\n"); return 2; }

  FILE* f = fopen(romPath, "rb");
  if(f == NULL) { fprintf(stderr, "cannot read %s\n", romPath); return 1; }
  fseek(f, 0, SEEK_END);
  size_t size = (size_t) ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* rom = malloc(size);
  if(rom == NULL || fread(rom, 1, size, f) != size) { fprintf(stderr, "cannot read %s\n", romPath); return 1; }
  fclose(f);

  Run r;
  memset(&r, 0, sizeof r);
  r.size = size;
  r.code = calloc(size / 256 + 2, 1);
  Md* md = md_create(rom, size);
  if(md == NULL || r.code == NULL) { fprintf(stderr, "out of memory\n"); return 1; }
  r.md = md;
  r.vecIllegal = vectorOf(rom, size, 4);
  r.vecLineA = vectorOf(rom, size, 10);
  r.vecLineF = vectorOf(rom, size, 11);
  r.vecError = vectorOf(rom, size, 3);
  md->stepHook = onStep;
  md->stepCtx = &r;
  md->dmaHook = onDma;
  md->dmaCtx = &r;

  FILE* wav = NULL;
  uint32_t wavFrames = 0;
  static int16_t chunk[2 * 4096];
  if(wavPath) {
    wav = fopen(wavPath, "wb");
    if(wav) fwrite(chunk, 1, 44, wav);  // the header, filled in at the end
  }

  // The vectors the game takes are counted from the PC of the CPU once per step.
  for(long i = 0; i < frames; i++) {
    uint16_t held = (pressFrom >= 0 && i >= pressFrom && (holdStart || i < pressFrom + 6)) ? buttons : 0;
    if(heldButton && i >= heldFrom) held |= heldButton;
    for(int k = 0; k < scriptCount; k++)
      if(i >= script[k].frame && i < script[k].frame + 6) held |= script[k].button;
    md->padButtons[0] = held;
    md_runFrame(md);
    int n;
    while((n = md_takeAudio(md, chunk, 4096)) > 0)
      if(wav && i >= wavFrom) { fwrite(chunk, sizeof(int16_t) * 2, (size_t) n, wav); wavFrames += (uint32_t) n; }
  }
  if(wav) {
    // A 16-bit stereo WAV at the YM2612's rate.
    uint32_t rate = (uint32_t) (MD_AUDIO_RATE + 0.5), bytes = wavFrames * 4;
    uint8_t h[44] = {'R','I','F','F'};
    #define PUT32(o, v) do { h[o] = (uint8_t) (v); h[o+1] = (uint8_t) ((v) >> 8); h[o+2] = (uint8_t) ((v) >> 16); h[o+3] = (uint8_t) ((v) >> 24); } while(0)
    PUT32(4, 36 + bytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    PUT32(16, 16u);
    h[20] = 1; h[22] = 2;
    PUT32(24, rate);
    PUT32(28, rate * 4);
    h[32] = 4; h[34] = 16;
    memcpy(h + 36, "data", 4);
    PUT32(40, bytes);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, 44, wav);
    fclose(wav);
    printf("  wrote %s (%u frames of sound)\n", wavPath, wavFrames);
  }

  printf("mega drive: %ld frames\n", frames);
  printf("  instructions run: %lu\n", r.steps);
  printf("  final pc $%06x  sr $%04x  frame %d\n", md->cpu.pc, md->cpu.sr, md->frame);
  printf("  code fetched from the rom:\n");
  printCodeRanges(&r);
  dumpVdp(md);
  printf("  z80 space reads: %lu\n", md->z80Reads);
  printf("  pad port reads: %lu and %lu\n", md->padReads[0], md->padReads[1]);
  printf("  vdp writes: %lu words through the data port, %lu dma commands\n",
    md->dataWrites, md->dmaCommands);
  printf("  dma transfers: %lu\n", r.dmaCount);
  for(unsigned long i = 0; i < r.dmaCount && i < MAX_DMA; i++)
    printf("    %s $%06x -> vram $%04x, %u words\n", r.dma[i].fill ? "fill" : "copy",
      r.dma[i].src, r.dma[i].dest, r.dma[i].len);
  printf("  interrupts asked for: vint %lu, hint %lu\n", md->vintRequests, md->hintRequests);
  printf("  interrupts delivered:  vint %lu, hint %lu\n", md->vintCount, md->hintCount);
  printf("  lost (arrived while one was pending): vint %lu, hint %lu\n", md->vintLost, md->hintLost);
  printf("  vdp status at the end: $%04x\n", md_status(md));
  printf("  exception handlers entered: %lu (illegal $%06x, lineA $%06x)\n",
    r.crashes, r.vecIllegal, r.vecLineA);

  if(shot) {
    int w = (md->vdp.reg[12] & 0x01) ? 320 : 256, h = 224;
    FILE* o = fopen(shot, "wb");
    if(o) {
      fprintf(o, "P6\n%d %d\n255\n", w, h);
      for(int i = 0; i < w * h; i++) {
        uint32_t c = md->pixels[(i / w) * 320 + (i % w)];
        uint8_t rgb[3] = {(uint8_t) (c >> 16), (uint8_t) (c >> 8), (uint8_t) c};
        fwrite(rgb, 1, 3, o);
      }
      fclose(o);
      printf("  wrote %s (%dx%d)\n", shot, w, h);
    }
  }
  if(ramOut) {
    FILE* o = fopen(ramOut, "wb");
    if(o) { fwrite(md->ram, 1, sizeof md->ram, o); fclose(o); }
  }
  if(vramOut) {
    FILE* o = fopen(vramOut, "wb");
    if(o) { fwrite(md->vdp.vram, 1, sizeof md->vdp.vram, o); fclose(o); }
  }

  size_t pages = 0, hit = 0;
  for(size_t i = 0; i < size / 256; i++) { pages++; if(r.code[i]) hit++; }
  printf("  %zu of %zu rom pages of 256 bytes executed\n", hit, pages);

  free(r.code);
  md_free(md);
  free(rom);
  return 0;
}
