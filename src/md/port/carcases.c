// The Mega Drive Top Gear 2's cars in their rarer states, translated from its 68000 code (see
// md_port.h). $A544 (roadside.c) sends a car here instead of its plain sprite:
// - $A59C when -$6C2E is set: a car seen from behind at a slant (tiles from $E3064 by -$6B08,
//   then $A796 puts its six sprites in the list);
// - $A940 / $A9B2 (player 1 / 2) when -$6866 is set: a spinning car, its frame from the table
//   at $A978 ($AEC0, the plain view, for frame 0);
// - $AB02 / $AB52 when -$6864 is set: a car rolling over, its frame from $ABB0 ($AC4C: its
//   shadow's two sprites; $ACF2: the big frames).
// The frame's tiles go to the VRAM by a DMA entry at a4 when the frame changed (-$6088 or
// -$6086 keep the last one), and its tile words into the car's buffer ($A8E8 cleared it).
//
// Written instruction by instruction: every register, flag and byte ends as the original
// leaves it (the stack below the entry is the original's scratch).

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
static void aw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], addw(md, W(r), v)); }
static void sw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], subw(md, W(r), v)); }
static void andw(Md* md, int r, uint16_t m) { mw(md, r, (uint16_t) (W(r) & m)); }
static void orw(Md* md, int r, uint16_t m) { mw(md, r, (uint16_t) (W(r) | m)); }
static void eorw(Md* md, int r, uint16_t m) { mw(md, r, (uint16_t) (W(r) ^ m)); }
static void swp(Md* md, int r) { D[r] = swapl(md, D[r]); }
static void cw(Md* md, int r, uint16_t v) { cmpw(md, W(r), v); }
static bool dbra(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) (W(r) - 1)); return W(r) != 0xFFFF; }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static uint16_t var(Md* md, int32_t off) { return var16(md, off); }

// asr.w #n: X and C the last bit out, V clear.
static void asr_(Md* md, int r, int n) {
  uint16_t v = W(r);
  uint16_t res = (uint16_t) ((int16_t) v >> n);
  bool c = ((int16_t) v >> (n - 1)) & 1;
  D[r] = setlo(D[r], res);
  setAll(md, (c ? FX | FC : 0) | (res & 0x8000 ? FN : 0) | (res == 0 ? FZ : 0));
}
// asl.w #n: X and C the last bit out, V when the top bit changed on the way.
static void asl_(Md* md, int r, int n) {
  uint16_t v = W(r);
  uint16_t res = (uint16_t) (v << n);
  bool c = (v >> (16 - n)) & 1;
  uint16_t top = (uint16_t) (0xFFFF << (15 - n));
  bool over = (v & top) != 0 && (v & top) != top;
  D[r] = setlo(D[r], res);
  setAll(md, (c ? FX | FC : 0) | (res & 0x8000 ? FN : 0) | (res == 0 ? FZ : 0) | (over ? FV : 0));
}
static void lsr_(Md* md, int r, int n) { D[r] = setlo(D[r], lsrw(md, W(r), n)); }
static void lsl_(Md* md, int r, int n) { D[r] = setlo(D[r], lslw(md, W(r), n)); }

// A sprite of the list: the four words written backwards at a(r).
static void sprite(Md* md, int r, uint16_t x, uint16_t tile, uint16_t size, uint16_t y) {
  A[r] -= 2; pw(md, A[r], x);
  A[r] -= 2; pw(md, A[r], tile);
  A[r] -= 2; pw(md, A[r], size);
  A[r] -= 2; pw(md, A[r], y);
}

