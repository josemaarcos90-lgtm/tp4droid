// The Mega Drive Top Gear 2's collisions, translated from its 68000 code (see md_port.h).
// Once a frame from the game's logic ($DB02), for player 1 ($91B0) and player 2 ($93E4):
//
// - $8CBE: what the car runs into on the road. First the knock after a hit (+$A3 counts to
//   2, then the damage, from the table at $8C96 by the side +$A2); then the road's edges
//   (-$6038, or -$6D70 off the road: past them the car bounces back, slows by -$6DB4 and
//   takes the knock); then the object under it on the track (the piece's +$2 and +$3, from
//   the table at -$1FE6, its width from the cartridge's table at $5930):
//   $87 / $95 ramps (a jump: +$36 the height, +$38 set), $8B a nitro to pick up (+$2D4, at
//   most 8), $8C a burst (+$2EA), $8D money (+$2BA), $A5 a bump, $93 a slowdown, $86 / $81
//   the barrels in the task list at -$5CD2 (pushed aside), the rest a crash (slows by
//   -$6DB0 and bounces off sideways). +$9E keeps the car from hitting the same thing twice.
// - $9408: the opponents (the list at -$7ECC): one just ahead and across from the car is
//   hit (the car slows by -$6DB2, bounces, +$B6 the speed difference) or is pushed aside.
// - $9530 ($9510 / $9520): the same with the other player's car.
// - $91C8: the knock from a hit: damage, a sound, and a spin ($929A) or a message.
// - $929A: a hard hit spins the car (+$2DA, or +$2D8 a smaller one) if there is room ahead
//   ($9336 looks twenty pieces ahead for a wall); else more damage and a message.
//
// The sounds ($25114), the random numbers ($445A) and the messages ($102DC) run in the
// original. Every register, flag and byte ends as the original leaves it; tables are read
// from the cartridge as the original reads them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])
#define B(r) ((uint8_t) D[r])
#define C4(o) (A[4] + (uint32_t) (o))

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }
static void tw(Md* md, uint32_t a) { nzw(md, rw(md, a)); }
static void tb(Md* md, uint32_t a) { nzb(md, rb(md, a)); }
static void addr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) adds(md, W(r), v, 2)); }
static void subr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) subs(md, W(r), v, 2)); }
static void negr_(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) negs(md, W(r), 2)); }
static void cmpr_(Md* md, int r, uint16_t v) { cmps(md, W(r), v, 2); }
static void cmpm(Md* md, uint32_t a, uint16_t v) { cmps(md, rw(md, a), v, 2); }
static void andr(Md* md, int r, uint16_t v) { mw(md, r, W(r) & v); }
static void shw(Md* md, int r, int type, bool left, int n) { D[r] = setlo(D[r], (uint16_t) shifts(md, W(r), 2, type, left, n)); }
static void swp(Md* md, int r) { D[r] = (D[r] << 16) | (D[r] >> 16); nzl(md, D[r]); }
static void negm(Md* md, uint32_t a) { ww(md, a, (uint16_t) negs(md, rw(md, a), 2)); }
// bset on a byte in memory: Z from the bit before, the rest of the flags kept.
static void bsetm(Md* md, uint32_t a, int bit) {
  uint8_t v = rb(md, a);
  btst(md, v, bit);
  wb(md, a, (uint8_t) (v | 1u << bit));
}
static uint32_t V(Md* md, int32_t off) { return A3(md, off); }

static void call(Md* md, void (*fn)(Md*), uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  fn(md);
  A[7] += 4;
}
// A jmp to the original: its rts takes the return address on the stack (ours).
static void jump(Md* md, uint32_t target) {
  uint32_t ret = rl(md, A[7]);
  A[7] += 4;
  md_port_call(md, target, ret);
  A[7] -= 4;
}
static void sound(Md* md, uint32_t ret) { md_port_call(md, 0x25114, ret); }
static void wearAt(Md* md, int part, uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  md_port_wear(md, part);
  A[7] += 4;
}
// The speed (+$E, and +$C2) times a fraction (a word of $10000).
static void slowBy(Md* md, uint16_t by) {
  mw(md, 1, rw(md, C4(0xE)));
  mw(md, 0, W(1));
  ml(md, 0, mulu(md, D[0], by));
  swp(md, 0);
  pw(md, C4(0xC2), W(0));
  pw(md, C4(0xE), W(0));
}
// The sound d0 (at most $2A, else 7).
static void hitSound(Md* md, uint32_t ret) {
  cmpr_(md, 0, 0x2A);
  if(!le(md)) mw(md, 0, 7);
  sound(md, ret);
}

