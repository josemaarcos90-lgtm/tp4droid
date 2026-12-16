// The Mega Drive Top Gear 2's opponents in a race, translated from its 68000 code (see
// md_port.h).
//
// $D98A moves the opponents, once a frame from the game's logic ($DB02): the list at -$7ECC,
// -$628A+1 entries of twelve bytes (distance along the track as a long, across, speed, and the
// weave across as a long). Each one's speed climbs towards its own top speed (the weave's
// high word plus -$6B9E); it weaves between the road's edges (the segment's +$E and +$F, from
// the track's table at -$1FE6); at 50 frames a second it moves its whole speed, at 60 five
// sixths of it (-$6B9C). A car that would run into the one ahead keeps $4000 behind it and
// they swap speed and weave; the first one checks the last ($-6288 back) a lap (-$628E)
// ahead.
//
// Every register, flag and byte ends as the original leaves it.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])
#define B(r) ((uint8_t) D[r])

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
static void swp(Md* md, int r) { D[r] = (D[r] << 16) | (D[r] >> 16); nzl(md, D[r]); }
static void addr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) adds(md, W(r), v, 2)); }
static void subr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) subs(md, W(r), v, 2)); }
static void extw(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) (int16_t) (int8_t) B(r)); nzw(md, W(r)); }
static void aslw(Md* md, int r, int n) { D[r] = setlo(D[r], (uint16_t) shifts(md, W(r), 2, 0, true, n)); }

// The car ahead is passed only if this one is past it: then this one stays behind and the
// two swap speed and weave. `ahead` is the other entry's address.
static void keepBehind(Md* md, uint32_t ahead, uint32_t limit) {
  ml(md, 0, limit);
  cmps(md, D[0], D[3], 4);
  if(!cs(md)) return;
  ml(md, 3, D[0]);
  mw(md, 0, W(5));
  mw(md, 5, rw(md, ahead + 6));
  ww(md, ahead + 6, W(0));
  nzw(md, W(0));
  ml(md, 0, D[2]);
  ml(md, 2, rl(md, ahead + 8));
  wl(md, ahead + 8, D[0]);
  nzl(md, D[0]);
}

void md_port_opponents(Md* md) {   // $D98A
  A[1] = A3(md, -0x1FE6);
  ml(md, 0, var16(md, -0x6B3E) << 16 | var16(md, -0x6B3C));
  nzw(md, var16(md, -0x6B6A));
  if(!eq(md)) {
    uint32_t p2 = rl(md, A3(md, -0x66E6));
    cmps(md, D[0], p2, 4);
    if(cs(md)) ml(md, 0, p2);
  }
  A[2] = A3(md, -0x54BE);
  A[0] = A3(md, -0x7ECC);
  mw(md, 7, var16(md, -0x628A));
  for(;;) {
    ml(md, 3, rl(md, A[0]));
    mw(md, 4, rw(md, A[0] + 4));
    mw(md, 5, rw(md, A[0] + 6));
    ml(md, 2, rl(md, A[0] + 8));
    ml(md, 1, D[2]);
    swp(md, 1);
    addr_(md, 1, var16(md, -0x6B9E));
    mw(md, 0, W(1));
    subr_(md, 0, W(5));
    D[0] = setlo(D[0], (uint16_t) shifts(md, W(0), 2, 1, false, 7));
    addr_(md, 0, 1);
    addr_(md, 5, W(0));
    cmps(md, W(1), W(5), 2);
    if(cs(md)) mw(md, 5, W(1));
    // $D9D4: weave between the segment's edges.
    ml(md, 0, D[3]);
    swp(md, 0);
    mb(md, 0, rb(md, A[2] + sx(W(0))));
    mw(md, 0, W(0) & 0xFF);
    aslw(md, 0, 4);
    uint32_t e = A[1] + sx(W(0));
    mb(md, 1, rb(md, e + 0xF));
    mb(md, 0, rb(md, e + 0xE));
    extw(md, 1);
    extw(md, 0);
    aslw(md, 1, 4);
    aslw(md, 0, 4);
    cmps(md, W(4), W(1), 2);
    if(!mi(md)) {
      subr_(md, 4, 4);
      nzw(md, W(2));
      if(!mi(md)) D[2] = setlo(D[2], (uint16_t) negs(md, W(2), 2));
    } else {
      cmps(md, W(4), W(0), 2);
      if(!mi(md)) {
        addr_(md, 4, W(2));
      } else {
        addr_(md, 4, 4);
        nzw(md, W(2));
        if(mi(md)) D[2] = setlo(D[2], (uint16_t) negs(md, W(2), 2));
      }
    }
    // $DA10: along the track.
    mw(md, 0, W(5));
    nzw(md, var16(md, -0x6B9C));
    if(eq(md)) {
      ml(md, 0, mulu(md, D[0], 0xD555));
      swp(md, 0);
    }
    D[0] = sx(W(0));
    nzl(md, D[0]);
    D[3] = adds(md, D[3], D[0], 4);
    cmps(md, W(7), var16(md, -0x628A), 2);
    if(!eq(md)) {
      keepBehind(md, A[0] - 12, subs(md, rl(md, A[0] - 12), 0x4000, 4));
    } else {
      mw(md, 6, var16(md, -0x6288));
      uint32_t last = A[0] + sx(W(6));
      keepBehind(md, last, adds(md, rl(md, last), rl(md, A3(md, -0x628E)), 4));
    }
    wl(md, A[0], D[3]);
    ww(md, A[0] + 4, W(4));
    ww(md, A[0] + 6, W(5));
    wl(md, A[0] + 8, D[2]);
    nzl(md, D[2]);
    A[0] += 12;
    uint16_t n = (uint16_t) (W(7) - 1);
    D[7] = setlo(D[7], n);
    if(n == 0xFFFF) break;
  }
}
