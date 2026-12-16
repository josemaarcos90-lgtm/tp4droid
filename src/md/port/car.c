// The Mega Drive Top Gear 2's player cars in a race, translated from its 68000 code (see
// md_port.h). a4 is the car's block (player 1 at -$6B3E, player 2 at -$66E6).
//
// $CD84 (player 1) / $CD76 (player 2), once a frame from the game's logic ($DB02):
// - $CDEA: the message timers (+$2A6, +$2A0);
// - $D4C6: moves the car: distance along the track (+$0) by the speed (+$C2), across it
//   (+$4) by steering, the curve (the track's table at -$5FEC) and the drift (+$1C), within
//   -$6D78..-$6D74; the tyre squeal when sliding;
// - $CE18: the track's kind under the car (+$20, +$22);
// - $D644 / $D65E: the road's height and slope where the car is (+$12, +$14, +$16);
// - $DA82: the lap line ($102DC posts the message);
// - $CE5A: the car off the road's edges (+$2EC, +$2EE, with their sounds);
// - $D706: the demo's steering;
// - $CDBE / $CF7A: the engine and the gears: accelerator (bit 3 of +$30), brake (bit 2),
//   steering (bits 0 and 1), the nitro (+$2DA, with the wear table at $D116) and a spin
//   (+$2D8), the gear changes (+$26, the gearbox's tables at +$2C0..+$2C8), the revs
//   (-$6B9A, +$2A) and the speed (+$E, +$C2).
// The sound requests ($250E2, $25114) and the message poster ($102DC) run in the original.
//
// Every register, flag and byte ends as the original leaves it. Tables are read from the
// cartridge as the original reads them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])
#define B(r) ((uint8_t) D[r])
#define C4(o) (A[4] + (uint32_t) (o))

// Registers: move into, by size, with the flags of a move.
static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
// Memory: move to, with the flags.
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }
static void tw(Md* md, uint32_t a) { nzw(md, rw(md, a)); }
// Word arithmetic on a data register.
static void addr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) adds(md, W(r), v, 2)); }
static void subr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) subs(md, W(r), v, 2)); }
static void negr_(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) negs(md, W(r), 2)); }
static void cmpr_(Md* md, int r, uint16_t v) { cmps(md, W(r), v, 2); }
// Word arithmetic on memory.
static void addm(Md* md, uint32_t a, uint16_t v) { ww(md, a, (uint16_t) adds(md, rw(md, a), v, 2)); }
static void subm(Md* md, uint32_t a, uint16_t v) { ww(md, a, (uint16_t) subs(md, rw(md, a), v, 2)); }
static void shw(Md* md, int r, int type, bool left, int n) { D[r] = setlo(D[r], (uint16_t) shifts(md, W(r), 2, type, left, n)); }
static void shl_(Md* md, int r, int type, bool left, int n) { D[r] = shifts(md, D[r], 4, type, left, n); }
static void swp(Md* md, int r) { D[r] = (D[r] << 16) | (D[r] >> 16); nzl(md, D[r]); }
static void extl(Md* md, int r) { D[r] = sx(W(r)); nzl(md, D[r]); }
static void extw(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) (int16_t) (int8_t) B(r)); nzw(md, W(r)); }
static void negl(Md* md, int r) { D[r] = negs(md, D[r], 4); }
// bset #n on a data register: Z the bit before.
static void bset(Md* md, int r, int n) { btst(md, D[r], n); D[r] |= 1u << n; }

// A bsr / jsr to C: the return address on the stack while it runs.
static void call(Md* md, void (*fn)(Md*), uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  fn(md);
  A[7] += 4;
}
// A bra / jmp to the original: its rts takes the return address on the stack (ours).
static void jump(Md* md, uint32_t target) {
  uint32_t ret = rl(md, A[7]);
  A[7] += 4;
  md_port_call(md, target, ret);
  A[7] -= 4;
}
static void sound(Md* md, uint32_t target, uint32_t ret) { md_port_call(md, target, ret); }

// The track's kind of segment under d7 (the segment number's high word): its entry at
// -$1FE6, sixteen bytes each, index in d7.
static void segment(Md* md) {
  A[0] = A3(md, -0x54BE);
  mb(md, 7, rb(md, A[0] + sx(W(7))));
  mw(md, 7, W(7) & 0xFF);
}

static void timers(Md* md) {   // $CDEA
  mw(md, 0, rw(md, C4(0x2A6)));
  if(!mi(md)) {
    if(eq(md)) {
      wb(md, C4(0x2A2), 0);
      wb(md, C4(0x2A3), 0);
      nzb(md, 0);
    } else {
      subr_(md, 0, 1);
      pw(md, C4(0x2A6), W(0));
    }
  }
  mw(md, 0, rw(md, C4(0x2A0)));
  if(mi(md)) return;
  if(eq(md)) { pb(md, C4(0x29F), 0); return; }
  subr_(md, 0, 1);
  pw(md, C4(0x2A0), W(0));
}