// $9336: Z clear if the twenty pieces ahead have no wall (d1 tested), Z set if one has (or
// -$5FF0 is set: then d0 = 0).
void md_port_roomAhead(Md* md) {   // $9336
  tb(md, V(md, -0x5FF0));
  if(!eq(md)) { mw(md, 0, 0); return; }
  mw(md, 0, rw(md, C4(0)));
  A[0] = V(md, -0x54BE);
  mb(md, 0, rb(md, A[0] + sx(W(0))));
  andr(md, 0, 0xFF);
  shw(md, 0, 1, true, 4);
  A[0] = V(md, -0x1FE4) + sx(W(0));
  mw(md, 7, 0x13);
  mw(md, 0, 0);
  mw(md, 2, 0x8A);
  mw(md, 3, 0xF8);
  mw(md, 4, 0xF9);
  mw(md, 5, 0xFC);
  mw(md, 6, 0xFD);
  for(;;) {
    for(int k = 0; k < 6; k += 2) {
      mb(md, 0, rb(md, A[0] + k));
      for(int r = 2; r <= 6; r++) {
        cmps(md, W(0), W(r), 2);
        if(eq(md)) return;
      }
    }
    A[0] += 0x10;
    uint16_t n = (uint16_t) (W(7) - 1);
    D[7] = setlo(D[7], n);
    if(n == 0xFFFF) break;
  }
  nzw(md, W(1));
}

// The spin's start: a lap counter's reset, and its side.
static void spin(Md* md, uint32_t ret, uint32_t field) {
  call(md, md_port_roomAhead, ret);
  if(!eq(md)) {
    btst(md, rb(md, V(md, -0x607B)), 0);
    if(eq(md)) {
      tb(md, C4(0x2A3));
      if(!eq(md)) {
        pb(md, C4(0x2A2), 0);
        pb(md, C4(0x2A3), 0);
      }
      if(field == 0x2DA) mw(md, 1, 0x27);
      btst(md, rb(md, C4(4)), 7);
      if(!eq(md)) negr_(md, 1);
      pw(md, C4(field), W(1));
      pb(md, C4(0x2DC), 1);
      return;
    }
  }
  // $92EE: no room: more damage, and a message.
  mw(md, 0, 1);
  wearAt(md, 0, 0x92F6);
  mw(md, 0, 0x14);
  mw(md, 1, 0);
  jump(md, 0x102DC);
}

void md_port_hardHit(Md* md) {   // $929A
  cmpr_(md, 0, 0xC00);
  if(cs(md)) return;
  mw(md, 1, 0x10);
  cmpr_(md, 0, 0x1000);
  if(cs(md)) { spin(md, 0x9306, 0x2D8); return; }
  addr_(md, 1, 0x10);
  cmpr_(md, 0, 0x1200);
  if(cs(md)) { spin(md, 0x9306, 0x2D8); return; }
  spin(md, 0x92BA, 0x2DA);
}

