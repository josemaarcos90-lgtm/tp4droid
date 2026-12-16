// Investigation tool for the Mega Drive Top Gear 2: runs the game to a frame and renders
// the two background planes at 512 pixels wide, capturing the VDP state line by line as
// the machine itself does. Also dumps the state that produced the picture (RAM, VRAM and
// the sprite list) so the wider view can be related to the game's data.
//
//   md_wide --rom <file> [--press <script>] [--hold <button@frame>] [--frames N]
//           --out <prefix>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"

#define WIDE 512
#define TALL 224

typedef struct {
  Md* md;
  int target;              // the frame whose picture is captured
  int x0;                  // first screen column of the wide view
  int forceA;              // if >= 0, draw plane A with this horizontal scroll
  bool rendered[TALL];
  uint32_t img[WIDE * TALL];   // planes A and B, 512 wide
  uint32_t imgA[WIDE * TALL];  // plane A alone
  uint32_t imgB[WIDE * TALL];  // plane B alone
  uint32_t imgFull[256 * TALL]; // full frame with the blanking turned off
  bool full;
  bool fullRendered[TALL];
  uint8_t oam[640];
  uint8_t regs[24];
  uint8_t vram[0x10000];
  uint8_t ram[0x10000];
  uint8_t vsram[0x50];
  uint8_t cram[0x80];
  int lineH[2][TALL];
  int lineV[2][TALL];
  uint8_t lineReg1[TALL], lineReg7[TALL], lineReg12[TALL], lineReg16[TALL];
  uint8_t lineReg17[TALL], lineReg18[TALL];
  bool haveOam;
} Ctx;

static uint16_t word(const MdVdp* v, uint32_t adr) {
  return (uint16_t) ((v->vram[adr & 0xFFFF] << 8) | v->vram[(adr + 1) & 0xFFFF]);
}

static uint32_t cramColour(const MdVdp* v, int index) {
  uint16_t c = (uint16_t) ((v->cram[(index * 2) & 0x7F] << 8) | v->cram[(index * 2 + 1) & 0x7F]);
  uint32_t r = (uint32_t) ((c >> 1) & 7) * 255 / 7;
  uint32_t g = (uint32_t) ((c >> 5) & 7) * 255 / 7;
  uint32_t b = (uint32_t) ((c >> 9) & 7) * 255 / 7;
  return (r << 16) | (g << 8) | b;
}

static int tilePixel(const MdVdp* v, int tile, int pal, int x, int y) {
  uint32_t o = (uint32_t) tile * 32 + (uint32_t) (y * 4) + (uint32_t) (x >> 1);
  uint8_t b = v->vram[o & 0xFFFF];
  int px = (x & 1) ? (b & 0x0F) : (b >> 4);
  return px == 0 ? -1 : pal * 16 + px;
}

typedef struct { int base, cellsW, cellsH; } Plane;

static int cellsOf(int bits) { return bits == 0 ? 32 : bits == 1 ? 64 : 128; }

static Plane planeOf(const MdVdp* v, int b) {
  Plane p;
  p.base = b ? ((v->reg[4] & 0x07) << 13) : ((v->reg[2] & 0x38) << 10);
  p.cellsW = cellsOf(v->reg[16] & 0x03);
  p.cellsH = cellsOf((v->reg[16] >> 4) & 0x03);
  return p;
}

static int planePixel(const MdVdp* v, Plane p, int x, int y, int hscroll, int vscroll, int* high) {
  int w = p.cellsW * 8, h = p.cellsH * 8;
  int sx = (x - hscroll) % w;
  int sy = (y + vscroll) % h;
  if(sx < 0) sx += w;
  if(sy < 0) sy += h;
  uint16_t e = word(v, (uint32_t) p.base + (uint32_t) (((sy >> 3) * p.cellsW) + (sx >> 3)) * 2);
  int tile = e & 0x7FF;
  int pal = (e >> 13) & 3;
  int tx = sx & 7, ty = sy & 7;
  if(e & 0x0800) tx = 7 - tx;
  if(e & 0x1000) ty = 7 - ty;
  *high = (e & 0x8000) != 0;
  return tilePixel(v, tile, pal, tx, ty);
}