static void kind(Md* md) {   // $CE18
  ml(md, 7, rl(md, C4(8)));
  swp(md, 7);
  segment(md);
  shw(md, 7, 0, true, 4);
  A[0] = A3(md, -0x1FE6);
  mw(md, 0, rw(md, A[0] + 8 + sx(W(7))));
  pw(md, C4(0x20), 0);
  cmpr_(md, 0, 2);
  if(eq(md)) { pw(md, C4(0x20), 1); return; }
  pw(md, C4(0x22), 0);
  cmpr_(md, 0, 3);
  if(eq(md)) pw(md, C4(0x22), 1);
}

static void edges(Md* md) {   // $CE5A
  mw(md, 1, rw(md, 0xCE58));
  mw(md, 2, W(1));
  addr_(md, 2, 0xC);
  mw(md, 0, rw(md, C4(4)));
  mw(md, 6, W(0));
  bool left = mi(md);
  bool near = false;
  if(left) negr_(md, 0);
  mw(md, 3, W(0));
  addr_(md, 3, 0x1E);
  cmpr_(md, 3, W(1));
  if(lt(md)) goto off;
  subr_(md, 3, 0xA);
  cmpr_(md, 3, W(2));
  if(!gt(md)) {
    near = true;
  } else {
    subr_(md, 0, 0x1E);
    cmpr_(md, 0, W(2));
    if(gt(md)) goto off;
    addr_(md, 0, 0xA);
    cmpr_(md, 0, W(1));
    if(lt(md)) goto off;
  }
  mw(md, 5, near == left ? 0x100 : 0x200);
  // $CECA
  mw(md, 4, rw(md, C4(0x2EC)));
  mw(md, 7, W(4));
  mw(md, 4, W(4) & 0xFF00);
  cmpr_(md, 5, W(4));
  if(eq(md)) {
    mw(md, 7, W(7) & 0xFF);
    if(eq(md)) goto clear;
    D[7] = setb(D[7], (uint8_t) subs(md, B(7), 1, 1));
  } else {
    mw(md, 7, 0xF);
    mw(md, 0, rw(md, C4(0x2DA)));
    mw(md, 0, W(0) | rw(md, C4(0x2D8)));
    if(eq(md)) {
      mw(md, 0, 0x24);
      sound(md, 0x250E2, 0xCEF0);
    }
  }
  mw(md, 5, W(5) | W(7));
  pw(md, C4(0x2EC), W(5));
  return;
off:
  pw(md, C4(0x2EC), 0);
clear:
  mw(md, 7, 0);
  mw(md, 0, rw(md, C4(0xC2)));
  if(!mi(md)) {
    mw(md, 0, W(0) & 0xFF00);
    if(!eq(md)) {
      mw(md, 0, W(6));
      bool neg = mi(md);
      if(neg) negr_(md, 0);
      mw(md, 3, W(0));
      addr_(md, 3, 0x14);
      cmpr_(md, 3, W(2));
      if(!lt(md)) {
        bset(md, 7, neg ? 1 : 0);
        subr_(md, 0, 0x1E);
        cmpr_(md, 0, W(2));
        if(!lt(md)) bset(md, 7, neg ? 0 : 1);
      }
    }
  }
  pw(md, C4(0x2EE), W(7));
  mw(md, 7, W(7) & 3);
  if(eq(md)) return;
  mw(md, 0, rw(md, C4(0x2DA)));
  mw(md, 0, W(0) | rw(md, C4(0x2D8)));
  if(!eq(md)) return;
  mw(md, 0, 6);
  sound(md, 0x250E2, 0xCF72);
}

// $8BC8 / $8BEA / $8C0C / $8C2E: the nitro's wear on one of four parts (d0 = 1): +$104..+$107
// count up from the limits at +$299..+$29B; +$108..+$10B their top two bits, summed in +$2E7.
void md_port_wear(Md* md, int part) {
  static const uint8_t limit[4] = {0x99, 0x9A, 0x9B, 0x9B};
  A[7] -= 4;
  ww(md, A[7], W(1));
  ww(md, A[7] + 2, W(2));
  mb(md, 1, rb(md, C4(0x200 + limit[part])));
  shw(md, 0, 1, true, 2);
  D[0] = setb(D[0], (uint8_t) subs(md, B(0), B(1), 1));
  if(!mi(md)) {
    mb(md, 2, rb(md, C4(0x104 + part)));
    shw(md, 0, 1, true, 1);
    D[2] = setb(D[2], (uint8_t) adds(md, B(2), B(0), 1));
    if(cs(md)) mw(md, 2, 0xFFFF);
    pb(md, C4(0x104 + part), B(2));
  }
  mw(md, 2, 0);
  mw(md, 1, 3);
  for(int k = 0; k < 4; k++) {
    mb(md, 0, rb(md, C4(0x104 + k)));
    D[0] = setb(D[0], (uint8_t) shifts(md, B(0), 1, 3, true, 2));
    mw(md, 0, W(0) & W(1));
    pb(md, C4(0x108 + k), B(0));
    addr_(md, 2, W(0));
  }
  pb(md, C4(0x2E7), B(2));
  D[1] = sx(rw(md, A[7]));
  D[2] = sx(rw(md, A[7] + 2));
  A[7] += 4;
}
static void wear0(Md* md) { md_port_wear(md, 0); }
static void wear1(Md* md) { md_port_wear(md, 1); }
static void wear2(Md* md) { md_port_wear(md, 2); }
static void wear3(Md* md) { md_port_wear(md, 3); }

