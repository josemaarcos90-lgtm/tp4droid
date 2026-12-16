// The Mega Drive Top Gear 2's frame upload, translated from its 68000 code (see md_port.h).
//
// $4A24 runs in the vertical interrupt ($4714) when the race frame is ready (-$5FE4): it sends
// what $67B6 built to the VDP, each by DMA from the 68000's memory (a6 the VDP's ports):
// - $194 words from $FF386A to VRAM $B820, then the DMA $B85E set up at -$6142;
// - the car tiles' DMA entries -$60CC, -$60C6 and -$60B8 ($6240 / $6980), noting -$60BF/-$60C0;
// - the two cars' tile buffers ($FF88C6.., eleven rows each, when -$60C0 / -$60BF);
// - the shadows -$6062 / -$605C, the dashboard's digits (-$683E, -$63E6: DMA and nine
//   rows written by hand);
// then it swaps the double-buffered tables (-$60E8/-$60EC, -$60DA/-$60DE), and in a race sets
// the backdrop colour (-$685C) and the scroll of player 2's half.
//
// $E4A0 runs instead when the frame isn't ready: the dashboard's pieces (one car a frame),
// the rev counter and the speedometer needles.
//
// -$6082/-$6080/-$607E add up the words sent, for $4714's peak (-$6084).
// Every register, flag and byte (VDP included) ends as the original leaves it.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static uint16_t var(Md* md, int32_t off) { return var16(md, off); }
// The VDP's ports, through the bus as the 68000 reaches them (a long is two words).
static void ctlW(Md* md, uint16_t v) { md_write16(md, A[6] + 4, v); nzw(md, v); }
static void ctlL(Md* md, uint32_t v) {
  md_write16(md, A[6] + 4, (uint16_t) (v >> 16));
  md_write16(md, A[6] + 6, (uint16_t) v);
  nzl(md, v);
}
static void dataL(Md* md, uint32_t v) {
  md_write16(md, A[6], (uint16_t) (v >> 16));
  md_write16(md, A[6] + 2, (uint16_t) v);
  nzl(md, v);
}
// add.w to a variable: every flag.
static void addVar(Md* md, int32_t off, uint16_t v) { ww(md, A3(md, off), addw(md, var(md, off), v)); }
// The DMA's last word through -$6052, as the original sends it.
static void go(Md* md, uint16_t cmd) {
  pw(md, A3(md, -0x6052), cmd);
  ctlW(md, var(md, -0x6052));
}
// Until the VDP's DMA bit (status bit 1) is clear: a 68000 DMA is done at once.
static void wait(Md* md) {
  for(int i = 0; i < 1000000; i++) {
    mw(md, 0, md_read16(md, A[6] + 4));
    mw(md, 0, W(0) & 2);
    if(eq(md)) return;
  }
}
static uint32_t takeL(Md* md) { uint32_t v = rl(md, A[0]); A[0] += 4; return v; }
static uint16_t takeW(Md* md) { uint16_t v = rw(md, A[0]); A[0] += 2; return v; }

// A DMA entry of six bytes (its command word first) to the tiles at dest.
static bool tileEntry(Md* md, int32_t list, uint16_t dest) {
  A[0] = A3(md, list);
  mw(md, 0, takeW(md));
  if(eq(md)) return false;
  ctlW(md, W(0));
  ctlL(md, takeL(md));
  ctlL(md, 0x93009402);
  ctlW(md, dest);
  go(md, 0x80);
  wait(md);
  return true;
}

// A car's tile buffer: eleven rows of $18 words, from source $C463 (or $C4E7) on.
static void carRows(Md* md, uint16_t source) {
  for(int k = 0; k < 11; k++) {
    uint16_t s = (uint16_t) (source + 12 * k);
    ctlL(md, 0x930C9400);
    ctlL(md, 0x95009600u | ((uint32_t) (s & 0xFF) << 16) | (s >> 8));
    ml(md, 7, 0x977F4014u + 0x80u * (uint32_t) k);
    D[7] = setlo(D[7], addw(md, W(7), W(1)));
    ctlL(md, D[7]);
    go(md, 0x83);
    wait(md);
  }
  addVar(md, -0x6082, 0x108);
}

static void shadow(Md* md, int32_t list, uint16_t dest) {
  A[0] = A3(md, list);
  mw(md, 0, takeW(md));
  if(eq(md)) return;
  ctlW(md, W(0));
  ctlL(md, takeL(md));
  ctlL(md, 0x93809400);
  ctlW(md, dest);
  go(md, 0x80);
  wait(md);
}

