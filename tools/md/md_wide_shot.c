// Screenshots of the Mega Drive Top Gear 2 through the app's own game object: the race
// picture with the widescreen mode off or on, for the wide-view figure and for checking
// the object loop and the plane B horizon row.
//
//   md_wide_shot --rom <file> --frames N --margin M --out <prefix>
//
// The image is the last frame of the N frames run; with margin 0 only the 256/320 base
// picture is written. The race input script is the one used in the investigation.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_tg2.h"

static uint16_t buttonsAt(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  // The same steering as tests/md/md_wide_test.c.
  if((frame >= 3700 && frame < 3790) || (frame >= 4300 && frame < 4420)) b |= MD_RIGHT;
  if((frame >= 3950 && frame < 4060) || (frame >= 4600 && frame < 4700)) b |= MD_LEFT;
  return b;
}

// SHOT_LINES: every visible line's scroll values and display bit, for the last frame asked.
typedef struct { int vsA, vsB, hsA, hsB, disp, win; uint32_t a5; } LineState;
static LineState lineState[224];
static void onLine(void* ctx, Md* md, int line) {
  (void) ctx;
  if(line >= 224) return;
  const MdVdp* v = &md->vdp;
  int hb = (v->reg[13] & 0x3F) << 10;
  LineState* s = &lineState[line];
  s->vsA = v->vsram[0] << 8 | v->vsram[1];
  s->vsB = v->vsram[2] << 8 | v->vsram[3];
  s->hsA = (v->vram[hb + line * 4] << 8 | v->vram[hb + line * 4 + 1]) & 0x3FF;
  s->hsB = (v->vram[hb + line * 4 + 2] << 8 | v->vram[hb + line * 4 + 3]) & 0x3FF;
  s->disp = (v->reg[1] & 0x40) != 0;
  s->win = v->reg[18];
  s->a5 = md->cpu.a[5];
}

static int writePpm(const char* path, const uint32_t* pixels, int width, int height, int stride) {
  FILE* f = fopen(path, "wb");
  if(f == NULL) { perror(path); return 1; }
  fprintf(f, "P6\n%d %d\n255\n", width, height);
  for(int y = 0; y < height; y++) {
    const uint32_t* row = pixels + (size_t) y * stride;
    for(int x = 0; x < width; x++) {
      uint32_t c = row[x];
      uint8_t rgb[3] = {(uint8_t) (c >> 16), (uint8_t) (c >> 8), (uint8_t) c};
      fwrite(rgb, 1, 3, f);
    }
  }
  fclose(f);
  return 0;
}