// d0 = d7 over the gear d2's ratio (+$2C8's table), as $D19E / $D34C / $D402 do it.
static void revs(Md* md, int gear) {
  mw(md, 0, W(7));
  extl(md, 0);
  swp(md, 0);
  mw(md, 2, W(gear));
  A[0] = rl(md, C4(0x2C8));
  addr_(md, 2, W(2));
  mw(md, 2, rw(md, A[0] + sx(W(2))));
  D[0] = divu(md, D[0], W(2));
}

// d7 less n, kept if it would go below 0.
static void slow(Md* md, uint16_t n) {
  mw(md, 0, W(7));
  subr_(md, 7, n);
  if(cs(md)) mw(md, 7, W(0));
}

// $CF7A
static void engine(Md* md) {
  tw(md, C4(0x38));
  if(!eq(md)) {
    subm(md, C4(0x36), 0x50);
    mw(md, 0, rw(md, C4(0x36)));
    addr_(md, 0, rw(md, C4(0x34)));
    if(mi(md)) {
      ww(md, C4(0x36), (uint16_t) negs(md, rw(md, C4(0x36)), 2));
      ww(md, C4(0x36), (uint16_t) shifts(md, rw(md, C4(0x36)), 2, 1, false, 1));
      cmps(md, rw(md, C4(0x36)), 0x100, 2);
      if(!(!flag(md, FN))) {
        pw(md, C4(0x38), 0);
        pw(md, C4(0x36), 0);
      }
      mw(md, 0, 0);
    }
    pw(md, C4(0x34), W(0));
  } else {
    tw(md, C4(0xE));
    bool reset = eq(md);
    if(!reset) { tw(md, C4(0xF8)); reset = eq(md); }
    if(reset) {
      mw(md, 0, 0);
      pw(md, C4(0xF8), W(0));
      negr_(md, 0);
      pw(md, C4(0x34), W(0));
    }
  }
  // $CFCC
  mw(md, 6, rw(md, C4(0x10)));
  mw(md, 7, rw(md, C4(0xE)));
  ml(md, 4, rl(md, C4(4)));
  mw(md, 3, rw(md, C4(0x26)));
  pw(md, C4(0x24), 0);
  tw(md, C4(0x2D8));
  if(!eq(md)) {
    // A spin: the engine idles down.
    pw(md, C4(0x24), 0);
    wb(md, C4(0x2DC), (uint8_t) subs(md, rb(md, C4(0x2DC)), 1, 1));
    if(!eq(md)) goto steer;
    ml(md, 0, 0);
    mw(md, 0, W(7));
    shl_(md, 0, 1, true, 6);
    swp(md, 0);
    mw(md, 0, W(0) & 0xF);
    pb(md, C4(0x2DC), rb(md, 0xD042 + sx(W(0))));
    mw(md, 0, rw(md, C4(0x2D8)));
    btst(md, D[0], 15);
    if(!eq(md)) {
      addr_(md, 0, 1);
      mw(md, 1, W(0));
      negr_(md, 1);
    } else {
      subr_(md, 0, 1);
      mw(md, 1, W(0));
    }
    pw(md, C4(0x2D8), W(0));
    if(!eq(md)) {
      mw(md, 1, W(1) & 3);
      if(eq(md)) {
        mw(md, 0, 2);
        sound(md, 0x250E2, 0xD030);
      }
    }
    slow(md, 0x40);
    mw(md, 6, 0);
    goto steer;
  }
  tw(md, C4(0x2DA));
  if(!eq(md)) {
    // The nitro.
    pw(md, C4(0x24), 0);
    wb(md, C4(0x2DC), (uint8_t) subs(md, rb(md, C4(0x2DC)), 1, 1));
    if(!eq(md)) goto steer;
    ml(md, 0, 0);
    mw(md, 0, W(7));
    shl_(md, 0, 1, true, 6);
    swp(md, 0);
    mw(md, 0, W(0) & 0xF);
    pb(md, C4(0x2DC), rb(md, 0xD0C2 + sx(W(0))));
    mw(md, 0, rw(md, C4(0x2DA)));
    btst(md, D[0], 15);
    if(!eq(md)) {
      addr_(md, 0, 1);
      mw(md, 1, W(0));
      negr_(md, 0);
    } else {
      subr_(md, 0, 1);
      mw(md, 1, W(0));
    }
    pw(md, C4(0x2DA), W(0));
    mw(md, 0, W(0) & 3);
    shw(md, 0, 1, true, 2);
    A[0] = rl(md, 0xD116 + sx(W(0)));
    mw(md, 0, 1);
    static void (*const parts[4])(Md*) = {wear1, wear2, wear0, wear3};
    static const uint32_t at[4] = {0x8BEA, 0x8C0C, 0x8BC8, 0x8C2E};
    int part = 0;
    while(part < 3 && at[part] != A[0]) part++;
    if(at[part] == A[0]) call(md, parts[part], 0xD0A2);
    else md_port_call(md, A[0], 0xD0A2);
    slow(md, 0x20);
    mw(md, 6, 0);
    subr_(md, 1, 1);
    mb(md, 0, rb(md, 0xD0EE + sx(W(1))));
    if(!eq(md)) sound(md, 0x25114, 0xD0BE);
    goto steer;
  }
  tw(md, C4(0x38));
  if(!eq(md)) {
    slow(md, 0x10);
    mw(md, 6, 0);
    mw(md, 0, rw(md, C4(0x34)));
    if(eq(md)) {
      mw(md, 0, 0x26);
      sound(md, 0x25114, 0xD148);
    }
    // $D148: in the air, the revs follow the accelerator.
    btst(md, rb(md, C4(0x30)), 3);
    if(!eq(md)) {
      mw(md, 0, rw(md, C4(0x2A)));
      addr_(md, 0, 0x64);
      cmpr_(md, 0, 0x1F40);
      if(!cs(md)) mw(md, 0, 0x1F3F);
    } else {
      mw(md, 0, rw(md, C4(0x2A)));
      subr_(md, 0, 0x64);
      cmpr_(md, 0, 0);
      if(mi(md)) mw(md, 0, 0);
    }
    pw(md, A3(md, -0x6B9A), W(0));
    goto steer;
  }
  // $D186: steering, then the engine's pull in this gear.
  btst(md, rb(md, C4(0x30)), 0);
  if(!eq(md)) subr_(md, 6, rw(md, C4(0xFE)));
  btst(md, rb(md, C4(0x30)), 1);
  if(!eq(md)) addr_(md, 6, rw(md, C4(0xFE)));
  revs(md, 3);
  cmpr_(md, 0, 0x1F40);
  if(!cs(md)) mw(md, 0, 0x1F3F);
  mw(md, 1, 0);
  bool curve;   // the torque table at $642A (accelerator on, in the gear changes)
  tw(md, C4(0xBA));
  if(eq(md)) {
    tw(md, C4(0x2EA));
    curve = !eq(md);
  } else {
    curve = true;
  }
  bool pull;
  if(curve) {
    A[0] = 0x642A;
    btst(md, rb(md, C4(0x30)), 3);
    if(!eq(md)) {
      pull = true;
    } else {
      A[0] = rl(md, C4(0x2C4));
      pull = false;
    }
  } else {
    A[0] = rl(md, C4(0x2C4));
    btst(md, rb(md, C4(0x30)), 3);
    if(!eq(md)) {
      A[0] = rl(md, C4(0x2C0));
      mw(md, 1, 0);
      mb(md, 1, rb(md, C4(0x2E7)));
      mw(md, 5, W(3));
      ml(md, 1, mulu(md, D[1], W(5)));
      negr_(md, 1);
      addr_(md, 1, rw(md, C4(0x2CC)));
      addr_(md, 1, 0x14);
      pull = true;
    } else {
      pull = false;
    }
  }
  if(pull) {
    pw(md, C4(0x24), 0xFFFF);
    shw(md, 0, 1, false, 7);
    addr_(md, 0, W(0));
    mw(md, 0, rw(md, A[0] + sx(W(0))));
  } else {
    shw(md, 0, 1, false, 7);
    addr_(md, 0, W(0));
    mw(md, 0, rw(md, A[0] + sx(W(0))));
    subr_(md, 0, 1);
    btst(md, D[7], 12);
    if(eq(md)) subr_(md, 0, 0x19);
  }
  // $D224
  addr_(md, 0, W(1));
  extl(md, 0);
  ml(md, 1, D[0]);
  D[0] = adds(md, D[0], D[1], 4);
  D[0] = adds(md, D[0], D[1], 4);
  shl_(md, 0, 0, true, 8);
  shl_(md, 0, 0, true, 2);
  shw(md, 2, 1, false, 1);
  D[0] = divs(md, D[0], W(2));
  addr_(md, 7, W(0));
  cmps(md, A[0], rl(md, C4(0x2C4)), 4);
  if(!eq(md)) {
    pw(md, C4(0xBE), 0);
    mw(md, 1, W(7));
    subr_(md, 1, rw(md, C4(0xC2)));
    cmpr_(md, 1, rw(md, C4(0x100)));
    if(!mi(md)) {
      // The wheels spin: the speed catches up with the engine a little at a time.
      pw(md, C4(0xBE), 1);
      shw(md, 1, 1, false, 5);
      addm(md, C4(0xC2), W(1));
      cmps(md, rw(md, C4(0xC2)), 0, 2);
      if(mi(md)) {
        pw(md, C4(0xC2), 0);
        pw(md, C4(0xBE), 0);
        goto steer;
      }
      mw(md, 0, 0x24);
      mb(md, 1, rb(md, A3(md, -0x5FF0)));
      mb(md, 1, B(1) | rb(md, A3(md, -0x5FF2)));
      if(!eq(md)) mw(md, 0, 6);
      mw(md, 1, var16(md, -0x607C));
      mw(md, 1, W(1) & 7);
      if(eq(md)) sound(md, 0x250E2, 0xD29A);
      goto steer;
    }
  }
  pw(md, C4(0xC2), W(7));
  pw(md, C4(0xBE), 0);
steer:
  // $D29A: the steering settles back, within -$20..$20.
  addr_(md, 6, rw(md, C4(0xC4)));
  nzw(md, W(6));
  if(!eq(md)) {
    if(mi(md)) addr_(md, 6, 1);
    else subr_(md, 6, 1);
  }
  cmpr_(md, 6, 0x20);
  if(!mi(md)) ml(md, 6, 0x20);
  cmpr_(md, 6, 0xFFE0);
  if(mi(md)) ml(md, 6, 0xFFFFFFE0u);
  if(md_port_pad) mw(md, 6, (uint16_t) md_port_padTurn(md_port_pad, A[4], rb(md, C4(0x30)), (int16_t) W(6)));
  for(int k = 0; k < 2; k++) {
    uint32_t a = C4(k ? 0x1C : 0xC4);
    tw(md, a);
    if(!eq(md)) {
      if(mi(md)) addm(md, a, 1);
      else subm(md, a, 1);
    }
  }
  tw(md, C4(0x34));
  if(eq(md) || mi(md)) {
    // On the ground: the surface's grip ($D2E6), the slope (+$16) and the brake ($D320).
    ml(md, 0, D[4]);
    swp(md, 0);
    addr_(md, 0, 0x200);
    shw(md, 0, 1, false, 4);
    pw(md, C4(0xF6), 0);
    A[0] = rl(md, A3(md, -0x6DA4));
    mb(md, 0, rb(md, A[0] + sx(W(0))));
    if(!eq(md)) {
      pw(md, C4(0xF6), 1);
      extw(md, 0);
      shw(md, 0, 0, true, 6);
      ml(md, 7, mulu(md, D[7], W(0)));
      swp(md, 7);
    }
    mw(md, 0, rw(md, C4(0x16)));
    if(!mi(md)) {
      shw(md, 0, 1, false, 7);
    } else {
      negr_(md, 0);
      shw(md, 0, 1, false, 5);
      negr_(md, 0);
    }
    addr_(md, 7, W(0));
    btst(md, rb(md, C4(0x30)), 2);
    if(!eq(md)) {
      subr_(md, 7, 0x30);
      pw(md, C4(0xF2), 0xFFFF);
    } else {
      pw(md, C4(0xF2), 0);
    }
  }
  // $D33A
  tw(md, C4(0x34));
  if(eq(md)) {
    cmpr_(md, 7, 0);
    if(mi(md)) mw(md, 7, 0);
    revs(md, 3);
    cmpr_(md, 0, 0);
    if(mi(md)) mw(md, 0, 0);
    cmpr_(md, 0, 0x1F3F);
    if(!mi(md)) mw(md, 0, 0x1F3F);
    pw(md, A3(md, -0x6B9A), W(0));
    ml(md, 0, mulu(md, D[0], W(2)));
    swp(md, 0);
    mw(md, 7, W(0));
    mw(md, 1, W(3));
    bool change = false;
    tw(md, C4(0x1A));
    bool automatic = !eq(md);
    if(!automatic) { tw(md, C4(0xBA)); automatic = !eq(md); }
    if(!automatic) { tw(md, C4(0x2F8)); automatic = !eq(md); }
    if(!automatic) {
      // The manual gearbox: up (bit 5 newly pressed) or down (bit 6).
      btst(md, rb(md, C4(0x2E)), 5);
      bool up = false;
      if(!eq(md)) {
        cmpr_(md, 3, rw(md, C4(0x2E8)));
        up = !eq(md);
      }
      if(up) {
        addr_(md, 1, 1);
        change = true;
      } else {
        btst(md, rb(md, C4(0x2E)), 6);
        if(!eq(md)) {
          nzw(md, W(3));
          if(!eq(md)) {
            subr_(md, 1, 1);
            change = true;
          }
        }
      }
    } else {
      tw(md, C4(0x2F6));
      if(!eq(md)) {
        subm(md, C4(0x2F6), 1);
      } else {
        mw(md, 0, var16(md, -0x6B9A));
        cmpr_(md, 0, rw(md, C4(0x2A)));
        bool down = eq(md) || cs(md);
        if(down) {
          cmpr_(md, 0, rw(md, C4(0x2D0)));
          down = cs(md);
        }
        if(down) {
          nzw(md, W(1));
          if(!eq(md)) {
            subr_(md, 1, 1);
            pw(md, C4(0x2F4), 0xFFF6);
            pw(md, C4(0x2F6), 0xF);
            change = true;
          }
        } else {
          cmpr_(md, 0, rw(md, C4(0x2CE)));
          if(!cs(md)) {
            cmpr_(md, 1, rw(md, C4(0x2E8)));
            if(!eq(md)) {
              addr_(md, 1, 1);
              pw(md, C4(0x2F4), 5);
              pw(md, C4(0x2F6), 0xF);
              change = true;
            }
          }
        }
      }
    }
    if(change) {
      // $D402: the new gear, if the revs fit it.
      revs(md, 1);
      cmpr_(md, 0, 0);
      if(!cs(md)) {
        cmpr_(md, 0, 0x1F3F);
        if(cs(md)) {
          pw(md, A3(md, -0x6B9A), W(0));
          ml(md, 0, mulu(md, D[0], W(2)));
          swp(md, 0);
          mw(md, 7, W(0));
          mw(md, 3, W(1));
          pw(md, C4(0xC2), W(7));
        }
      }
    }
  }
  // $D432
  pw(md, C4(0x26), W(3));
  pw(md, C4(0x10), W(6));
  pw(md, C4(0xE), W(7));
  pw(md, C4(0x2A), var16(md, -0x6B9A));
}