static int hscrollFor(const MdVdp* v, int line, int plane, int* raw) {
  int base = (v->reg[13] & 0x3F) << 10;
  int mode = v->reg[11] & 3;
  int entry = mode == 3 ? line : mode == 2 ? (line & ~7) : mode == 1 ? (line & 7) : 0;
  uint16_t e = word(v, (uint32_t) base + (uint32_t) entry * 4 + (uint32_t) plane * 2);
  if(raw) *raw = e & 0x3FF;
  return (int) (e & 0x3FF);
}

static int vscrollFor(const MdVdp* v, int x, int plane) {
  int column = (v->reg[11] & 0x04) ? ((x >> 4) & 0x1F) : 0;
  unsigned o = (unsigned) (column * 4 + plane * 2) % 0x50;
  o &= 0x7E;
  return (v->vsram[o] << 8) | v->vsram[o | 1];
}

enum { RANK_BACKDROP = 0, RANK_B_LOW, RANK_A_LOW, RANK_B_HIGH, RANK_A_HIGH };

// One line of the two planes, with the same scroll and priority rules as md_vdp.c.
static void renderPlaneLine(const MdVdp* v, int y, int x0, int forceA, uint32_t* out,
                            uint32_t* outA, uint32_t* outB, int width, int* hsA, int* hsB,
                            int* vsA, int* vsB) {
  int hsa = hscrollFor(v, y, 0, hsA);
  int hsb = hscrollFor(v, y, 1, hsB);
  int hsaUsed = forceA >= 0 ? forceA : hsa;
  int vsa = vscrollFor(v, 0, 0);
  int vsb = vscrollFor(v, 0, 1);
  if(vsA) *vsA = vsa;
  if(vsB) *vsB = vsb;
  uint32_t back = cramColour(v, v->reg[7] & 0x3F);
  for(int i = 0; i < width; i++) {
    int x = x0 + i;
    uint32_t col = back;
    int rank = RANK_BACKDROP;
    int high = 0;
    int cb = planePixel(v, planeOf(v, 1), x, y, hsb, vsb, &high);
    if(cb >= 0) {
      if(outB) outB[i] = cramColour(v, cb);
      col = cramColour(v, cb);
      rank = high ? RANK_B_HIGH : RANK_B_LOW;
    } else if(outB) outB[i] = 0xFF00FF;

    int ca = planePixel(v, planeOf(v, 0), x, y, hsaUsed, vsa, &high);
    if(ca >= 0) {
      if(outA) outA[i] = cramColour(v, ca);
      int ra = high ? RANK_A_HIGH : RANK_A_LOW;
      if(ra >= rank) col = cramColour(v, ca);
    } else if(outA) outA[i] = 0xFF00FF;
    if(out) out[i] = col;
  }
}