// The DMA source of a1 as $95/$96/$97 words: d(lo) = $95xx$96xx, d(hi) the $97 word.
static void dmaSource(Md* md, int lo, int hi) {
  ml(md, hi, A[1]);
  D[hi] = lsrl(md, D[hi], 1);
  mw(md, lo, 0x9500);
  mb(md, lo, (uint8_t) D[hi]);
  swp(md, lo);
  D[hi] = lsrl(md, D[hi], 8);
  mw(md, lo, 0x9600);
  mb(md, lo, (uint8_t) D[hi]);
  D[hi] = lsrl(md, D[hi], 8);
  andw(md, hi, 0x7F);
  orw(md, hi, 0x9700);
}

static void bsr(Md* md, MdPortFn* fn) {
  A[7] -= 4;
  fn(md);
  A[7] += 4;
}

// $A8C4: player 2's car's clipping limits.
static void carLimitsP2(Md* md) {
  pw(md, A3(md, -0x60BC), 0x8000);
  pw(md, A3(md, -0x60BA), 0x8000);
  pw(md, A3(md, -0x6C22), 0x80);
  mw(md, 3, 0x5E);
  pw(md, A3(md, -0x6C1C), W(3));
  pw(md, A3(md, -0x6BD2), W(3));
  pw(md, A3(md, -0x5FBA), 0);
}

// $A796: the slanted car's six sprites (d0, d1, d2: their x, y and tile, the high words
// for the second group), then the buffer cleared.
static void slantSprites(Md* md) {
  swp(md, 1);
  pw(md, A3(md, -0x6C1C), W(1));
  swp(md, 1);
  pw(md, A3(md, -0x6C20), 0);
  A[0] = rl(md, A3(md, -0x60F2));
  mw(md, 3, var(md, -0x6130));
  cw(md, 3, var(md, -0x612A));
  if(!le(md)) {
    mw(md, 4, W(3));
    asl_(md, 4, 3);
    A[0] += sx(W(4));
    sw(md, 1, 0x10);
    mw(md, 4, var(md, -0x6120));
    andw(md, 4, 0x8000);
    orw(md, 2, W(4));
    mw(md, 5, 0x900);
    sprite(md, 0, W(0), W(2), W(5), W(1));
    aw(md, 0, 0x18);
    mw(md, 5, 0x900);
    aw(md, 2, 6);
    sprite(md, 0, W(0), W(2), W(5), W(1));
    swp(md, 0);
    swp(md, 1);
    swp(md, 2);
    sw(md, 1, 0x28);
    mw(md, 7, var(md, -0x6B90));
    andw(md, 7, 3);
    D[7] = setlo(D[7], rorw(md, W(7), 3));
    mw(md, 4, var(md, -0x6120));
    andw(md, 4, 0x8000);
    orw(md, 2, W(4));
    orw(md, 2, W(7));
    mw(md, 6, W(0));
    mw(md, 5, 0xC00);
    sprite(md, 0, W(0), W(2), W(5), W(1));
    aw(md, 0, 0x20);
    eorw(md, 2, 0x800);
    sprite(md, 0, W(0), W(2), W(5), W(1));
    eorw(md, 2, 0x800);
    aw(md, 2, 4);
    aw(md, 1, 8);
    mw(md, 5, 0xF00);
    sprite(md, 0, W(6), W(2), W(5), W(1));
    eorw(md, 2, 0x800);
    sprite(md, 0, W(0), W(2), W(5), W(1));
    sw(md, 3, 6);
    cw(md, 3, var(md, -0x612A));
    if(!lt(md)) pw(md, A3(md, -0x6130), W(3));
  }
  bsr(md, md_port_clearCarTiles);
}