static void engineCall(Md* md) { engine(md); }

void md_port_carEngine(Md* md) {   // $CDBE
  tw(md, C4(0x1A));
  if(eq(md)) { engine(md); return; }   // beq.w: a jump
  A[7] -= 2;
  ww(md, A[7], rw(md, C4(0xE)));
  nzw(md, rw(md, C4(0xE)));
  call(md, engineCall, 0xCDCE);
  pw(md, C4(0xE), rw(md, A[7]));
  A[7] += 2;
  subm(md, C4(0xE), 0x30);
  pw(md, C4(0xC2), rw(md, C4(0xE)));
  if(mi(md)) {
    pw(md, C4(0xE), 0);
    pw(md, C4(0xC2), 0);
  }
}

// d1 shifted right 11 (asr #3, then the product, asr #8 and #2), keeping the sign as the
// original does: by its magnitude.
static void scaleSigned(Md* md, uint16_t factor) {
  nzl(md, D[1]);
  bool neg = mi(md);
  if(neg) negl(md, 1);
  shl_(md, 1, 0, false, 3);
  ml(md, 1, muls(md, D[1], factor));
  shl_(md, 1, 0, false, 8);
  shl_(md, 1, 0, false, 2);
  if(neg) negl(md, 1);
}

void md_port_carMove(Md* md) {   // $D4C6
  ml(md, 4, rl(md, C4(4)));
  ml(md, 7, rl(md, C4(0)));
  mw(md, 0, rw(md, C4(0xC2)));
  extl(md, 0);
  A[7] -= 4;
  pl(md, A[7], D[0]);
  if(!mi(md)) {
    nzw(md, var16(md, -0x6B9C));
    if(eq(md)) {
      ml(md, 1, D[0]);
      shl_(md, 0, 1, true, 2);
      D[0] = adds(md, D[0], D[1], 4);
      D[0] = divu(md, D[0], 6);
      ml(md, 0, D[0] & 0xFFFF);
    }
    D[7] = adds(md, D[7], D[0], 4);
  }
  ml(md, 0, rl(md, A[7]));
  A[7] += 4;
  pl(md, C4(0), D[7]);
  nzw(md, W(0));
  if(!eq(md)) {
    tw(md, C4(0x24));
    if(!eq(md)) {
      cmpr_(md, 0, rw(md, C4(0xFA)));
      if(!cs(md)) {
        addr_(md, 0, rw(md, C4(0xFA)));
        shw(md, 0, 1, false, 1);
      }
    }
    cmpr_(md, 0, rw(md, C4(0xFC)));
    if(cs(md)) {
      addr_(md, 0, rw(md, C4(0xFC)));
      shw(md, 0, 1, false, 1);
    }
  }
  // $D518: across the track by the steering.
  mw(md, 1, W(0));
  ml(md, 1, muls(md, D[1], rw(md, C4(0x10))));
  scaleSigned(md, rw(md, C4(0x102)));
  D[4] = adds(md, D[4], D[1], 4);
  tw(md, C4(0x1A));
  if(eq(md)) {
    bool slide;
    tw(md, C4(0xE));
    bool spin = !eq(md);
    if(spin) { tw(md, C4(0xBE)); spin = !eq(md); }
    if(spin) {
      ml(md, 1, 0xFFFFFFFFu);
      slide = true;
    } else {
      mw(md, 1, rw(md, C4(0xE)));
      subr_(md, 1, W(0));
      ml(md, 1, muls(md, D[1], rw(md, C4(0x10))));
      if(mi(md)) negl(md, 1);
      D[1] = subs(md, D[1], 0x8000, 4);
      slide = !mi(md);
    }
    if(slide) {
      tw(md, C4(0xA8));
      if(mi(md)) {
        cmps(md, var16(md, -0x6BA2), 0x32, 2);
        if(!mi(md)) {
          pw(md, A3(md, -0x6A94), 1);
          pw(md, A3(md, -0x6A96), 0);
          pw(md, C4(0xA8), W(0));
        }
      }
    }
  }
  // $D58A: the curve pushes the car out, by the speed.
  mw(md, 0, rw(md, C4(0x12)));
  addr_(md, 0, W(0));
  extl(md, 0);
  A[0] = rl(md, A3(md, -0x5FEC));
  A[0] = rl(md, A[0] + 0x28);
  A[0] += D[0];
  mw(md, 0, rw(md, A[0]));
  ml(md, 0, muls(md, D[0], rw(md, C4(0xE))));
  D[4] = adds(md, D[4], D[0], 4);
  ml(md, 0, rl(md, C4(0x1C)));
  if(mi(md)) {
    negl(md, 0);
    shl_(md, 0, 0, false, 1);
    negl(md, 0);
  } else {
    shl_(md, 0, 0, false, 1);
  }
  D[4] = adds(md, D[4], D[0], 4);
  swp(md, 4);
  ml(md, 0, var16(md, -0x6D78) << 16 | var16(md, -0x6D76));
  cmpr_(md, 4, W(0));
  if(mi(md)) ml(md, 4, D[0]);
  ml(md, 0, (uint32_t) var16(md, -0x6D74) << 16 | var16(md, -0x6D72));
  cmpr_(md, 4, W(0));
  if(!mi(md)) ml(md, 4, D[0]);
  swp(md, 4);
  ml(md, 0, rl(md, C4(4)));
  pl(md, C4(4), D[4]);
  D[4] = subs(md, D[4], D[0], 4);
  ml(md, 0, 0);
  mw(md, 0, rw(md, C4(0x10)));
  mw(md, 1, W(0));
  if(mi(md)) negr_(md, 1);
  cmpr_(md, 1, 0x20);
  if(lt(md)) return;
  // Steering hard against the way the car moves across: the tyres squeal.
  swp(md, 0);
  ml(md, 0, D[0] ^ D[4]);
  btst(md, D[0], 31);
  if(eq(md)) return;
  nzl(md, D[4]);
  if(mi(md)) negl(md, 4);
  cmps(md, D[4], 0x10000, 4);
  if(lt(md)) return;
  mw(md, 0, var16(md, -0x607C));
  btst(md, D[0], 2);
  if(!eq(md)) return;
  mw(md, 1, W(0));
  cmps(md, D[4], 0x58000, 4);
  if(!lt(md)) {
    mw(md, 0, W(0) & 1);
    if(!eq(md)) return;
    mw(md, 0, 0x23);
    btst(md, D[1], 1);
    if(!eq(md)) mw(md, 0, 0x24);
  } else {
    mw(md, 0, W(0) & 1);
    if(!eq(md)) return;
    mw(md, 0, 0x23);
  }
  sound(md, 0x250E2, 0xD642);
}