// The dashboard's digits: a DMA, then nine rows of three longs from `from`.
static void digits(Md* md, uint32_t source, uint32_t dest, uint32_t from, uint32_t rows) {
  ctlL(md, 0x93409400);
  ctlL(md, source);
  ctlL(md, dest);
  go(md, 0x83);
  A[0] = from;
  wait(md);
  for(uint32_t g = 0; g < 9; g++) {
    ctlL(md, rows + 0x200000u * g);
    for(int i = 0; i < 3; i++) dataL(md, takeL(md));
  }
}

static void swapVars(Md* md, int32_t a, int32_t b) {
  mw(md, 0, var(md, a));
  pw(md, A3(md, a), var(md, b));
  pw(md, A3(md, b), W(0));
}

void md_port_upload(Md* md) {
  ctlL(md, 0x93949401);
  ctlL(md, 0x9535969C);
  ctlL(md, 0x977F7820);
  go(md, 0x82);
  addVar(md, -0x6082, 0x348);
  wait(md);
  // The sprite list's DMA, as $B85E set it up.
  A[0] = A3(md, -0x6142);
  mw(md, 7, takeW(md));
  if(!eq(md)) {
    ctlL(md, takeL(md));
    ctlL(md, takeL(md));
    ctlL(md, takeL(md));
    ctlW(md, rw(md, A[0]));
    addVar(md, -0x6082, W(7));
    wait(md);
  }
  mw(md, 1, 0x280);
  if(tileEntry(md, -0x60CC, 0x6240)) addVar(md, -0x6080, 0x400);
  if(tileEntry(md, -0x60C6, 0x6980)) {
    addVar(md, -0x607E, 0x400);
    wb(md, A3(md, -0x60BF), 0xFF);
  }
  A[0] = A3(md, -0x60B8);
  mw(md, 0, takeW(md));
  if(!eq(md)) {
    pw(md, A[0] - 2, 0);
    ctlW(md, W(0));
    ctlL(md, takeL(md));
    mw(md, 1, takeW(md));
    ctlL(md, takeL(md));
    ctlW(md, 0x6240);
    go(md, 0x80);
    wait(md);
    addVar(md, -0x6080, W(1));
    wb(md, A3(md, -0x60C0), 0xFF);
    wb(md, A3(md, -0x6868), 0xFF);
  }
  nzb(md, rb(md, A3(md, -0x60C0)));
  if(!eq(md)) {
    mw(md, 1, 0);
    nzw(md, var(md, -0x6B6A));
    if(eq(md)) mw(md, 1, 0x40);
    carRows(md, 0xC463);
  }
  nzb(md, rb(md, A3(md, -0x60BF)));
  if(!eq(md)) {
    mw(md, 1, 0x40);
    carRows(md, 0xC4E7);
  }
  shadow(md, -0x6062, 0x71E0);
  shadow(md, -0x605C, 0x72E0);
  nzw(md, var(md, -0x683E));
  if(!eq(md)) digits(md, 0x95E5968D, 0x977F4580, 0xFF1C4A, 0x70C00000);
  nzw(md, var(md, -0x63E6));
  if(!eq(md)) digits(md, 0x95119690, 0x977F4600, 0xFF20A2, 0x70D00000);
  swapVars(md, -0x60E8, -0x60EC);
  swapVars(md, -0x60DA, -0x60DE);
  nzw(md, var(md, -0x610E));
  if(!eq(md)) return;
  // $51C0: the backdrop colour, when it changed.
  mw(md, 0, var(md, -0x685C));
  cmpw(md, W(0), var(md, -0x685A));
  if(!eq(md)) {
    ctlL(md, 0xC0340000);
    md_write16(md, A[6], W(0));
    nzw(md, W(0));
    pw(md, A3(md, -0x685A), W(0));
    pw(md, 0xFF017A, W(0));
  }
  nzw(md, var(md, -0x6B6A));
  if(eq(md)) return;
  // Player 2's half: its scroll into both line lists.
  mw(md, 0, var(md, -0x6404));
  A[0] = rl(md, A3(md, -0x60EA)) + rl(md, A3(md, -0x611E));
  pw(md, A[0], W(0));
  A[0] = rl(md, A3(md, -0x60DC)) + rl(md, A3(md, -0x611E));
  pw(md, A[0], W(0));
  pw(md, A3(md, -0x6402), W(0));
  pw(md, 0xFF017C, W(0));
}