void md_port_hitOpponents(Md* md) {   // $9408
  pw(md, C4(0xB6), 0);
  pb(md, C4(0x293), 0);
  ml(md, 1, 0);
  mw(md, 1, var16(md, -0x6D54));
  swp(md, 1);
  A[0] = V(md, -0x7ECC);
  ml(md, 5, rl(md, C4(0)));
  mw(md, 6, var16(md, -0x6288));
  ml(md, 3, rl(md, A[0]));
  ml(md, 4, rl(md, A[0] + sx(W(6))));
  ml(md, 6, D[5]);
  D[5] = subs(md, D[5], 0x2000, 4);
  D[6] = adds(md, D[6], 0x2000, 4);
  // Into the lap of the opponents' list.
  for(;;) {
    cmps(md, D[5], D[3], 4);
    if(mi(md)) break;
    D[5] = subs(md, D[5], D[1], 4);
    D[6] = subs(md, D[6], D[1], 4);
  }
  for(;;) {
    cmps(md, D[6], D[4], 4);
    if(!mi(md)) break;
    D[5] = adds(md, D[5], D[1], 4);
    D[6] = adds(md, D[6], D[1], 4);
  }
  mw(md, 7, var16(md, -0x628A));
  for(;;) {
    ml(md, 1, rl(md, A[0]));
    ml(md, 4, rl(md, A[0] + 4));
    A[0] += 0xC;
    cmps(md, D[1], D[5], 4);
    if(mi(md)) return;
    D[1] = subs(md, D[1], D[6], 4);
    if(mi(md)) break;
    uint16_t n = (uint16_t) (W(7) - 1);
    D[7] = setlo(D[7], n);
    if(n == 0xFFFF) return;
  }
  // $9466: this one is just ahead.
  ml(md, 2, D[4]);
  swp(md, 2);
  subr_(md, 2, rw(md, C4(4)));
  cmpr_(md, 2, 0xFFC8);
  if(mi(md)) return;
  cmpr_(md, 2, 0x38);
  if(!mi(md)) return;
  D[1] = adds(md, D[1], 0x2000, 4);
  bool push = mi(md);
  if(!push) {
    cmps(md, W(4), rw(md, C4(0xE)), 2);
    push = !cs(md);
  }
  if(push) {
    // $9488: faster than it: it is pushed aside.
    nzw(md, W(2));
    if(mi(md)) {
      mw(md, 2, 0xFFC8);
      tw(md, A[0] - 2);
      if(!mi(md)) negm(md, A[0] - 2);
    } else {
      mw(md, 2, 0x38);
      tw(md, A[0] - 2);
      if(mi(md)) negm(md, A[0] - 2);
    }
    addr_(md, 2, rw(md, C4(4)));
    pw(md, A[0] - 8, W(2));
    return;
  }
  // $94B4: the car runs into it.
  D[1] = subs(md, D[1], 0x2000, 4);
  wl(md, C4(0), adds(md, rl(md, C4(0)), D[1], 4));
  mw(md, 0, rw(md, C4(0xE)));
  mw(md, 4, W(0));
  mw(md, 1, W(0));
  ml(md, 0, mulu(md, D[0], var16(md, -0x6DB2)));
  swp(md, 0);
  pw(md, C4(0xC2), W(0));
  pw(md, C4(0xE), W(0));
  shw(md, 1, 1, false, 8);
  shw(md, 1, 1, false, 3);
  mw(md, 0, W(1));
  addr_(md, 0, 0x10);
  mw(md, 1, 0xFFF8);
  subr_(md, 4, rw(md, A[0] - 6));
  if(mi(md)) {
    pw(md, C4(0xB6), W(4));
    bsetm(md, C4(0x293), 1);
  } else {
    pw(md, C4(0xB6), W(4));
    bsetm(md, C4(0x293), 0);
  }
  nzw(md, W(2));
  if(!mi(md)) {
    negr_(md, 0);
    negr_(md, 1);
  }
  pw(md, C4(0x1C), W(0));
  pw(md, C4(0xC4), W(1));
}