// $A59C: a car seen at a slant.
void md_port_carTurned(Md* md) {
  pw(md, A3(md, -0x60B8), 0);
  mw(md, 0, var(md, -0x6B08));
  asr_(md, 0, 6);
  andw(md, 0, 0x3C);
  A[1] = 0xE3064;
  A[0] = 0xA854;
  A[1] += sx(rw(md, A[0] + sx(W(0)) + 2));
  mw(md, 0, rw(md, A[0] + sx(W(0))));
  aw(md, 0, 0x20);
  mw(md, 1, var(md, -0x6088));
  pw(md, A3(md, -0x610A), W(1));
  cw(md, 0, W(1));
  if(!eq(md)) {
    pw(md, A3(md, -0x6088), W(0));
    pw(md, A3(md, -0x610A), W(0));
    dmaSource(md, 0, 1);
    A[1] = A3(md, -0x60CC);
    pl(md, A[1], D[0]); A[1] += 4;
    pw(md, A[1], W(1)); A[1] += 2;
  }
  mw(md, 0, 0xE0);
  swp(md, 0);
  mw(md, 0, 0xE8);
  mw(md, 1, var(md, -0x6C2E));
  asr_(md, 1, 8);
  asr_(md, 1, 2);
  D[1] = setlo(D[1], negw(md, W(1)));
  mw(md, 2, 0x14E);
  nzw(md, var(md, -0x6B6A));
  if(!eq(md)) mw(md, 2, 0xE6);
  aw(md, 1, W(2));
  swp(md, 1);
  mw(md, 1, W(2));
  mw(md, 2, 0x112);
  swp(md, 2);
  mw(md, 2, 0x126);
  bsr(md, slantSprites);
}

// $A9EA: a frame d6 (its low byte the frame, its high byte the mirror bits; d5 the last one
// + base, d7 the tile base) into the buffer: rows of five tile words.
static void spinFrame(Md* md) {
  uint16_t k5 = W(5), k6 = W(6), k7 = W(7);
  bsr(md, md_port_clearCarTiles);
  D[5] = sx(k5); D[6] = sx(k6); D[7] = sx(k7);
  mw(md, 0, W(6));
  andw(md, 0, 0xFF);
  mw(md, 2, W(0));
  andw(md, 6, 0xFF00);
  aw(md, 0, W(0));
  mw(md, 1, W(0));
  aw(md, 0, W(0));
  aw(md, 0, W(1));
  A[2] = 0xE70C4;
  andw(md, 5, 0xFF);
  sw(md, 5, 0x40);
  cw(md, 2, W(5));
  if(!eq(md)) {
    A[1] = 0xE4464 + sx(rw(md, A[2] + sx(W(0)) + 2));
    dmaSource(md, 1, 2);
    pl(md, A[4], D[1]); A[4] += 4;
    pw(md, A[4], W(2)); A[4] += 2;
    mw(md, 1, rw(md, A[2] + sx(W(0)) + 4));
    pw(md, A[4], W(1)); A[4] += 2;
    lsr_(md, 1, 1);
    uint16_t half = W(1);
    andw(md, 1, 0xFF);
    orw(md, 1, 0x9300);
    swp(md, 1);
    mw(md, 1, half);
    lsr_(md, 1, 8);
    andw(md, 1, 0xFF);
    orw(md, 1, 0x9400);
    pl(md, A[4], D[1]); A[4] += 4;
  }
  A[1] = 0xE6D04 + sx(rw(md, A[2] + sx(W(0))));
  nzw(md, W(6));
  if(!eq(md)) {
    A[0] += 0x16;
    mw(md, 5, 0x7A);
  } else {
    mw(md, 5, 0x76);
  }
  mw(md, 1, 0x8002);
  mw(md, 2, var(md, -0x6B90));
  andw(md, 2, 3);
  D[2] = setlo(D[2], rorw(md, W(2), 3));
  orw(md, 2, 0x8111);
  aw(md, 2, W(7));
  mw(md, 4, 0x18);
  mw(md, 7, 0xB);
  A[0] += 0x90;
  do {
    for(int i = 0; i < 5; i++) {
      mw(md, 0, rw(md, A[1])); A[1] += 2;
      if(!eq(md)) {
        eorw(md, 0, W(6));
        aw(md, 0, W(2));
      } else {
        mw(md, 0, W(1));
      }
      pw(md, A[0], W(0));
      A[0] += sx(W(4));
    }
    A[0] -= sx(W(5));
  } while(dbra(md, 7));
}