// $E696 / $ED0A: a car's dashboard pieces. Bit k of d6 sends piece k (six bytes of DMA
// registers each from the list) to its place; d4 counts the words.
typedef struct { uint16_t len, dest, words; } Piece;
static const Piece pieces[2][28] = {
  {{0x20, 0x40A0, 0x40}, {0x20, 0x4100, 0x40}, {0x20, 0x4180, 0x40}, {0x14, 0x4200, 0x28},
   {0x10, 0x4280, 0x20}, {0x10, 0x4300, 0x20}, {0x1C, 0x4228, 0x38}, {0x1C, 0x42A8, 0x38},
   {0x1C, 0x4328, 0x38}, {0x10, 0x4380, 0x20}, {0x10, 0x43E0, 0x20}, {0x10, 0x4440, 0x20},
   {0x10, 0x44A0, 0x20}, {0x10, 0x4500, 0x20}, {0x10, 0x4560, 0x20}, {0x10, 0x45C0, 0x20},
   {0x10, 0x43C0, 0x20}, {0x10, 0x4420, 0x20}, {0x10, 0x4480, 0x20}, {0x10, 0x44E0, 0x20},
   {0x10, 0x4540, 0x20}, {0x10, 0x45A0, 0x20}, {0xC0, 0x4620, 0x180}, {0x20, 0x4E60, 0x40},
   {0x1C, 0x4FA8, 0x38}, {0x1C, 0x4FE8, 0x38}, {0x10, 0x5028, 0x20}, {0x10, 0x5068, 0x20}},
  {{0x20, 0x50C0, 0x40}, {0x20, 0x5120, 0x40}, {0x20, 0x51A0, 0x40}, {0x14, 0x5220, 0x28},
   {0x10, 0x52A0, 0x20}, {0x10, 0x5320, 0x20}, {0x1C, 0x5248, 0x38}, {0x1C, 0x52C8, 0x38},
   {0x1C, 0x5348, 0x38}, {0x10, 0x53A0, 0x20}, {0x10, 0x5400, 0x20}, {0x10, 0x5460, 0x20},
   {0x10, 0x54C0, 0x20}, {0x10, 0x5520, 0x20}, {0x10, 0x5580, 0x20}, {0x10, 0x55E0, 0x20},
   {0x10, 0x53E0, 0x20}, {0x10, 0x5440, 0x20}, {0x10, 0x54A0, 0x20}, {0x10, 0x5500, 0x20},
   {0x10, 0x5560, 0x20}, {0x10, 0x55C0, 0x20}, {0xC0, 0x5640, 0x180}, {0x20, 0x5E80, 0x40},
   {0x1C, 0x5FC8, 0x38}, {0x1C, 0x6008, 0x38}, {0x10, 0x6048, 0x20}, {0x10, 0x6088, 0x20}},
};

static void dashPieces(Md* md, int car) {
  A[0] = car ? 0xFF87F6 : 0xFF874E;
  mw(md, 5, 6);
  mw(md, 7, 0);
  mw(md, 4, 0);
  for(int k = 0; k < 28; k++) {
    btst(md, D[6], W(7) & 31);
    if(!eq(md)) {
      const Piece* p = &pieces[car][k];
      ctlL(md, 0x93009400u | (uint32_t) p->len << 16);
      ctlL(md, takeL(md));
      ctlW(md, takeW(md));
      ctlW(md, p->dest);
      go(md, 0x80);
      D[4] = setlo(D[4], addw(md, W(4), p->words));
      wait(md);
    } else {
      A[0] += sx(W(5));
    }
    D[7] = setlo(D[7], addw(md, W(7), 1));
  }
  wl(md, A3(md, car ? -0x6076 : -0x607A), 0);
  nzl(md, 0);
  addVar(md, car ? -0x607E : -0x6080, W(4));
  wb(md, A3(md, car ? -0x6448 : -0x68A0), 0xFF);
}

// A bsr: the return address on the stack while the routine runs.
static void bsr(Md* md, void (*fn)(Md*, int), int arg, uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  fn(md, arg);
  A[7] += 4;
}