static void hitCar(Md* md) {   // $9530: d1 the other car's distance, d2 across, d3 speed
  subr_(md, 2, rw(md, C4(4)));
  cmpr_(md, 2, 0xFFC8);
  if(mi(md)) return;
  cmpr_(md, 2, 0x38);
  if(!mi(md)) return;
  swp(md, 1);
  nzw(md, W(1));
  if(eq(md)) return;
  swp(md, 1);
  D[1] = subs(md, D[1], rl(md, C4(0)), 4);
  swp(md, 1);
  nzw(md, W(1));
  uint16_t lap = var16(md, -0x6D54);
  if(mi(md)) {
    do addr_(md, 1, lap); while(mi(md));
  } else {
    do subr_(md, 1, lap); while(!mi(md));
    addr_(md, 1, lap);
  }
  swp(md, 1);
  cmps(md, D[1], 0x2000, 4);
  if(!cs(md)) return;
  D[1] = subs(md, D[1], 0x2000, 4);
  wl(md, C4(0), adds(md, rl(md, C4(0)), D[1], 4));
  mw(md, 0, rw(md, C4(0xE)));
  ml(md, 0, mulu(md, D[0], var16(md, -0x6DB2)));
  swp(md, 0);
  pw(md, C4(0xC2), W(0));
  pw(md, C4(0xE), W(0));
  mw(md, 4, W(0));
  shw(md, 0, 1, false, 8);
  shw(md, 0, 1, false, 2);
  addr_(md, 0, 0x10);
  subr_(md, 4, W(3));
  if(mi(md)) {
    pw(md, C4(0xB6), W(4));
    bsetm(md, C4(0x293), 1);
  } else {
    pw(md, C4(0xB6), W(4));
    bsetm(md, C4(0x293), 0);
  }
  nzw(md, W(2));
  if(!mi(md)) negr_(md, 0);
  pw(md, C4(0x1C), W(0));
}

void md_port_hitP2(Md* md) {   // $9510
  ml(md, 1, rl(md, V(md, -0x66E6)));
  mw(md, 2, var16(md, -0x66E2));
  mw(md, 3, var16(md, -0x66D8));
  call(md, hitCar, 0x951E);
}

void md_port_hitP1(Md* md) {   // $9520
  ml(md, 1, rl(md, V(md, -0x6B3E)));
  mw(md, 2, var16(md, -0x6B3A));
  mw(md, 3, var16(md, -0x6B30));
  call(md, hitCar, 0x952E);
}

// $90EA / $90E2: whether the car is on something it hit (+$9E).
static void clear9E(Md* md) { pw(md, C4(0x9E), 0); }
static void set9E(Md* md) { pw(md, C4(0x9E), 1); }

// $87 / $95: a ramp.
static void ramp(Md* md, uint16_t snd, uint32_t ret, bool keep) {
  tw(md, C4(0x1A));
  if(!eq(md)) { clear9E(md); return; }
  mw(md, 1, rw(md, C4(0x34)));
  cmpr_(md, 1, 0x2000);
  if(!cs(md)) { clear9E(md); return; }
  bool crash = true;
  cmpm(md, C4(0x10), 0xFFF1);
  if(!mi(md)) {
    cmpm(md, C4(0x10), 0x10);
    if(mi(md)) {
      pw(md, C4(0x10), 0);
      mw(md, 1, rw(md, C4(0xE)));
      cmpr_(md, 1, 0x800);
      if(!mi(md)) {
        shw(md, 1, 1, false, 4);
        addr_(md, 1, 0x600);
        mw(md, 6, rw(md, C4(0x2DA)));
        mw(md, 6, W(6) | rw(md, C4(0x2D8)));
        if(eq(md)) {
          pw(md, C4(0x36), W(1));
          mw(md, 0, snd);
          sound(md, ret);
          pw(md, C4(0x38), 1);
          if(keep) set9E(md);
          else clear9E(md);
          return;
        }
      }
    }
  }
  if(crash) {
    // $90AA: a crash.
    hitSound(md, 0x90BA);
    slowBy(md, W(2));
    mw(md, 0, W(1));
    shw(md, 0, 1, false, 8);
    addr_(md, 0, 0x10);
    mw(md, 2, rw(md, C4(4)));
    if(!mi(md)) negr_(md, 0);
    pw(md, C4(0x1C), W(0));
    set9E(md);
  }
}