// SHOT_SOUND: the 68000's song requests (writes to the Z80's $80) and its "which song is
// playing" reads ($81), with the return address on the stack.
static uint32_t stackTop(Md* md, int k) {
  uint32_t sp = md->cpu.a[7] + 4 * (uint32_t) k;
  return ((uint32_t) md_read16(md, sp) << 16) | md_read16(md, sp + 2);
}
static void soundWrite8(void* ctx, uint32_t adr, uint8_t val) {
  Md* md = ctx;
  if((adr & 0xFFFFFF) == 0xA11200 || ((adr & 0xFF0000) == 0xA00000 && (adr & 0xFFFF) < 0x2000 && (adr & 0xFFFF) != 0x80))
    if(md->frame % 100000 != 0) {
      static long n; static int lastFrame = -1; static uint32_t lastPc;
      if(md->frame != lastFrame || md->cpu.pc != lastPc) { n = 0; lastFrame = md->frame; lastPc = md->cpu.pc; }
      if(n++ < 2) printf("    frame %d: pc %06x writes %06x = %02x\n", md->frame, md->cpu.pc, adr & 0xFFFFFF, val);
    }
  if((adr & 0xFFFFFF) == 0xA00080)
    printf("    frame %d: pc %06x asks song %02x (stack %06x %06x %06x)\n", md->frame, md->cpu.pc, val,
           stackTop(md, 0), stackTop(md, 1), stackTop(md, 2));
  md_write8(md, adr, val);
}
static void soundWrite16(void* ctx, uint32_t adr, uint16_t val) {
  Md* md = ctx;
  uint32_t a = adr & 0xFFFFFF;
  if(a == 0xA11200 || (a == 0xA11100 && md->frame > 11220 && md->frame < 11240))
    printf("    frame %d: pc %06x writes %06x = %04x (stack %06x)\n", md->frame, md->cpu.pc, a, val, stackTop(md, 0));
  md_write16(md, adr, val);
}
static void (*z80WriteWas)(void*, uint16_t, uint8_t);
static void soundZ80Write(void* ctx, uint16_t adr, uint8_t val) {
  Md* md = ctx;
  if((adr == 0x81 || adr == 0x80) && md->frame > 11225 && md->frame < 11240)
    printf("    frame %d: z80 pc %04x writes $%02x = %02x\n", md->frame, md->z80.pc, adr, val);
  z80WriteWas(ctx, adr, val);
}
// SHOT_PAD: where the 68000 reads the pad (each place once).
static uint8_t padRead8(void* ctx, uint32_t adr) {
  Md* md = ctx;
  static uint32_t seen[64];
  static int n;
  if((adr & 0xFFFFFF) == 0xA10003) {
    int i = 0;
    while(i < n && seen[i] != md->cpu.pc) i++;
    if(i == n && n < 64) {
      seen[n++] = md->cpu.pc;
      printf("    frame %d: pc %06x reads the pad (stack %06x %06x %06x)\n", md->frame, md->cpu.pc, stackTop(md, 0), stackTop(md, 1), stackTop(md, 2));
    }
  }
  return md_read8(md, adr);
}

static uint8_t soundRead8(void* ctx, uint32_t adr) {
  Md* md = ctx;
  uint8_t v = md_read8(md, adr);
  if((adr & 0xFFFFFF) == 0xA00081)
    printf("    frame %d: pc %06x reads playing %02x (stack %06x %06x)\n", md->frame, md->cpu.pc, v,
           stackTop(md, 0), stackTop(md, 1));
  return v;
}

// SHOT_INPUT=input.txt (a crash report's, with SHOT_STATE=its start.state): player 1's
// buttons by frame, the names the app writes (B, START, LEFT+B...), turned into the Mega
// Drive's as the app does (Y A, B B, A C).
static long inputFrame[4096];
static uint16_t inputButtons[4096];
static int inputLevels[4096][3];   // steer, gas, brake (S, T, K), 0 all the way
static int inputCount;
static void loadInput(const char* path) {
  FILE* f = fopen(path, "r");
  if(f == NULL) { perror(path); exit(1); }
  char line[256];
  while(fgets(line, sizeof line, f) && inputCount < 4096) {
    long fr; int player; char names[200];
    if(sscanf(line, "%ld %d %199s", &fr, &player, names) != 3 || player != 1) continue;
    uint16_t m = 0;
    int lv[3] = {0, 0, 0};
    for(char* t = strtok(names, "+"); t; t = strtok(NULL, "+")) {
      if((t[0] == 'S' || t[0] == 'T' || t[0] == 'K') && t[1] >= '0' && t[1] <= '9') { lv[t[0] == 'S' ? 0 : t[0] == 'T' ? 1 : 2] = atoi(t + 1); continue; }
      if(!strcmp(t, "UP")) m |= MD_UP; else if(!strcmp(t, "DOWN")) m |= MD_DOWN;
      else if(!strcmp(t, "LEFT")) m |= MD_LEFT; else if(!strcmp(t, "RIGHT")) m |= MD_RIGHT;
      else if(!strcmp(t, "Y")) m |= MD_A; else if(!strcmp(t, "B")) m |= MD_B;
      else if(!strcmp(t, "A")) m |= MD_C; else if(!strcmp(t, "START")) m |= MD_START;
    }
    memcpy(inputLevels[inputCount], lv, sizeof lv);
    inputFrame[inputCount] = fr;
    inputButtons[inputCount++] = m;
  }
  fclose(f);
}
static int inputLevel[3];
static uint16_t inputAt(long frame) {
  uint16_t m = 0;
  memset(inputLevel, 0, sizeof inputLevel);
  for(int k = 0; k < inputCount && inputFrame[k] <= frame; k++) { m = inputButtons[k]; memcpy(inputLevel, inputLevels[k], sizeof inputLevel); }
  return m;
}

