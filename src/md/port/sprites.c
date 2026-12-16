// The Mega Drive Top Gear 2's sprite table at the end of a race frame, translated from its
// 68000 code (see md_port.h).
//
// $6996 runs after the frame's sprites are in the table at -$60EE (-$6C4C of them, 8 bytes
// each, from entry 7):
// - one player: the link word of the last one, $67 minus the count;
// - two players: the same with one sprite less, plus the next one's; then the table copied
//   whole ($6A0 bytes) to player 2's at -$60E0, and each copied sprite's x position moved by
//   the offsets at -$2490 and -$23C2 (96 each; a zero leaves it alone).
//
// $B85E then closes the list for the frame: with two players, player 2's sprites moved down
// to follow player 1's (when there's room); the links numbered 1, 2, ... from the first sprite
// (-$6130) to the 64th; and at -$6142 the DMA that sends the table to the VDP (its length,
// source, and the VRAM command for $BE00).
//
// Every register and flag ends as the original leaves them.

#include "../md_port.h"
#include "port.h"

#include "flags.h"

static void flags(Md* md, bool x, bool n, bool z, bool v, bool c) {
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | (x ? 0x10 : 0) | (n ? 0x08 : 0) | (z ? 0x04 : 0) | (v ? 0x02 : 0) | (c ? 0x01 : 0));
}

// d3 = $67 - d0; d0 <<= 3; the word d3 at a0 + d0. Returns X after the lsl.
static bool link(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  d[3] = setlo(d[3], (uint16_t) (0x67 - lo(d[0])));
  bool x = (lo(d[0]) >> 13) & 1;                   // lsl.w #3: the last bit out
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) << 3));
  ww(md, a[0] + sx(lo(d[0])), lo(d[3]));
  return x;
}

// add.w d0 into the words 8 bytes apart from a1, for each nonzero offset from a0.
static void offsets(Md* md, uint32_t from, uint32_t to, bool* x, bool* last) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  a[0] = from;
  a[1] = to;
  for(int i = 0; i < 96; i++) {
    uint16_t v = rw(md, a[0]);
    a[0] += 2;
    d[0] = setlo(d[0], v);
    if(v != 0) {
      uint16_t m = rw(md, a[1]), r = (uint16_t) (m + v);
      ww(md, a[1], r);
      *x = (uint32_t) m + v > 0xFFFF;
      *last = true;
      flags(md, *x, (r & 0x8000) != 0, r == 0, ((~(m ^ v) & (m ^ r)) & 0x8000) != 0, *x);
    } else {
      *last = false;
    }
    a[1] += 8;
  }
}

void md_port_spriteEnd(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  if(rw(md, A3(md, -0x6B6A)) == 0) {
    a[0] = rl(md, A3(md, -0x60EE)) + 0x38;
    d[0] = setlo(d[0], rw(md, A3(md, -0x6C4C)));
    bool x = link(md);
    uint16_t r = lo(d[3]);
    flags(md, x, (r & 0x8000) != 0, r == 0, false, false);
    return;
  }
  a[0] = rl(md, A3(md, -0x60EE)) + 0x38;
  d[0] = setlo(d[0], (uint16_t) (rw(md, A3(md, -0x6C4C)) - 1));
  link(md);
  uint16_t m = lo(d[3]);
  d[3] = setlo(d[3], (uint16_t) (m - 1));
  bool x = m == 0;                                  // subq.w #1,d3
  ww(md, a[0] + sx(lo(d[0])) + 8, lo(d[3]));
  // The table to player 2's: 53 blocks of 32 bytes.
  a[0] = rl(md, A3(md, -0x60EE));
  a[1] = rl(md, A3(md, -0x60E0)) + 0x20;
  a[2] = 0x40;
  for(int b = 0; b < 53; b++) {
    for(int i = 0; i < 8; i++) d[i] = rl(md, a[0] + 4 * (uint32_t) i);
    a[0] += 32;
    a[1] -= 32;
    for(int i = 7; i >= 0; i--) wl(md, a[1] + 4 * (uint32_t) i, d[i]);
    a[1] += 0x40;
  }
  // The x offsets.
  d[1] = 8;
  bool last = false;
  offsets(md, A3(md, -0x2490), rl(md, A3(md, -0x60E0)) + 0x3A, &x, &last);
  offsets(md, A3(md, -0x23C2), rl(md, A3(md, -0x60E0)) + 0x372, &x, &last);
  if(!last) flags(md, x, false, true, false, false);   // move.w of a zero: Z
}

#define D md->cpu.d
#define A md->cpu.a

static void movew(Md* md, uint32_t* r, uint16_t v) { *r = setlo(*r, v); nzw(md, v); }