// $8B / $8D: an object picked up, cleared from this lap's piece and the next one's.
static void pickUp(Md* md) {
  pw(md, C4(0x2F2), 0x19);
  pw(md, A[0] + sx(W(7)) + 2, 0);
  mw(md, 0, var16(md, -0x6D54));
  shw(md, 0, 1, true, 4);
  addr_(md, 0, W(7));
  pw(md, A[0] + sx(W(0)) + 2, 0);
}

// $90F0: the barrels ($86, $81) in the task list.
static void barrels(Md* md) {
  cmpm(md, C4(0x34), 0x4000);
  if(gt(md)) { clear9E(md); return; }
  mw(md, 6, W(0));
  A[1] = V(md, -0x5CD2);
  shw(md, 5, 1, true, 4);
  A[1] += sx(W(5));
  mw(md, 5, rw(md, C4(0x34)));
  shw(md, 5, 0, false, 5);
  addr_(md, 5, 0x900);
  cmps(md, W(5), rw(md, A[1] + 2), 2);
  if(lt(md)) { clear9E(md); return; }
  mw(md, 2, rw(md, A[1]));
  shw(md, 2, 0, false, 3);
  subr_(md, 2, rw(md, C4(4)));
  cmps(md, W(2), W(4), 2);
  bool left;
  if(!cs(md)) left = true;
  else {
    cmps(md, W(2), W(3), 2);
    if(!cs(md)) { clear9E(md); return; }
    left = false;
  }
  md_port_call(md, 0x445A, left ? 0x9132 : 0x9142);
  andr(md, 0, 0x1F);
  addr_(md, 0, 0x20);
  if(left) negr_(md, 0);
  mw(md, 2, var16(md, -0x6DAC));
  cmpr_(md, 1, 0x81);
  if(!eq(md)) {
    mw(md, 2, var16(md, -0x6DA6));
    pw(md, A[1] + 6, W(0));
    ww(md, A[1], (uint16_t) adds(md, rw(md, A[1]), W(0), 2));
    mw(md, 1, 0x700);
    pw(md, A[1] + 8, W(1));
    pw(md, A[1] + 2, 0xD00);
    mw(md, 0, 1);
    wearAt(md, 0, 0x9174);
  }
  tw(md, C4(0x9E));
  if(!eq(md)) { set9E(md); return; }
  mw(md, 0, W(6));
  hitSound(md, 0x918E);
  slowBy(md, W(2));
}