// $D65E: the road where d0 (segment and fraction) is: d4 the segment's slope, d5 its height
// (from +1 and +$C of its entry), d6 its bank (+0 and +$A, by -$6030), d7 the next index.
static void road(Md* md) {
  ml(md, 7, D[0]);
  swp(md, 7);
  segment(md);
  pb(md, C4(0x29D), B(7));
  shw(md, 7, 1, true, 4);
  mw(md, 3, W(0));
  shw(md, 3, 1, false, 4);
  A[0] = A3(md, -0x1FE6);
  uint32_t e = A[0] + sx(W(7));
  mb(md, 2, rb(md, e + 1));
  D[2] = setb(D[2], (uint8_t) adds(md, B(2), B(2), 1));
  extw(md, 2);
  ml(md, 2, muls(md, D[2], W(3)));
  nzl(md, D[2]);
  if(mi(md)) {
    negl(md, 2);
    shl_(md, 2, 0, false, 8);
    negl(md, 2);
  } else {
    shl_(md, 2, 0, false, 8);
  }
  mw(md, 1, rw(md, e + 0xC));
  shw(md, 1, 1, true, 5);
  addr_(md, 2, W(1));
  negr_(md, 2);
  mw(md, 5, W(2));
  mb(md, 2, rb(md, e));
  extw(md, 2);
  mw(md, 4, W(2));
  ml(md, 2, muls(md, D[2], W(3)));
  nzl(md, D[2]);
  if(mi(md)) {
    negl(md, 2);
    shl_(md, 2, 1, false, 7);
    negl(md, 2);
  } else {
    shl_(md, 2, 1, false, 7);
  }
  mw(md, 1, rw(md, e + 0xA));
  shw(md, 1, 1, true, 5);
  addr_(md, 2, W(1));
  ml(md, 2, muls(md, D[2], var16(md, -0x6030)));
  nzl(md, D[2]);
  if(mi(md)) {
    negl(md, 2);
    shl_(md, 2, 0, false, 8);
    shl_(md, 2, 0, false, 1);
    negl(md, 2);
  } else {
    shl_(md, 2, 1, false, 8);
    shl_(md, 2, 1, false, 1);
  }
  mw(md, 6, W(2));
  shw(md, 0, 1, false, 6);
  shw(md, 0, 1, false, 8);
  addr_(md, 0, W(0));
  addr_(md, 7, W(0));
}