int main(int argc, char** argv) {
  const char* romPath = NULL;
  const char* prefix = NULL;
  const char* frameList = "3701";
  int margin = 0;
  bool full = false;
  bool smooth = false;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--out") == 0 && next) prefix = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frameList = argv[++i];
    else if(strcmp(argv[i], "--margin") == 0 && next) margin = atoi(argv[++i]);
    else if(strcmp(argv[i], "--full") == 0) full = true;
    else if(strcmp(argv[i], "--smooth") == 0) smooth = true;
    else { fprintf(stderr, "bad argument %s\n", argv[i]); return 2; }
  }
  if(romPath == NULL || prefix == NULL) {
    fprintf(stderr, "usage: md_wide_shot --rom <file> --frames N[,N...] --margin M --out <prefix>\n");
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
  MdTg2* g = md_tg2_create(rom, size);
  if(g == NULL) { fprintf(stderr, "not Top Gear 2 (Mega Drive)\n"); return 1; }
  md_tg2_set_wide(g, margin);
  md_tg2_set_full_height(g, full);
  md_tg2_set_smooth(g, smooth);
  // SHOT_SMOOTH_FROM=F: smooth motion from a frame on
  int16_t audio[2 * 2048];
  long frame = 0;
  // SHOT_STATE=file: start from a saved machine (the app's crash report's now.state); frames
  // then count from it and the race script's buttons are left out
  const char* statePath = getenv("SHOT_STATE");
  if(getenv("SHOT_INPUT")) loadInput(getenv("SHOT_INPUT"));
  if(statePath) {
    FILE* sf = fopen(statePath, "rb");
    if(sf == NULL) { perror(statePath); return 1; }
    fseek(sf, 0, SEEK_END);
    long n = ftell(sf);
    fseek(sf, 0, SEEK_SET);
    uint8_t* data = malloc((size_t) n);
    if(data == NULL || fread(data, 1, (size_t) n, sf) != (size_t) n || !md_tg2_load_state(g, data, (int) n)) {
      fprintf(stderr, "cannot load %s\n", statePath);
      return 1;
    }
    fclose(sf);
    free(data);
  }
  if(getenv("SHOT_SOUND")) {
    Md* m = (Md*) md_tg2_md(g);
    m->cpu.write8 = soundWrite8;
    m->cpu.read8 = soundRead8;
    m->cpu.write16 = soundWrite16;
    z80WriteWas = m->z80.write;
    m->z80.write = soundZ80Write;
  }
  if(getenv("SHOT_PAD")) ((Md*) md_tg2_md(g))->cpu.read8 = padRead8;
  if(getenv("SHOT_LINES") || getenv("SHOT_A5")) {
    fprintf(stderr, "SHOT_LINES/SHOT_A5 replace the app's line hook: not with --full\n");
    Md* m = (Md*) md_tg2_md(g);
    m->lineHook = onLine;
  }
  for(const char* p = frameList; *p;) {
    char* endp;
    long want = strtol(p, &endp, 10);
    if(endp == p) break;
    p = *endp == ',' ? endp + 1 : endp;
    for(; frame < want; frame++) {
      uint16_t b = inputCount ? inputAt(frame) : statePath ? 0 : buttonsAt(frame);
      // SHOT_START_FROM=F: start every 300 frames from F (to get through the result screens)
      const char* sf = getenv("SHOT_START_FROM");
      if(sf && frame >= atol(sf) && (frame - atol(sf)) % 300 < 6) b |= MD_START;
      md_tg2_set_buttons(g, b);
      if(getenv("SHOT_SMOOTH_FROM")) md_tg2_set_smooth(g, frame >= atol(getenv("SHOT_SMOOTH_FROM")));
      // SHOT_POKE=addr:value:from[,...]: investigation only, sets RAM bytes every frame from
      // a frame (e.g. the place, to reach screens a 20th place never sees)
      const char* pk = getenv("SHOT_POKE");
      for(const char* q = pk; q && *q;) {
        char* e;
        unsigned long adr = strtoul(q, &e, 16);
        unsigned long val = *e == ':' ? strtoul(e + 1, &e, 10) : 0;
        long from = *e == ':' ? strtol(e + 1, &e, 10) : 0;
        if(frame >= from) ((Md*) md_tg2_md(g))->ram[adr & 0xFFFF] = (uint8_t) val;
        q = *e == ',' ? e + 1 : e;
        if(*e != ',') break;
      }
      if(inputCount) md_tg2_set_analog(g, inputLevel[0], inputLevel[1], inputLevel[2]);
      if(getenv("SHOT_ANALOG")) {   // steer,gas,brake levels for modern controls, every frame
        int st = 0, ga = 0, br = 0;
        sscanf(getenv("SHOT_ANALOG"), "%d,%d,%d", &st, &ga, &br);
        md_tg2_set_analog(g, st, ga, br);
      }
      md_tg2_run_frame(g);
      if(getenv("SHOT_SEAM3")) {   // plane B's scroll step from line 207 (the game's) to 208 (ours,
        // fixed and as the copy has it) against the step from 206 to 207, as drawn
        int v[4];
        static long n, badFixed, badRaw;
        if(md_tg2_seam(g, v)) {
          int step = (int16_t) ((uint16_t) (v[1] - v[0]) << 6) >> 6;
          int fixed = (int16_t) ((uint16_t) (v[2] - v[1]) << 6) >> 6;
          int raw = (int16_t) ((uint16_t) (v[3] - v[1]) << 6) >> 6;
          n++;
          if(abs(fixed - step) > 2) badFixed++;
          if(abs(raw - step) > 2) badRaw++;
          if(n % 500 == 0) printf("  seam3: step off by more than 2 in %ld frames fixed, %ld as the copy has it, of %ld\n", badFixed, badRaw, n);
        }
      }
      if(getenv("SHOT_SLOT")) {   // does the copy's road belong to the picture shown? (line 200..207's
        // horizontal scroll, the copy's against the game's in the VRAM)
        const Md* m = md_tg2_md(g);
        uint16_t v[4];
        static long n, off, none;
        if(m->wide.race) {
          n++;
          if(!md_tg2_full_line(g, 207, v)) none++;
          else {
            int base = (m->vdp.reg[13] & 0x3F) << 10, bad = 0;
            for(int L = 180; L < 200; L++) {
              uint16_t hb = (uint16_t) (m->vdp.vram[(base + L * 4 + 2) & 0xFFFF] << 8 | m->vdp.vram[(base + L * 4 + 3) & 0xFFFF]);
              uint16_t c[4];
              md_tg2_full_line(g, L, c);
              if(((hb ^ c[1]) & 0x3FF) != 0) bad++;
            }
            if(bad) {
              off++;
              if(bad > 8 && off < 400 && (off % 40) == 0) {
                printf("  slot frame %ld, game-copy (B) lines 180..207:", frame);
                for(int L = 180; L < 208; L++) {
                  uint16_t hb = (uint16_t) (m->vdp.vram[(base + L * 4 + 2) & 0xFFFF] << 8 | m->vdp.vram[(base + L * 4 + 3) & 0xFFFF]);
                  uint16_t c[4];
                  md_tg2_full_line(g, L, c);
                  printf(" %d", (int16_t) ((hb - c[1]) << 6) >> 6);
                }
                printf("\n");
              }
            }
          }
          if(n % 500 == 0) printf("  slot: %ld frames off, %ld without, in %ld race frames\n", off, none, n);
        }
      }
      if(md_tg2_checkpoint(g)) {
        const Md* m = md_tg2_md(g);
        if(getenv("SHOT_CKPT_TO")) {
          int n = md_tg2_save_state(g, NULL);
          uint8_t* d = malloc((size_t) n);
          md_tg2_save_state(g, d);
          FILE* f = fopen(getenv("SHOT_CKPT_TO"), "wb");
          if(f) { fwrite(d, 1, (size_t) n, f); fclose(f); }
          free(d);
        }
        printf("  checkpoint at frame %ld, sp %06x:", frame, m->cpu.a[7]);
        for(uint32_t q = m->cpu.a[7] & 0xFFFE; q < 0xFFFE; q += 2) printf(" %04x", m->ram[q] << 8 | m->ram[q + 1]);
        printf("\n");
      }
      if(getenv("SHOT_LAT") && frame >= atol(getenv("SHOT_LAT")) && frame < atol(getenv("SHOT_LAT")) + 60) {
        const Md* m = md_tg2_md(g);
        printf("  lat frame %ld: side %d turn %d act %02x c4 %d fe %d\n", frame, (int16_t) (m->ram[0x18CE] << 8 | m->ram[0x18CF]),
               (int16_t) (m->ram[0x18DA] << 8 | m->ram[0x18DB]), m->ram[0x18FA], (int16_t) (m->ram[0x198E] << 8 | m->ram[0x198F]),
               (int16_t) (m->ram[0x19C8] << 8 | m->ram[0x19C9]));
      }
      if(getenv("SHOT_RACEUPD")) {
        static uint32_t last; static long since; static int runs;
        uint32_t u = md_tg2_race_updates(g);
        if(u == last) since++;
        else { if(since > 3 && runs++ < 30) printf("  raceupd gap of %ld frames ending at %ld (h32 %d, mode %d)\n", since, frame, (md_tg2_md(g)->vdp.reg[12] & 1) == 0, md_tg2_md(g)->ram[0x17C5]); since = 0; }
        last = u;
        if(frame == 2300 || frame == 2500) printf("  raceupd at %ld: mode %d\n", frame, md_tg2_md(g)->ram[0x17C5]);
      }
      if(getenv("SHOT_SPEED") && frame % 200 == 0) {
        const Md* m = md_tg2_md(g);
        printf("  speed frame %ld: distance %u, turn %d, place %d\n", frame,
               (unsigned) (m->ram[0x18CA] << 24 | m->ram[0x18CB] << 16 | m->ram[0x18CC] << 8 | m->ram[0x18CD]) >> 7,
               (int16_t) (m->ram[0x18DA] << 8 | m->ram[0x18DB]), m->ram[0x199D]);
      }
      if(getenv("SHOT_STACK") && (frame % 50 == 0 || (frame >= 2010 && frame <= 2018))) {   // where the 68000 is, and the stack's top
        const Md* m = md_tg2_md(g);
        uint32_t sp = m->cpu.a[7];
        printf("  stack frame %ld: pc %06x sp %06x:", frame, m->cpu.pc, sp);
        for(int i = 0; i < 12; i++) {
          uint32_t o = (sp + 2u * (uint32_t) i) & 0xFFFF;
          printf(" %04x", m->ram[o] << 8 | m->ram[o + 1]);
        }
        printf("\n");
      }
      if(getenv("SHOT_BLACK")) {   // frames whose bottom lines (210..223) are mostly black, or whose
        // road lines (150..207) are
        int sw = 0;
        const uint32_t* sp = md_tg2_wide_pixels(g, &sw);
        if(sp && sw > 0 && md_tg2_md(g)->wide.race) {
          static long n, badLow, badMid;
          int blk[2] = {0, 0}, tot[2] = {0, 0};
          for(int y = 150; y < 224; y++) {
            int k = y >= 210;
            for(int x = 0; x < sw; x++) {
              uint32_t c = sp[(size_t) y * sw + x];
              tot[k]++;
              if((c & 0xFFFFFF) == 0) blk[k]++;
            }
          }
          n++;
          bool low = blk[1] * 5 > tot[1], mid = blk[0] * 5 > tot[0];
          if(low) badLow++;
          if(mid) badMid++;
          if((low || mid) && badLow + badMid < 40) printf("  black frame %ld: bottom %d%%, road %d%%\n", frame, blk[1] * 100 / tot[1], blk[0] * 100 / tot[0]);
          if(n % 1000 == 0) printf("  black: bottom %ld, road %ld, of %ld race frames\n", badLow, badMid, n);
        }
      }
      if(getenv("SHOT_SEAM")) {   // the road's edges on line 207 (the game's) and 208 (ours)
        int sw = 0;
        const uint32_t* sp = md_tg2_wide_pixels(g, &sw);
        if(sp && sw > 0 && md_tg2_md(g)->wide.race) {
          int e[2][2];
          for(int k = 0; k < 2; k++) {
            const uint32_t* row = sp + (size_t) (207 + k) * sw;
            int l = -1, r = -1;
            for(int x = 0; x < sw; x++) {
              uint32_t c = row[x];
              int R = (c >> 16) & 255, G = (c >> 8) & 255, B = c & 255;
              bool grey = abs(R - G) < 24 && abs(G - B) < 24 && R > 40 && R < 200;
              if(grey) { if(l < 0) l = x; r = x; }
            }
            e[k][0] = l; e[k][1] = r;
          }
          int dl = e[1][0] - e[0][0], dr = e[1][1] - e[0][1];
          static long seamFrames, seamBad;
          seamFrames++;
          if(e[0][0] >= 0 && e[1][0] >= 0 && (abs(dl) > 10 || abs(dr) > 10)) {
            seamBad++;
            printf("  seam frame %ld: 207 %d..%d, 208 %d..%d\n", frame, e[0][0], e[0][1], e[1][0], e[1][1]);
          }
          if(seamFrames % 500 == 0) printf("  seam: %ld bad in %ld race frames\n", seamBad, seamFrames);
        }
      }
      if(getenv("SHOT_RATE")) {   // new road pictures: the list pointer ($FF231A) swaps once each
        static uint32_t lastList; static long swaps, counted;
        const Md* m = md_tg2_md(g);
        uint32_t list = (uint32_t) m->ram[0x231A] << 24 | m->ram[0x231B] << 16 | m->ram[0x231C] << 8 | m->ram[0x231D];
        if(frame >= 5000) { counted++; if(list != lastList) swaps++; }
        lastList = list;
        if(counted && counted % 600 == 0) printf("  frames %ld..%ld: %ld new road pictures in %ld frames\n", frame - counted + 1, frame, swaps, counted);
      }
      if(getenv("SHOT_SOUND")) {   // the music driver's song request and answer (Z80 $80/$81)
        static int last80 = -1, last81 = -1;
        const Md* m = md_tg2_md(g);
        static uint32_t lastSum;
        uint32_t sum = 0;
        for(int k = 0x300; k < 0x340; k++) sum = sum * 31 + m->zram[k];
        if(sum != lastSum) printf("  frame %ld: z80 program/data changed (%08x)\n", frame, sum);
        lastSum = sum;
        if(m->zram[0x80] != last80 || m->zram[0x81] != last81)
          printf("  frame %ld: z80 $80 %02x $81 %02x\n", frame, m->zram[0x80], m->zram[0x81]);
        last80 = m->zram[0x80];
        last81 = m->zram[0x81];
      }
      md_tg2_get_samples(g, audio, 800, 48000);
    }
    int baseW = 0;
    const uint32_t* base = md_tg2_pixels(g, &baseW);
    char path[1024];
    snprintf(path, sizeof path, "%s_%ld_base.ppm", prefix, frame);
    writePpm(path, base, baseW, MD_TG2_HEIGHT, MD_TG2_WIDTH);
    int wideW = 0;
    const uint32_t* wide = md_tg2_wide_pixels(g, &wideW);
    if(wide && wideW > 0) {
      snprintf(path, sizeof path, "%s_%ld_wide.ppm", prefix, frame);
      writePpm(path, wide, wideW, MD_TG2_HEIGHT, wideW);
    }
    const Md* md = md_tg2_md(g);
    printf("frame %ld: base %d, wide %d, race %d, extra sprites %d\n", frame, baseW, wideW,
           md->wide.race, md->wide.extraCount);
    if(getenv("SHOT_RAM")) {   // the 68000's RAM, to compare with a reference core
      snprintf(path, sizeof path, "%s_%ld_ram.bin", prefix, frame);
      FILE* rf = fopen(path, "wb");
      if(rf) { fwrite(md->ram, 1, sizeof md->ram, rf); fclose(rf); }
    }
    if(getenv("SHOT_A5")) printf("  a5 at lines 1/100/200: %06x %06x %06x\n", lineState[1].a5, lineState[100].a5, lineState[200].a5);
    if(getenv("SHOT_LINES")) {
      for(int y = 0; y < 224; y++) {
        LineState* q = &lineState[y];
        // the plane rows the line reads (y + vscroll, 512 high)
        printf("  line %3d: disp %d win %02x  A hs %3d vs %04x row %3d   B hs %3d vs %04x row %3d\n", y, q->disp, q->win,
               q->hsA, q->vsA, (y + q->vsA) & 511, q->hsB, q->vsB, (y + q->vsB) & 511);
      }
    }
    if(getenv("SHOT_ROAD")) {
      for(int y = 0; y < 224; y++) {
        uint16_t v[4];
        if(!md_tg2_full_line(g, y, v)) { printf("  road %3d: none\n", y); continue; }
        printf("  road %3d: A hs %4d vs %04x row %3d   B hs %4d vs %04x row %3d\n", y, v[0] & 0x3FF, v[2], (y + v[2]) & 511,
               v[1] & 0x3FF, v[3], (y + v[3]) & 511);
      }
    }
    if(getenv("SHOT_OAM")) {
      int sat = (md->vdp.reg[5] & 0x7F) << 9, idx = 0;
      for(int n = 0; n < 80; n++) {
        const uint8_t* e = md->vdp.vram + sat + idx * 8;
        int w0 = e[0] << 8 | e[1], w1 = e[2] << 8 | e[3], w2 = e[4] << 8 | e[5], w3 = e[6] << 8 | e[7];
        printf("  oam %2d: y %4d size %x link %2d tile %04x x %4d\n", idx, (w0 & 0x1FF) - 128,
               (w1 >> 8) & 0xF, w1 & 0x7F, w2, (w3 & 0x1FF) - 128);
        idx = w1 & 0x7F;
        if(idx == 0) break;
      }
      printf("  reg4 %02x reg16 %02x reg7 %02x\n", md->vdp.reg[4], md->vdp.reg[16], md->vdp.reg[7]);
      for(int t = 0x272; t <= 0x273; t++) { printf("  tile %x:", t); for(int i = 0; i < 32; i++) printf("%02x", md->vdp.vram[t * 32 + i]); printf("\n"); }
      int pb = (md->vdp.reg[4] & 7) << 13;
      for(int r = 50; r < 60; r++) {
        printf("  row %d:", r);
        for(int c = 0; c < 64; c += 4) printf(" %04x", md->vdp.vram[pb + r * 128 + c * 2] << 8 | md->vdp.vram[pb + r * 128 + c * 2 + 1]);
        printf("\n");
      }
      {  // plane A whole, as a picture (palette from CRAM)
        char pp[1024]; snprintf(pp, sizeof pp, "%s_%ld_plane%s.ppm", prefix, frame, getenv("SHOT_PLANEB") ? "B" : "A");
        FILE* pf = fopen(pp, "wb");
        int pa = getenv("SHOT_PLANEB") ? (md->vdp.reg[4] & 7) << 13 : (md->vdp.reg[2] & 0x38) << 10;
        fprintf(pf, "P6\n512 512\n255\n");
        for(int y = 0; y < 512; y++) for(int x = 0; x < 512; x++) {
          int e = md->vdp.vram[pa + ((y >> 3) * 64 + (x >> 3)) * 2] << 8 | md->vdp.vram[pa + ((y >> 3) * 64 + (x >> 3)) * 2 + 1];
          int tx = x & 7, ty = y & 7;
          if(e & 0x800) tx = 7 - tx;
          if(e & 0x1000) ty = 7 - ty;
          uint8_t b = md->vdp.vram[((e & 0x7FF) * 32 + ty * 4 + (tx >> 1)) & 0xFFFF];
          int px = (tx & 1) ? (b & 15) : (b >> 4);
          uint8_t rgb[3] = {255, 0, 255};
          if(px) { int ci = ((e >> 13) & 3) * 16 + px; int c = md->vdp.cram[ci * 2] << 8 | md->vdp.cram[ci * 2 + 1];
            rgb[0] = (uint8_t) ((c & 0xE) * 18); rgb[1] = (uint8_t) (((c >> 4) & 0xE) * 18); rgb[2] = (uint8_t) (((c >> 8) & 0xE) * 18); }
          fwrite(rgb, 1, 3, pf);
        }
        fclose(pf);
        int vs = md->vdp.vsram[0] << 8 | md->vdp.vsram[1];
        printf("  vscrollA (end of frame) %d\n", vs);
      }
      {
        const uint8_t* r = md->ram;
        uint32_t lp = (uint32_t) (r[0x1E6] << 24 | r[0x1E7] << 16 | r[0x1E8] << 8 | r[0x1E9]);
        printf("  ylimit $FF1836 %d\n", (int16_t) (r[0x1836] << 8 | r[0x1837]));
        printf("  build $FF231A %08x shown $FF01E6 %08x\n", (unsigned) (r[0x231A] << 24 | r[0x231B] << 16 | r[0x231C] << 8 | r[0x231D]), lp);
        printf("  lines $FF17BC %d horizon $FF2366(-6aa2) %d\n", r[0x17BC] << 8 | r[0x17BD], (int16_t) (r[0x2366] << 8 | r[0x2367]));
        printf("  hint list at %06x (vdp reg10 %02x):", lp, md->vdp.reg[10]);
        for(int k = 0; k < 140; k++) {
          uint32_t a = (lp + (uint32_t) k * 4) & 0xFFFF;
          uint32_t v = (uint32_t) (r[a] << 24 | r[a + 1] << 16 | r[a + 2] << 8 | r[a + 3]);
          printf(" %08x", v);
          if(v == 0xFFFFFFFEu) break;
        }
        printf("\n");
      }
      printf("  fillRows %016llx hscrollA:", (unsigned long long) md->wide.fillRows);
      int hb = (md->vdp.reg[13] & 0x3F) << 10;
      for(int y = 0; y < 224; y += (y >= 96 && y < 136) ? 1 : 8) printf(" %d:%d", y, (md->vdp.vram[hb + y * 4] << 8 | md->vdp.vram[hb + y * 4 + 1]) & 0x3FF);
      printf("\n");
    }
  }
  md_tg2_free(g);
  free(rom);
  return 0;
}