void md_port_roadObjects(Md* md) {   // $8CBE
  pw(md, C4(0x2F2), 0);
  tb(md, C4(0xA3));
  if(!eq(md)) {
    // The knock after a hit, two frames on.
    mb(md, 0, rb(md, C4(0xA3)));
    addr_(md, 0, 1);
    andr(md, 0, 0xF);
    pb(md, C4(0xA3), B(0));
    cmpr_(md, 0, 2);
    if(eq(md)) {
      mb(md, 0, rb(md, C4(0xA2)));
      btst(md, D[0], 7);
      if(eq(md)) addr_(md, 0, 5);
      andr(md, 0, 0xF);
      shw(md, 0, 1, true, 2);
      A[0] = rl(md, 0x8C96 + sx(W(0)));
      mw(md, 0, rw(md, C4(0xE)));
      shw(md, 0, 3, true, 5);
      andr(md, 0, 3);
      static const uint32_t at[4] = {0x8BC8, 0x8BEA, 0x8C0C, 0x8C2E};
      int part = 0;
      while(part < 3 && at[part] != A[0]) part++;
      if(at[part] == A[0]) wearAt(md, part, 0x8CFE);
      else md_port_call(md, A[0], 0x8CFE);
    }
  }
  // $8CFE: the road's edges.
  ml(md, 0, rl(md, V(md, -0x6038)));
  bool edges = true;
  tw(md, C4(0x22));
  if(eq(md)) {
    tw(md, C4(0x20));
    if(eq(md)) edges = false;
    else ml(md, 0, rl(md, V(md, -0x6D70)));
  }
  if(edges) {
    ml(md, 4, rl(md, C4(4)));
    swp(md, 4);
    cmps(md, W(4), W(0), 2);
    bool out = true;
    if(mi(md)) {
      ml(md, 4, D[0]);
      pb(md, C4(0xA2), 0x82);
    } else {
      D[0] = negs(md, D[0], 4);
      cmps(md, W(4), W(0), 2);
      if(eq(md) || mi(md)) {
        swp(md, 4);
        pl(md, C4(4), D[4]);
        out = false;
      } else {
        ml(md, 4, D[0]);
        pb(md, C4(0xA2), 2);
      }
    }
    if(out) {
      // $8D40: off the edge: back on, a knock, slower, and a bounce.
      pb(md, C4(0xA3), 1);
      swp(md, 4);
      pl(md, C4(4), D[4]);
      mw(md, 0, 7);
      sound(md, 0x8D56);
      mw(md, 1, rw(md, C4(0xE)));
      mw(md, 0, W(1));
      ml(md, 0, mulu(md, D[0], var16(md, -0x6DB4)));
      swp(md, 0);
      pw(md, C4(0xC2), W(0));
      pw(md, C4(0xE), W(0));
      mw(md, 0, W(1));
      shw(md, 0, 1, false, 8);
      addr_(md, 0, 0xA);
      mw(md, 2, rw(md, C4(4)));
      nzw(md, W(2));
      if(!mi(md)) negr_(md, 0);
      pw(md, C4(0x1C), W(0));
      return;
    }
  }
  // $8D82: the object under the car.
  ml(md, 6, rl(md, C4(0)));
  D[6] = adds(md, D[6], 0x2000, 4);
  btst(md, D[6], 13);
  if(!eq(md)) {
    pw(md, C4(0xC6), 0);
    clear9E(md);
    return;
  }
  ml(md, 7, D[6]);
  swp(md, 7);
  A[0] = V(md, -0x54BE);
  mb(md, 7, rb(md, A[0] + sx(W(7))));
  andr(md, 7, 0xFF);
  shw(md, 7, 0, true, 4);
  shw(md, 6, 3, true, 2);
  andr(md, 6, 3);
  cmpr_(md, 6, 3);
  if(eq(md)) { clear9E(md); return; }
  addr_(md, 6, W(6));
  addr_(md, 7, W(6));
  A[0] = V(md, -0x1FE6);
  mb(md, 3, rb(md, A[0] + sx(W(7)) + 2));
  andr(md, 3, 0xFF);
  if(eq(md)) { clear9E(md); return; }
  cmpr_(md, 3, 0x7F);
  if(!gt(md)) {
    cmpr_(md, 3, 0x70);
    if(!lt(md)) {
      A[1] = 0xFF8CEC;
      mb(md, 3, rb(md, A[1] + sx(W(3)) - 0x70));
    }
  }
  cmpr_(md, 3, 0x82);
  if(eq(md)) { clear9E(md); return; }
  cmpr_(md, 3, 0xF8);
  if(!cs(md)) { clear9E(md); return; }
  mw(md, 1, W(3));
  subr_(md, 3, 0x80);
  addr_(md, 3, W(3));
  addr_(md, 3, W(3));
  A[1] = 0x5930;
  mw(md, 0, rw(md, A[1] + sx(W(3)) + 2));
  andr(md, 0, 0xFF);
  mw(md, 3, rw(md, A[1] + sx(W(3))));
  shw(md, 3, 1, false, 8);
  addr_(md, 3, 0x38);
  shw(md, 3, 1, false, 1);
  mw(md, 4, W(3));
  negr_(md, 4);
  mb(md, 2, rb(md, A[0] + sx(W(7)) + 3));
  mw(md, 2, (uint16_t) (int16_t) (int8_t) B(2));
  mw(md, 5, W(2));
  shw(md, 2, 0, true, 4);
  cmpr_(md, 1, 0x8A);
  if(eq(md)) {
    mw(md, 2, 0x10);
    mw(md, 5, W(2));
    shw(md, 2, 0, true, 4);
    tw(md, C4(4));
    if(mi(md)) negr_(md, 2);
  } else {
    cmpr_(md, 1, 0x86);
    if(eq(md)) { barrels(md); return; }
    cmpr_(md, 1, 0x81);
    if(eq(md)) { barrels(md); return; }
  }
  // $8E4E: under the car?
  subr_(md, 2, rw(md, C4(4)));
  cmps(md, W(2), W(4), 2);
  if(cs(md)) {
    cmps(md, W(2), W(3), 2);
    if(!cs(md)) { clear9E(md); return; }
  }
  mw(md, 2, var16(md, -0x6DB0));
  tw(md, C4(0x9E));
  if(!eq(md)) { set9E(md); return; }
  mw(md, 3, W(1));
  cmpr_(md, 3, 0x93);
  if(eq(md)) {
    hitSound(md, 0x9092);
    mw(md, 2, var16(md, -0x6DAC));
    slowBy(md, W(2));
    return;
  }
  cmpr_(md, 3, 0xA5);
  if(eq(md)) {
    // A bump: a jolt, and a spin if the car is fast.
    tw(md, C4(0x1A));
    if(!eq(md)) { clear9E(md); return; }
    mw(md, 1, rw(md, C4(0x34)));
    if(!eq(md)) { clear9E(md); return; }
    cmpm(md, C4(0xE), 0x800);
    if(mi(md)) { clear9E(md); return; }
    mw(md, 6, rw(md, C4(0x2DA)));
    mw(md, 6, W(6) | rw(md, C4(0x2D8)));
    if(!eq(md)) { clear9E(md); return; }
    tw(md, C4(0x10));
    if(eq(md)) {
      mw(md, 0, 0x24);
      sound(md, 0x901C);
    } else {
      mw(md, 0, 2);
      sound(md, 0x902A);
      mw(md, 0, rw(md, C4(0xC2)));
      cmpr_(md, 0, 0xC00);
      if(cs(md)) { clear9E(md); return; }
      mw(md, 1, 0x10);
      cmpr_(md, 0, 0x1000);
      if(!cs(md)) {
        addr_(md, 1, 0x10);
        cmpr_(md, 0, 0x1200);
        if(!cs(md)) addr_(md, 1, 0x10);
      }
      call(md, md_port_roomAhead, 0x9052);
      if(eq(md)) { clear9E(md); return; }
      mw(md, 2, rw(md, C4(0x10)));
      if(mi(md)) negr_(md, 1);
      pw(md, C4(0x2D8), W(1));
      pb(md, C4(0x2DC), 1);
    }
    slowBy(md, 0xC000);
    clear9E(md);
    return;
  }
  cmpr_(md, 3, 0x8B);
  if(eq(md)) {
    // A nitro.
    pickUp(md);
    cmps(md, rb(md, C4(0x2D4)), 8, 1);
    if(!cs(md)) return;
    wb(md, C4(0x2D4), (uint8_t) adds(md, rb(md, C4(0x2D4)), 1, 1));
    mw(md, 0, 9);
    mw(md, 1, 0);
    md_port_call(md, 0x102DC, 0x8F9A);
    return;
  }
  cmpr_(md, 3, 0x8C);
  if(eq(md)) {
    // A burst.
    tw(md, C4(0x2EA));
    if(!eq(md)) return;
    pw(md, C4(0x2F2), 0x19);
    pw(md, C4(0x2EA), 0xC8);
    mw(md, 0, 0xA);
    mw(md, 1, 0);
    md_port_call(md, 0x102DC, 0x8FBC);
    return;
  }
  cmpr_(md, 3, 0x8D);
  if(eq(md)) {
    // Money.
    pickUp(md);
    ww(md, C4(0x2BA), (uint16_t) adds(md, rw(md, C4(0x2BA)), 1, 2));
    mw(md, 0, 0xB);
    mw(md, 1, 0);
    md_port_call(md, 0x102DC, 0x8FE4);
    return;
  }
  cmpr_(md, 3, 0x87);
  if(eq(md)) { ramp(md, 2, 0x8EFE, false); return; }
  cmpr_(md, 3, 0x95);
  if(eq(md)) { ramp(md, 0x27, 0x8F60, true); return; }
  // $90AA: a crash.
  hitSound(md, 0x90BA);
  slowBy(md, W(2));
  mw(md, 0, W(1));
  shw(md, 0, 1, false, 8);
  addr_(md, 0, 0x10);
  mw(md, 2, rw(md, C4(4)));
  if(!mi(md)) negr_(md, 0);
  pw(md, C4(0x1C), W(0));
  set9E(md);
}