void md_port_carRoad(Md* md) {   // $D644
  pw(md, C4(0x2E0), rw(md, C4(0xE)));
  ml(md, 0, rl(md, C4(8)));
  call(md, road, 0xD650);
  pw(md, C4(0x12), W(4));
  pw(md, C4(0x16), W(5));
  pw(md, C4(0x14), W(6));
}

void md_port_carLap(Md* md) {   // $DA82
  mw(md, 7, rw(md, C4(8)));
  segment(md);
  shw(md, 7, 0, true, 4);
  A[0] = A3(md, -0x1FE6);
  mw(md, 0, rw(md, A[0] + 8 + sx(W(7))));
  cmpr_(md, 0, 1);
  bool line = eq(md);
  if(!line) { cmpr_(md, 0, 4); line = eq(md); }
  if(!line) { pw(md, C4(0x18), 0); return; }
  tw(md, C4(0x18));
  if(!eq(md)) return;
  addm(md, C4(0x18), 1);
  mw(md, 0, rw(md, C4(0xCA)));
  addr_(md, 0, 1);
  pw(md, C4(0xCA), W(0));
  if(eq(md)) return;
  mw(md, 1, 0);
  A[0] = rl(md, A3(md, -0x5FEC));
  mb(md, 1, rb(md, A[0] + 7));
  subr_(md, 1, rw(md, C4(0xCA)));
  mw(md, 0, 4);
  cmpr_(md, 1, 1);
  if(!eq(md)) mw(md, 0, 2);
  mw(md, 1, 0);
  jump(md, 0x102DC);   // bra.w
}