// $AEC0: the plain view.
static void plainView(Md* md) {
  aw(md, 0, 4);
  md_port_carView(md);
}

// $A940 / $A9B2: a spinning car, d0 its frame (-$6866).
static void spin(Md* md, bool p2) {
  bsr(md, p2 ? carLimitsP2 : md_port_carLimits);
  A[4] = A3(md, p2 ? -0x60AC : -0x60B8);
  andw(md, 0, 0xF);
  if(eq(md)) { plainView(md); return; }
  sw(md, 0, 1);
  aw(md, 0, W(0));
  mw(md, 6, rw(md, 0xA978 + sx(W(0))));
  mw(md, 7, W(6));
  int32_t last = p2 ? -0x6086 : -0x6088;
  mw(md, 5, var(md, last));
  aw(md, 7, 0x40);
  pw(md, A3(md, -0x610A), W(5));
  cw(md, 7, W(5));
  if(eq(md)) return;
  pw(md, A3(md, last), W(7));
  pw(md, A3(md, -0x610A), W(7));
  mw(md, 7, p2 ? 0x3A : 0);
  spinFrame(md);
}

void md_port_carSpinP1(Md* md) { spin(md, false); }
void md_port_carSpinP2(Md* md) { spin(md, true); }

// $AC4C: the rolling car's shadow, two sprites under it (unless its frame has bit 7 of its
// third byte), its tiles from $EB13A by DMA entry at a0.
static void shadow(Md* md) {
  btst(md, rb(md, A[1] + sx(W(0)) + 2), 7);
  if(!eq(md)) return;
  mw(md, 0, W(6));
  andw(md, 0, 0xFF);
  lsl_(md, 0, 8);
  A[2] = rl(md, A3(md, -0x60F2));
  mw(md, 1, var(md, -0x6130));
  cw(md, 1, var(md, -0x612A));
  if(le(md)) return;
  asl_(md, 1, 3);
  A[2] += sx(W(1));
  A[1] = 0xEB13A + sx(W(0));
  dmaSource(md, 0, 1);
  pl(md, A[0], D[0]); A[0] += 4;
  pw(md, A[0], W(1)); A[0] += 2;
  mw(md, 0, W(6));
  andw(md, 0, 0x800);
  aw(md, 4, W(0));
  mw(md, 0, var(md, -0x6C1C));
  aw(md, 0, var(md, -0x5FB6));
  sw(md, 0, 9);
  btst(md, D[4], 11);
  bool flipped = !eq(md);
  sprite(md, 2, flipped ? 0x100 : 0xE0, W(4), 0xC00, W(0));
  aw(md, 4, 4);
  sprite(md, 2, flipped ? 0xE0 : 0x100, W(4), 0xC00, W(0));
  ww(md, A3(md, -0x6130), subw(md, var(md, -0x6130), 2));
}