static void onStep(void* arg, Md* md) {
  Ctx* c = arg;
  if(md->frame != c->target) return;
  int line = md->vdp.line;
  if(line < 0 || line >= TALL || c->rendered[line]) return;
  if(md->vdp.lineClock < MD_VISIBLE_CLOCKS) return;
  // The machine draws this line right after the visible clocks, before any hint for it.
  renderPlaneLine(&md->vdp, line, c->x0, c->forceA, c->img + line * WIDE,
                  c->imgA + line * WIDE, c->imgB + line * WIDE, WIDE, &c->lineH[0][line],
                  &c->lineH[1][line], &c->lineV[0][line], &c->lineV[1][line]);
  c->lineReg1[line] = md->vdp.reg[1];
  c->lineReg7[line] = md->vdp.reg[7];
  c->lineReg12[line] = md->vdp.reg[12];
  c->lineReg16[line] = md->vdp.reg[16];
  c->lineReg17[line] = md->vdp.reg[17];
  c->lineReg18[line] = md->vdp.reg[18];
  if(c->full && !c->fullRendered[line]) {
    // Draw the line as the machine would with the display on and no window.
    static MdVdp tmp;
    memcpy(&tmp, &md->vdp, sizeof tmp);
    tmp.reg[1] |= 0x40;
    tmp.reg[17] = 0x9F;
    tmp.reg[18] = 0x9F;
    md_renderLine(&tmp, line, c->imgFull + line * 256, 256);
    c->fullRendered[line] = true;
  }
  c->rendered[line] = true;
  if(line == TALL - 1) {
    // The last visible line: the state that drew this frame, before the vblank updates.
    int base = (md->vdp.reg[5] & 0x7F) << 9;
    for(int i = 0; i < 640; i++) c->oam[i] = md->vdp.vram[(base + i) & 0xFFFF];
    memcpy(c->regs, md->vdp.reg, sizeof c->regs);
    memcpy(c->vram, md->vdp.vram, sizeof c->vram);
    memcpy(c->ram, md->ram, sizeof c->ram);
    memcpy(c->vsram, md->vdp.vsram, sizeof c->vsram);
    memcpy(c->cram, md->vdp.cram, sizeof c->cram);
    c->haveOam = true;
  }
}

static void writePpmStride(const char* path, const uint32_t* img, int w, int h, int stride) {
  FILE* o = fopen(path, "wb");
  if(o == NULL) { perror(path); return; }
  fprintf(o, "P6\n%d %d\n255\n", w, h);
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++) {
      uint32_t c = img[y * stride + x];
      uint8_t rgb[3] = {(uint8_t) (c >> 16), (uint8_t) (c >> 8), (uint8_t) c};
      fwrite(rgb, 1, 3, o);
    }
  fclose(o);
}

