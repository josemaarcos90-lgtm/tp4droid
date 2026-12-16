// The Mega Drive Top Gear 2's player car's extra sprites, translated from its 68000 code
// (see md_port.h). $977C calls them after the road's objects; each gets the DMA entry for its
// tiles at a0 (-$6062), d0 the car's view (0..4), d7 the sprites' tile base, a4 the car:
// - $9AF2: the wheels (by the car's sideways speed d6, the view; bouncing when +$BA);
// - $9ED2: the nitro flame (-$6858);
// - $9C12: the sparks under the car (-$6A9B), on one side or the other (+$A2 bit 7);
// - $9CF0: the dust (-$6A80 or -$6852), from both sides (+$BE) or one (+$2EC bit 0);
// - $9DEA: the spray of water or snow (-$6850, -$5FEF which), per side (+$2EE bits 0 and 1).
// Every other frame (-$6054 odd) only; d0.b comes back $FF when it drew, 0 when not.
//
// Every register and flag ends as the original leaves them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a

static void movew(Md* md, uint32_t* r, uint16_t v) { *r = setlo(*r, v); nzw(md, v); }

// The DMA entry for the tiles at a1 into (a0): the source as $95/$96/$97 register words, in
// two registers (hi gets $95xx $96xx, lo $97xx).
static void dmaEntry(Md* md, uint32_t* hi, uint32_t* lo_) {
  *lo_ = A[1]; nzl(md, *lo_);
  *lo_ = lsrl(md, *lo_, 1);
  movew(md, hi, 0x9500);
  *hi = setb(*hi, (uint8_t) *lo_); nzb(md, (uint8_t) *lo_);
  *hi = swapl(md, *hi);
  *lo_ = lsrl(md, *lo_, 8);
  movew(md, hi, 0x9600);
  *hi = setb(*hi, (uint8_t) *lo_); nzb(md, (uint8_t) *lo_);
  *lo_ = lsrl(md, *lo_, 8);
  *lo_ = setlo(*lo_, lo(*lo_) & 0x7F); nzw(md, lo(*lo_));
  *lo_ = setlo(*lo_, lo(*lo_) | 0x9700); nzw(md, lo(*lo_));
  wl(md, A[0], *hi); nzl(md, *hi); A[0] += 4;
  ww(md, A[0], lo(*lo_)); nzw(md, lo(*lo_)); A[0] += 2;
}

// One sprite from the table at a1 (x, y offsets) down from a2: y + d6, x + d7, d4, d5.
static void sprite(Md* md, uint32_t from) {
  A[2] -= 2;
  uint16_t v = rw(md, from);
  ww(md, A[2], v); nzw(md, v);
  ww(md, A[2], addw(md, rw(md, A[2]), lo(D[6])));
  A[2] -= 2;
  v = rw(md, from + 2);
  ww(md, A[2], v); nzw(md, v);
  ww(md, A[2], addw(md, rw(md, A[2]), lo(D[7])));
  A[2] -= 2;
  ww(md, A[2], lo(D[4])); nzw(md, lo(D[4]));
  A[2] -= 2;
  ww(md, A[2], lo(D[5])); nzw(md, lo(D[5]));
}

static void spriteNext(Md* md) { sprite(md, A[1]); A[1] += 4; }

// Room for n sprites in the list (more than n left): a2 at the end of the new ones.
static bool room(Md* md, uint16_t n, bool store) {
  A[2] = rl(md, A3(md, -0x60F2));
  movew(md, &D[0], var16(md, -0x6130));
  movew(md, &D[1], lo(D[0]));
  D[0] = setlo(D[0], subw(md, lo(D[0]), n));
  if(le(md)) return false;
  if(store) { ww(md, A3(md, -0x6130), lo(D[0])); nzw(md, lo(D[0])); }
  D[1] = setlo(D[1], lslw(md, lo(D[1]), 3));
  A[2] += sx(lo(D[1]));
  return true;
}

static void drew(Md* md, bool yes) { D[0] = setb(D[0], yes ? 0xFF : 0); }

// d5 = 1..3 from the frame counter's bits (0 counts as 2), less one, times $80: the frame.
static bool animation(Md* md, int shift) {
  movew(md, &D[5], var16(md, -0x6054));
  D[5] = setlo(D[5], lsrw(md, lo(D[5]), 1));
  if(!flag(md, FC)) return false;
  if(shift) D[5] = setlo(D[5], lsrw(md, lo(D[5]), 1));
  D[5] = setlo(D[5], lo(D[5]) & 3); nzw(md, lo(D[5]));
  if(eq(md)) movew(md, &D[5], 2);
  D[5] = setlo(D[5], subw(md, lo(D[5]), 1));
  D[5] = setlo(D[5], lslw(md, lo(D[5]), 7));
  return true;
}