// $ACF2: a big frame of the rolling car: its shadow, then rows of ten tile words.
static void bigFrame(Md* md) {
  uint16_t k0 = W(0);
  uint32_t k8 = A[0], k9 = A[1], k10 = A[2];
  bsr(md, shadow);
  A[0] = k8; A[1] = k9; A[2] = k10;
  mw(md, 0, k0);
  mw(md, 0, rw(md, A[1] + sx(W(0)) + 2));
  uint16_t j0 = W(0), j5 = W(5), j6 = W(6), j7 = W(7);
  bsr(md, md_port_clearCarTiles);
  D[0] = sx(j0); D[5] = sx(j5); D[6] = sx(j6); D[7] = sx(j7);
  btst(md, D[0], 0);
  if(!eq(md)) A[0] += 0x18;
  mw(md, 0, W(6));
  andw(md, 0, 0xFF);
  mw(md, 2, W(0));
  andw(md, 6, 0xFF00);
  aw(md, 0, W(0));
  mw(md, 1, W(0));
  aw(md, 0, W(0));
  aw(md, 0, W(1));
  A[2] = 0xEB104;
  andw(md, 5, 0xFF);
  sw(md, 5, 0x60);
  cw(md, 2, W(5));
  if(!eq(md)) {
    A[1] = 0xE70F4 + sx(rw(md, A[2] + sx(W(0)) + 2));
    dmaSource(md, 1, 2);
    pl(md, A[4], D[1]); A[4] += 4;
    pw(md, A[4], W(2)); A[4] += 2;
    mw(md, 1, rw(md, A[2] + sx(W(0)) + 4));
    pw(md, A[4], W(1)); A[4] += 2;
    lsr_(md, 1, 1);
    uint16_t half = W(1);
    andw(md, 1, 0xFF);
    orw(md, 1, 0x9300);
    swp(md, 1);
    mw(md, 1, half);
    lsr_(md, 1, 8);
    andw(md, 1, 0xFF);
    orw(md, 1, 0x9400);
    pl(md, A[4], D[1]); A[4] += 4;
    wb(md, A3(md, -0x6868), 0);
  }
  A[1] = 0xEA894 + sx(rw(md, A[2] + sx(W(0))));
  nzw(md, W(6));
  if(!eq(md)) {
    A[0] += 0x16;
    mw(md, 5, 0xF2);
  } else {
    mw(md, 5, 0xEE);
  }
  mw(md, 1, 0x8002);
  mw(md, 2, var(md, -0x6B90));
  andw(md, 2, 3);
  D[2] = setlo(D[2], rorw(md, W(2), 3));
  orw(md, 2, 0x8111);
  aw(md, 2, W(7));
  mw(md, 4, 0x18);
  mw(md, 7, 0xB);
  do {
    for(int i = 0; i < 10; i++) {
      mw(md, 0, rw(md, A[1])); A[1] += 2;
      if(!eq(md)) {
        eorw(md, 0, W(6));
        aw(md, 0, W(2));
      } else {
        mw(md, 0, W(1));
      }
      pw(md, A[0], W(0));
      A[0] += sx(W(4));
    }
    A[0] -= sx(W(5));
  } while(dbra(md, 7));
}

// $AB02 / $AB52: a car rolling over, d0 its frame (-$6864, negative for the other way).
static void flip(Md* md, bool p2) {
  A[1] = 0xABB0;
  bsr(md, p2 ? carLimitsP2 : md_port_carLimits);
  A[4] = A3(md, p2 ? -0x60AC : -0x60B8);
  mw(md, 4, p2 ? 0x197 : 0x18F);
  A[0] = A3(md, p2 ? -0x605C : -0x6062);
  pw(md, A[0], 0);
  int32_t last = p2 ? -0x6086 : -0x6088;
  mw(md, 5, var(md, last));
  mw(md, 1, W(0));
  if(flag(md, FN)) D[0] = setlo(D[0], negw(md, W(0)));
  sw(md, 0, 1);
  mw(md, 1, (uint16_t) ~W(1));
  andw(md, 1, 0x800);
  lsl_(md, 0, 2);
  mw(md, 6, rw(md, A[1] + sx(W(0))));
  eorw(md, 6, W(1));
  mw(md, 7, W(6));
  aw(md, 7, 0x60);
  pw(md, A3(md, -0x610A), W(5));
  cw(md, 7, W(5));
  if(eq(md)) { shadow(md); return; }
  pw(md, A3(md, last), W(7));
  pw(md, A3(md, -0x610A), W(7));
  mw(md, 7, p2 ? 0x3A : 0);
  btst(md, rb(md, A[1] + sx(W(0)) + 2), 7);
  if(!eq(md)) spinFrame(md);
  else bigFrame(md);
}

void md_port_carFlipP1(Md* md) { flip(md, false); }
void md_port_carFlipP2(Md* md) { flip(md, true); }