static void writePpm(const char* path, const uint32_t* img, int w, int h) {
  writePpmStride(path, img, w, h, w);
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
  int x0 = 0;
  int forceA = -1;
  bool full = false;
  long frames = 3700;
  Press press[64];
  int pressCount = 0;
  Hold hold[8];
  int holdCount = 0;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--out") == 0 && next) outPrefix = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frames = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--x0") == 0 && next) x0 = atoi(argv[++i]);
    else if(strcmp(argv[i], "--forceA") == 0 && next) forceA = atoi(argv[++i]);
    else if(strcmp(argv[i], "--full") == 0) full = true;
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
    fprintf(stderr, "usage: md_wide --rom <file> --out <prefix> [--frames N] [--press script]\n");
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
  Ctx* c = calloc(1, sizeof(Ctx));
  c->md = md;
  c->target = (int) frames - 1;
  c->x0 = x0;
  c->forceA = forceA;
  c->full = full;
  md->stepHook = onStep;
  md->stepCtx = c;

  for(long i = 0; i < frames; i++) {
    uint16_t held = 0;
    for(int k = 0; k < pressCount; k++)
      if(i >= press[k].frame && i < press[k].frame + press[k].count) held |= press[k].button;
    for(int k = 0; k < holdCount; k++)
      if(i >= hold[k].from) held |= hold[k].button;
    md->padButtons[0] = held;
    md_runFrame(md);
  }

  char path[1024];
  snprintf(path, sizeof path, "%s_512.ppm", outPrefix);
  writePpm(path, c->img, WIDE, TALL);
  snprintf(path, sizeof path, "%s_A.ppm", outPrefix);
  writePpm(path, c->imgA, WIDE, TALL);
  snprintf(path, sizeof path, "%s_B.ppm", outPrefix);
  writePpm(path, c->imgB, WIDE, TALL);
  snprintf(path, sizeof path, "%s_256.ppm", outPrefix);
  writePpmStride(path, md->pixels, 256, TALL, 320);
  if(c->full) {
    snprintf(path, sizeof path, "%s_full.ppm", outPrefix);
    writePpm(path, c->imgFull, 256, TALL);
  }
  snprintf(path, sizeof path, "%s_ram.bin", outPrefix);
  { FILE* o = fopen(path, "wb"); if(o) { fwrite(c->ram, 1, sizeof c->ram, o); fclose(o); } }
  snprintf(path, sizeof path, "%s_vram.bin", outPrefix);
  { FILE* o = fopen(path, "wb"); if(o) { fwrite(c->vram, 1, sizeof c->vram, o); fclose(o); } }
  snprintf(path, sizeof path, "%s_vsram.bin", outPrefix);
  { FILE* o = fopen(path, "wb"); if(o) { fwrite(c->vsram, 1, sizeof c->vsram, o); fclose(o); } }
  snprintf(path, sizeof path, "%s_cram.bin", outPrefix);
  { FILE* o = fopen(path, "wb"); if(o) { fwrite(c->cram, 1, sizeof c->cram, o); fclose(o); } }
  snprintf(path, sizeof path, "%s_lines.txt", outPrefix);
  {
    FILE* o = fopen(path, "w");
    if(o) {
      fprintf(o, "regs at last visible line:");
      for(int i = 0; i < 24; i++) fprintf(o, " %02x=%02x", i, c->regs[i]);
      fprintf(o, "\nline hscrollA hscrollB vscrollA vscrollB reg1 reg7 reg12 reg16 reg17 reg18\n");
      for(int y = 0; y < TALL; y++)
        fprintf(o, "%d %d %d %d %d %d %d %d %d %d %d\n", y, c->lineH[0][y], c->lineH[1][y],
                c->lineV[0][y], c->lineV[1][y], c->lineReg1[y], c->lineReg7[y], c->lineReg12[y],
                c->lineReg16[y], c->lineReg17[y], c->lineReg18[y]);
      fclose(o);
    }
  }
  // Sprite list, walking the link chain from the OAM. Coordinates are as the VDP sees them
  // (y and x are the stored values; the picture is at x-128, y-128).
  snprintf(path, sizeof path, "%s_oam.txt", outPrefix);
  {
    FILE* o = fopen(path, "w");
    if(o) {
      int index = 0, drawn = 0;
      fprintf(o, "index y x tile h w priority link\n");
      for(int n = 0; n < 80 && drawn < 80; n++) {
        const uint8_t* e = c->oam + index * 8;
        uint16_t w0 = (uint16_t) ((e[0] << 8) | e[1]);
        uint16_t w1 = (uint16_t) ((e[2] << 8) | e[3]);
        uint16_t w2 = (uint16_t) ((e[4] << 8) | e[5]);
        uint16_t w3 = (uint16_t) ((e[6] << 8) | e[7]);
        int y = (w0 & 0x3FF) - 128;
        int x = (w3 & 0x3FF) - 128;
        int cw = ((w1 >> 10) & 3) + 1;
        int ch = ((w1 >> 8) & 3) + 1;
        int link = w1 & 0x7F;
        fprintf(o, "%d %d %d %d %d %d %d %d\n", index, y, x, w2 & 0x7FF, ch, cw,
                (w2 >> 15) & 1, link);
        drawn++;
        if(link == 0 || link <= index) break;
        index = link;
      }
      fclose(o);
    }
  }
  printf("frame %d: 512-wide planes written with prefix %s\n", c->target, outPrefix);
  printf("  regs at last visible line:");
  for(int i = 0; i < 24; i++) printf(" %02x=%02x", i, c->regs[i]);
  printf("\n");
  printf("  hscroll A lines 128..208: %d .. %d\n", c->lineH[0][128], c->lineH[0][208]);

  free(c);
  md_free(md);
  free(rom);
  return 0;
}