// d5 = y: base plus -$6C1C and -$5FB6; d6 = -$6C20 + $100.
static void place(Md* md, uint16_t base) {
  movew(md, &D[4], 0x500);
  movew(md, &D[5], base);
  D[5] = setlo(D[5], addw(md, lo(D[5]), var16(md, -0x6C1C)));
  D[5] = setlo(D[5], addw(md, lo(D[5]), var16(md, -0x5FB6)));
  movew(md, &D[6], var16(md, -0x6C20));
  D[6] = setlo(D[6], addw(md, lo(D[6]), 0x100));
}

// In a tunnel (-$6C2E) the bounce comes from the table at tab by -$610A.
static void tunnelBounce(Md* md, uint32_t* r, uint32_t tab) {
  movew(md, r, var16(md, -0x610A));
  cmpw(md, lo(*r), 0x1F);
  if(!flag(md, FC)) *r = setlo(*r, subw(md, lo(*r), 0x20));
  *r = setlo(*r, addw(md, lo(*r), lo(*r)));
  D[5] = setlo(D[5], addw(md, lo(D[5]), rw(md, tab + sx(lo(*r)))));
}

void md_port_wheels(Md* md) {
  D[0] = setlo(D[0], subw(md, lo(D[0]), 2));
  movew(md, &D[2], lo(D[0]));
  if(flag(md, FN)) D[0] = setlo(D[0], negw(md, lo(D[0])));
  A[1] = 0xEC03A;
  nzw(md, rw(md, A[4] + 0xBA));
  bool fromCount = false;
  if(eq(md)) {
    nzw(md, var16(md, -0x6C2E));
    if(!eq(md)) return;
  } else {
    movew(md, &D[5], var16(md, -0x6054));
    D[5] = setlo(D[5], lo(D[5]) & 3); nzw(md, lo(D[5]));
    if(eq(md)) movew(md, &D[5], 2);
    nzw(md, var16(md, -0x6C2E));
    if(!eq(md)) {
      A[1] = 0xEE43A;
      D[5] = setlo(D[5], subw(md, lo(D[5]), 1));
      movew(md, &D[1], lo(D[5]));
      D[0] = setlo(D[0], 0); nzw(md, 0);
      fromCount = true;
    } else {
      D[5] = setlo(D[5], lslw(md, lo(D[5]), 8));
      movew(md, &D[4], lo(D[5]));
      D[5] = setlo(D[5], lslw(md, lo(D[5]), 3));
      D[4] = setlo(D[4], addw(md, lo(D[4]), lo(D[5])));
      A[1] += sx(lo(D[4]));
    }
  }
  if(!fromCount) {
    // $9B3C
    D[0] = setlo(D[0], rorw(md, lo(D[0]), 7));
    movew(md, &D[1], lo(D[0]));
    D[1] = setlo(D[1], rorw(md, lo(D[1]), 1));
    D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
    movew(md, &D[1], lo(D[6]));
  }
  // $9B46
  D[1] = setlo(D[1], lslw(md, lo(D[1]), 6));
  movew(md, &D[6], lo(D[1]));
  D[1] = setlo(D[1], addw(md, lo(D[1]), lo(D[1])));
  D[1] = setlo(D[1], addw(md, lo(D[1]), lo(D[6])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
  A[1] += sx(lo(D[0]));
  dmaEntry(md, &D[0], &D[1]);
  movew(md, &D[4], 0x800);
  movew(md, &D[5], 0xFFF8);
  D[5] = setlo(D[5], addw(md, lo(D[5]), var16(md, -0x6C1C)));
  nzw(md, var16(md, -0x6C2E));
  if(eq(md)) D[5] = setlo(D[5], addw(md, lo(D[5]), var16(md, -0x5FB6)));
  else tunnelBounce(md, &D[0], 0x9BA2);
  movew(md, &D[6], var16(md, -0x6C20));
  D[6] = setlo(D[6], addw(md, lo(D[6]), 0x100));
  nzw(md, lo(D[2]));
  A[1] = lo(D[2]) == 0 ? 0x9C02 : (lo(D[2]) & 0x8000) ? 0x9BFA : 0x9C0A;
  if(!room(md, 2, true)) return;
  spriteNext(md);
  spriteNext(md);
}

void md_port_sparks(Md* md) {
  if(!animation(md, 0)) { drew(md, false); return; }
  A[1] = 0xEBEBA + sx(lo(D[5]));
  dmaEntry(md, &D[4], &D[5]);
  place(md, 0xFFF0);
  movew(md, &D[3], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  movew(md, &D[1], lo(D[0]));
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 2));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
  A[1] = 0x9CBE + sx(lo(D[0]));
  if(!room(md, 1, true)) { drew(md, false); return; }
  D[5] = setlo(D[5], addw(md, lo(D[5]), rw(md, A[1])));
  A[1] += 2;
  btst(md, rb(md, A[4] + 0xA2), 7);
  if(eq(md)) A[1] += 4;
  spriteNext(md);
  uint8_t b = rb(md, A[4] + 0xA2) & 0x8D;
  wb(md, A[4] + 0xA2, b); nzb(md, b);
  b |= (uint8_t) D[3];
  wb(md, A[4] + 0xA2, b); nzb(md, b);
  drew(md, true);
}

void md_port_dust(Md* md) {
  if(!animation(md, 0)) { drew(md, false); return; }
  A[1] = 0xEBA3A + sx(lo(D[5]));
  dmaEntry(md, &D[4], &D[5]);
  place(md, 0xFFF0);
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
  A[1] = 0x9D8E + sx(lo(D[0]));
  nzw(md, rw(md, A[4] + 0xBE));
  if(!eq(md)) {
    if(!room(md, 2, true)) { drew(md, false); return; }
    spriteNext(md);
    spriteNext(md);
  } else {
    if(!room(md, 1, true)) { drew(md, false); return; }
    btst(md, rb(md, A[4] + 0x2EC), 0);
    if(eq(md)) A[1] += 4;
    spriteNext(md);
  }
  drew(md, true);
}

void md_port_spray(Md* md) {
  if(!animation(md, 1)) { drew(md, false); return; }
  A[1] = 0xEBBBA;
  nzb(md, rb(md, A3(md, -0x5FEF)));
  if(!eq(md)) A[1] = 0xEBD3A;
  A[1] += sx(lo(D[5]));
  dmaEntry(md, &D[4], &D[5]);
  place(md, 0xFFF0);
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
  A[1] = 0x9EAA + sx(lo(D[0]));
  if(!room(md, 1, false)) { drew(md, false); return; }
  movew(md, &D[2], rw(md, A[4] + 0x2EE));
  btst(md, D[2], 1);
  if(!eq(md)) {
    sprite(md, A[1]);
    ww(md, A3(md, -0x6130), lo(D[0])); nzw(md, lo(D[0]));
    D[0] = setlo(D[0], subw(md, lo(D[0]), 1));
    if(le(md)) { drew(md, true); return; }
  }
  btst(md, D[2], 0);
  if(!eq(md)) {
    A[1] += 4;
    spriteNext(md);
    ww(md, A3(md, -0x6130), lo(D[0])); nzw(md, lo(D[0]));
  }
  drew(md, true);
}

void md_port_flame(Md* md) {
  movew(md, &D[5], var16(md, -0x6054));
  D[5] = setlo(D[5], lsrw(md, lo(D[5]), 1));
  if(!flag(md, FC)) { drew(md, false); return; }
  D[5] = setlo(D[5], lsrw(md, lo(D[5]), 1));
  D[5] = setlo(D[5], lo(D[5]) & 1); nzw(md, lo(D[5]));
  D[5] = setlo(D[5], addw(md, lo(D[5]), 1));
  D[5] = setlo(D[5], lslw(md, lo(D[5]), 7));
  A[1] = 0xEBA3A + sx(lo(D[5]));
  dmaEntry(md, &D[4], &D[5]);
  movew(md, &D[5], 0xFFEC);
  D[5] = setlo(D[5], addw(md, lo(D[5]), var16(md, -0x6C1C)));
  nzw(md, var16(md, -0x6C2E));
  if(eq(md)) D[5] = setlo(D[5], addw(md, lo(D[5]), var16(md, -0x5FB6)));
  else tunnelBounce(md, &D[4], 0x9F3A);
  movew(md, &D[6], var16(md, -0x6C20));
  D[6] = setlo(D[6], addw(md, lo(D[6]), 0x100));
  movew(md, &D[4], 0x500);
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
  A[1] = 0x9F8E + sx(lo(D[0]));
  if(!room(md, 2, true)) { drew(md, false); return; }
  spriteNext(md);
  spriteNext(md);
  drew(md, true);
}