void md_port_spriteLinks(Md* md) {
  // Two players: close the gap between the two players' sprites.
  nzw(md, var16(md, -0x6B6A));
  if(!eq(md)) do {
    movew(md, &D[0], var16(md, -0x6130));
    cmpw(md, lo(D[0]), 0x3F);
    if(gt(md)) break;
    movew(md, &D[7], 0x3F);
    D[7] = setlo(D[7], subw(md, lo(D[7]), lo(D[0])));
    D[7] = setlo(D[7], lsrw(md, lo(D[7]), 1));
    movew(md, &D[1], var16(md, -0x600C));
    movew(md, &D[3], 0x7F);
    D[3] = setlo(D[3], subw(md, lo(D[3]), lo(D[1])));
    if(le(md)) break;
    movew(md, &D[5], 0x40);
    movew(md, &D[4], lo(D[1]));
    D[4] = setlo(D[4], subw(md, lo(D[4]), lo(D[0])));
    D[5] = setlo(D[5], subw(md, lo(D[5]), lo(D[4])));
    cmpw(md, lo(D[5]), 0x12);
    if(!gt(md)) movew(md, &D[7], 0x12);
    movew(md, &D[0], var16(md, -0x600E));
    movew(md, &D[2], lo(D[1]));
    D[2] = setlo(D[2], subw(md, lo(D[2]), lo(D[0])));
    cmpw(md, lo(D[2]), 0x10);
    if(le(md)) break;
    movew(md, &D[0], lo(D[2]));
    D[0] = setlo(D[0], subw(md, lo(D[0]), lo(D[7])));
    cmpw(md, lo(D[0]), 0x10);
    if(!gt(md)) {
      D[7] = setlo(D[7], lsrw(md, lo(D[7]), 1));
      cmpw(md, lo(D[2]), lo(D[7]));
      if(le(md)) break;
    }
    movew(md, &D[0], lo(D[1]));
    D[0] = setlo(D[0], subw(md, lo(D[0]), lo(D[7])));
    A[0] = rl(md, A3(md, -0x60F2));
    A[1] = A[0];
    D[1] = setlo(D[1], lslw(md, lo(D[1]), 3));
    A[1] += sx(lo(D[1]));
    D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
    A[0] += sx(lo(D[0]));
    D[3] = setlo(D[3], subw(md, lo(D[3]), 1));
    do {
      for(int i = 0; i < 2; i++) {
        uint32_t v = rl(md, A[1]);
        wl(md, A[0], v);
        nzl(md, v);
        A[1] += 4;
        A[0] += 4;
      }
      D[3] = setlo(D[3], (uint16_t) (lo(D[3]) - 1));
    } while(lo(D[3]) != 0xFFFF);
  } while(0);
  // $B8D0: the links.
  A[0] = rl(md, A3(md, -0x60F2));
  movew(md, &D[0], var16(md, -0x6130));
  movew(md, &D[2], 0x7F);
  D[2] = setlo(D[2], subw(md, lo(D[2]), lo(D[0])));
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
  A[0] += sx(lo(D[0]));
  cmpw(md, lo(D[2]), 0x3F);
  if(gt(md)) movew(md, &D[2], 0x3F);
  D[3] = 1;
  nzl(md, 1);
  do {
    wb(md, A[0] + 3, (uint8_t) D[3]);
    nzb(md, (uint8_t) D[3]);
    D[3] = setlo(D[3], addw(md, lo(D[3]), 1));
    A[0] += 8;
    cmpw(md, lo(D[2]), lo(D[3]));
  } while(!eq(md));
  wb(md, A[0] + 3, 0);
  nzb(md, 0);
  // $B900: the DMA of the table, from the first sprite, at most $40 of them.
  D[7] = setlo(D[7], 0);
  nzw(md, 0);
  movew(md, &D[1], 0xBE00);
  A[1] = A3(md, -0x6142);
  A[0] = rl(md, A3(md, -0x60F2));
  movew(md, &D[2], var16(md, -0x6130));
  movew(md, &D[0], 0x7F);
  D[0] = setlo(D[0], subw(md, lo(D[0]), lo(D[2])));
  if(!le(md)) {
    cmpw(md, lo(D[0]), 0x40);
    if(gt(md)) movew(md, &D[0], 0x40);
    D[2] = setlo(D[2], lslw(md, lo(D[2]), 3));
    A[0] += sx(lo(D[2]));
    D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
    movew(md, &D[7], lo(D[0]));
  }
  ww(md, A[1], lo(D[7]));
  nzw(md, lo(D[7]));
  A[1] += 2;
  D[0] = setlo(D[0], lsrw(md, lo(D[0]), 1));
  uint16_t keep = lo(D[0]);
  D[0] = setlo(D[0], lo(D[0]) & 0xFF);
  D[0] = setlo(D[0], lo(D[0]) | 0x9300);
  D[0] = (D[0] << 16) | (D[0] >> 16);
  movew(md, &D[0], keep);
  D[0] = setlo(D[0], lsrw(md, lo(D[0]), 8));
  D[0] = setlo(D[0], lo(D[0]) & 0xFF);
  D[0] = setlo(D[0], lo(D[0]) | 0x9400);
  wl(md, A[1], D[0]);
  nzl(md, D[0]);
  A[1] += 4;
  D[2] = A[0];
  D[2] = lsrl(md, D[2], 1);
  D[0] = setlo(D[0], 0x9500);
  D[0] = setb(D[0], (uint8_t) D[2]);
  D[0] = (D[0] << 16) | (D[0] >> 16);
  D[2] = lsrl(md, D[2], 8);
  D[0] = setlo(D[0], 0x9600);
  D[0] = setb(D[0], (uint8_t) D[2]);
  D[2] = lsrl(md, D[2], 8);
  D[2] = setlo(D[2], (uint16_t) ((lo(D[2]) & 0x7F) | 0x9700));
  wl(md, A[1], D[0]);
  A[1] += 4;
  ww(md, A[1], lo(D[2]));
  A[1] += 2;
  // The VRAM write command for d1 ($BE00).
  keep = lo(D[1]);
  D[1] = setlo(D[1], lo(D[1]) & 0x3FFF);
  D[1] |= 1u << 14;
  D[1] = (D[1] << 16) | (D[1] >> 16);
  D[1] = setlo(D[1], keep);
  D[1] = setlo(D[1], lsrw(md, lo(D[1]), 8));
  D[1] = setlo(D[1], lsrw(md, lo(D[1]), 6));
  D[1] = setlo(D[1], lo(D[1]) | 0x80);
  wl(md, A[1], D[1]);
  nzl(md, D[1]);
  A[1] += 4;
}