void md_port_carDemo(Md* md) {   // $D706: the demo steers to the middle of the road
  mw(md, 1, rw(md, C4(0)));
  shw(md, 1, 0, true, 4);
  A[0] = A3(md, -0x1FE6);
  mb(md, 0, rb(md, A[0] + 0xE));
  extw(md, 0);
  mb(md, 2, rb(md, A[0] + 0xF));
  extw(md, 2);
  addr_(md, 0, W(2));
  mb(md, 2, rb(md, A[0] + 0x10 + sx(W(1))));
  extw(md, 2);
  negr_(md, 2);
  addr_(md, 0, W(2));
  mb(md, 2, rb(md, A[0] + 0x20 + sx(W(1))));
  extw(md, 2);
  negr_(md, 2);
  addr_(md, 0, W(2));
  shw(md, 0, 0, false, 1);
  mw(md, 1, rw(md, C4(4)));
  shw(md, 1, 0, false, 4);
  ml(md, 2, 0);
  subr_(md, 0, W(1));
  if(!eq(md)) {
    if(!mi(md)) {
      mw(md, 0, W(0) & 0xFFF8);
      if(!eq(md)) ml(md, 2, 2);
    } else {
      negr_(md, 0);
      mw(md, 0, W(0) & 0xFFF8);
      if(!eq(md)) ml(md, 2, 1);
    }
  }
  mw(md, 2, W(2) | 8);
  pb(md, C4(0x30), B(2));
}

void md_port_carTimers(Md* md) { timers(md); }   // $CDEA
void md_port_carKind(Md* md) { kind(md); }       // $CE18
void md_port_carEdges(Md* md) { edges(md); }     // $CE5A

static void car(Md* md) {
  call(md, timers, 0xCD8C);
  call(md, md_port_carMove, 0xCD90);
  call(md, kind, 0xCD94);
  call(md, md_port_carRoad, 0xCD98);
  call(md, md_port_carLap, 0xCD9C);
  call(md, edges, 0xCDA0);
  nzw(md, var16(md, -0x6BCE));
  if(!eq(md)) call(md, md_port_carDemo, 0xCDAA);
  call(md, md_port_carEngine, 0xCDAE);
  mw(md, 0, rw(md, C4(0x2F2)));
  if(eq(md)) return;
  md_port_call(md, 0x25114, 0xCDBC);
}

void md_port_carLogicP1(Md* md) {   // $CD84
  A[4] = A3(md, -0x6B3E);
  car(md);
}

void md_port_carLogicP2(Md* md) {   // $CD76
  nzw(md, var16(md, -0x6B6A));
  if(eq(md)) return;
  A[4] = A3(md, -0x66E6);
  car(md);
}