// $91C8: the knock from a hit, d0 = +$2E0 the speed before.
static void knock(Md* md) {
  mw(md, 0, rw(md, C4(0x2E0)));
  tw(md, C4(0x9E));
  if(!eq(md)) {
    // $927A: it hit something on the road.
    A[7] -= 2;
    ww(md, A[7], W(0));
    mw(md, 0, 1);
    wearAt(md, 0, 0x9284);
    mw(md, 0, rw(md, A[7]));
    A[7] += 2;
    mw(md, 1, rw(md, C4(0x2DA)));
    mw(md, 1, W(1) | rw(md, C4(0x2D8)));
    if(!eq(md)) return;
    tw(md, C4(0x36));
    if(!eq(md)) return;
    md_port_hardHit(md);
    return;
  }
  mw(md, 0, rw(md, C4(0xB6)));
  if(eq(md)) return;
  bool behind = mi(md);
  if(behind) negr_(md, 0);
  shw(md, 0, 3, true, 5);
  andr(md, 0, 3);
  addr_(md, 0, 1);
  wearAt(md, behind ? 1 : 0, behind ? 0x91EC : 0x91FA);
  mw(md, 0, 5);
  sound(md, 0x9204);
  mw(md, 0, rw(md, C4(0xB6)));
  if(lt(md)) return;
  mw(md, 1, rw(md, C4(0x2DA)));
  mw(md, 1, W(1) | rw(md, C4(0x2D8)));
  if(!eq(md)) return;
  tw(md, C4(0x36));
  if(!eq(md)) return;
  call(md, md_port_hardHit, 0x9224);
  mw(md, 1, rw(md, C4(0x2DA)));
  mw(md, 1, W(1) | rw(md, C4(0x2D8)));
  if(!eq(md)) {
    pw(md, C4(0xC2), rw(md, C4(0x2E0)));
    pw(md, C4(0xE), rw(md, C4(0x2E0)));
    return;
  }
  btst(md, rb(md, C4(0x293)), 0);
  if(eq(md)) return;
  // A message about the car it hit (one of the four at $9276, not the last one).
  for(;;) {
    md_port_call(md, 0x445A, 0x924C);
    nzw(md, W(0));
    if(mi(md)) return;
    andr(md, 0, 3);
    mb(md, 0, rb(md, 0x9276 + sx(W(0))));
    cmps(md, B(0), rb(md, C4(0x292)), 1);
    if(!eq(md)) break;
  }
  mw(md, 1, 1);
  md_port_call(md, 0x102DC, 0x926A);
  nzw(md, W(0));
  if(eq(md)) return;
  pb(md, C4(0x292), B(0));
}

void md_port_collideP1(Md* md) {   // $91B0
  A[4] = V(md, -0x6B3E);
  pw(md, C4(0x2F0), 0);
  call(md, md_port_roadObjects, 0x91BC);
  mw(md, 0, var16(md, -0x6B3A));
  call(md, md_port_hitOpponents, 0x91C4);
  call(md, md_port_hitP2, 0x91C8);
  knock(md);
}

void md_port_collideP2(Md* md) {   // $93E4
  A[4] = V(md, -0x66E6);
  tw(md, V(md, -0x6B6A));
  if(eq(md)) return;
  pw(md, C4(0x2F0), 0);
  call(md, md_port_roadObjects, 0x93F8);
  mw(md, 0, var16(md, -0x66E2));
  call(md, md_port_hitOpponents, 0x9400);
  call(md, md_port_hitP1, 0x9404);
  knock(md);
}