// A car's speedometer needle (-$6890.. for player 1, -$6438.. for player 2): one DMA of
// $10 words a frame, then the next one set up, -$689B / -$6443 counting them.
static void needle(Md* md, int32_t base) {
  // base: the DMA registers; base-4 the source, base-6 the VRAM address, base-$B the count.
  nzb(md, rb(md, A3(md, base - 0xB)));
  if(eq(md)) return;
  A[0] = A3(md, base);
  ctlL(md, 0x93109400);
  ctlL(md, takeL(md));
  ctlL(md, takeL(md));
  ctlW(md, takeW(md));
  wait(md);
  uint8_t n = rb(md, A3(md, base - 0xB));
  uint16_t f = subFlags(n, 1, 0x80);
  setAll(md, f | (f & FC ? FX : 0));
  wb(md, A3(md, base - 0xB), (uint8_t) (n - 1));
  if(eq(md)) return;
  A[0] = rl(md, A3(md, base - 4)) + 0x20;
  wl(md, A3(md, base - 4), A[0]);
  nzl(md, A[0]);
  ml(md, 1, A[0]);
  D[1] = lsrl(md, D[1], 1);
  mw(md, 0, 0x9500);
  D[0] = setb(D[0], (uint8_t) D[1]);
  nzb(md, (uint8_t) D[1]);
  D[0] = swapl(md, D[0]);
  D[1] = lsrl(md, D[1], 8);
  mw(md, 0, 0x9600);
  D[0] = setb(D[0], (uint8_t) D[1]);
  nzb(md, (uint8_t) D[1]);
  D[1] = lsrl(md, D[1], 8);
  mw(md, 1, W(1) & 0x7F);
  mw(md, 1, W(1) | 0x9700);
  wl(md, A3(md, base), D[0]);
  nzl(md, D[0]);
  pw(md, A3(md, base + 4), W(1));
  mw(md, 0, var(md, base - 6));
  D[0] = setlo(D[0], addw(md, W(0), 0x20));
  pw(md, A3(md, base - 6), W(0));
  A[7] -= 2;
  pw(md, A[7], W(0));
  mw(md, 0, W(0) & 0x3FFF);
  btst(md, D[0], 14);
  D[0] |= 1u << 14;
  D[0] = swapl(md, D[0]);
  mw(md, 0, rw(md, A[7]));
  A[7] += 2;
  D[0] = setlo(D[0], lsrw(md, W(0), 8));
  D[0] = setlo(D[0], lsrw(md, W(0), 6));
  mw(md, 0, W(0) | 0x80);
  wl(md, A3(md, base + 6), D[0]);
  nzl(md, D[0]);
}

void md_port_dashUpload(Md* md) {
  mw(md, 2, var(md, -0x6D7A));
  nzw(md, W(2));
  if(eq(md)) return;
  md_port_call(md, 0x119A, 0xE4B0);   // the Z80 off the bus
  uint16_t r = rw(md, 0xFF0108) | 0x10;
  pw(md, 0xFF0108, r);
  ctlW(md, rw(md, 0xFF0108));
  mw(md, 1, var(md, -0x60CE));
  D[1] = setlo(D[1], addw(md, W(1), 1));
  pw(md, A3(md, -0x60CE), W(1));
  D[1] = setlo(D[1], lsrw(md, W(1), 1));
  if(!flag(md, FC)) {
    ml(md, 6, rl(md, A3(md, -0x607A)));
    if(!eq(md)) {
      nzw(md, var(md, -0x6080));
      if(eq(md)) bsr(md, dashPieces, 0, 0xE4E4);
    }
  } else {
    D[2] = setlo(D[2], subw(md, W(2), 1));
    if(!eq(md)) {
      ml(md, 6, rl(md, A3(md, -0x6076)));
      if(!eq(md)) {
        nzw(md, var(md, -0x607E));
        if(eq(md)) bsr(md, dashPieces, 1, 0xE502);
      }
    }
  }
  // The rev counter's tiles.
  A[0] = 0xFF88AE;
  nzw(md, rw(md, A[0] + 6));
  if(!eq(md)) {
    ctlL(md, 0x93409400);
    ctlL(md, takeL(md));
    ctlW(md, takeW(md));
    ctlW(md, 0x61C0);
    go(md, 0x80);
    wait(md);
    addVar(md, -0x6082, 0x80);
  }
  needle(md, -0x6890);
  needle(md, -0x6438);
  r = rw(md, 0xFF0108) & 0xFFEF;
  pw(md, 0xFF0108, r);
  ctlW(md, rw(md, 0xFF0108));
  md_write16(md, 0xA11100, 0);   // the Z80 back on the bus
  nzw(md, 0);
}
