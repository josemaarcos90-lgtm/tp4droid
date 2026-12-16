// The Mega Drive Top Gear 2's vertical interrupt, translated from its 68000 code (see md_port.h).
//
// $4714 is the vertical interrupt (its vector in RAM at $FF01EC). While it runs, the vector
// points at $49CC, so an interrupt that comes before it is done only sets up the next frame's
// line scroll. $4714 itself:
// - with a race frame ready (-$5FE4), sends it ($4A24); else, at the start of a race (-$6043)
//   sets the screen up ($12F0, $5218); else updates the dashboard ($E4A0) and the flashing
//   colours and lights;
// - sets up the line scroll for the frame (a5, $FF01E6), runs the sound drivers ($70010 and
//   $7001C), the music's tempo every other frame ($665A), the peak of words sent (-$6084);
// - runs the game's logic ($DB02) with the interrupts on, then notes whether each car moved far
//   enough (-$60D8 / -$60D7) for the next frame's scroll to start from the other buffer.
//
// Every register, flag and byte (VDP included) ends as the original leaves it.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }
static uint16_t var(Md* md, int32_t off) { return var16(md, off); }
static uint8_t varb(Md* md, int32_t off) { return rb(md, A3(md, off)); }
static uint32_t varl(Md* md, int32_t off) { return rl(md, A3(md, off)); }
static void ctlW(Md* md, uint16_t v) { md_write16(md, A[6] + 4, v); nzw(md, v); }
static void ctlL(Md* md, uint32_t v) {
  md_write16(md, A[6] + 4, (uint16_t) (v >> 16));
  md_write16(md, A[6] + 6, (uint16_t) v);
  nzl(md, v);
}
static void dataW(Md* md, uint16_t v) { md_write16(md, A[6], v); nzw(md, v); }
// addq.w #1 to memory: every flag.
static void incW(Md* md, uint32_t a) { ww(md, a, addw(md, rw(md, a), 1)); }
static void incB(Md* md, uint32_t a) {
  uint8_t v = rb(md, a), r = (uint8_t) (v + 1);
  bool v_ = v == 0x7F;
  setAll(md, (v == 0xFF ? FX | FC : 0) | (r & 0x80 ? FN : 0) | (r == 0 ? FZ : 0) | (v_ ? FV : 0));
  wb(md, a, r);
}
static uint32_t subl(Md* md, uint32_t dst, uint32_t src) {
  uint16_t f = subFlags(dst, src, 0x80000000u);
  setAll(md, f | (f & FC ? FX : 0));
  return dst - src;
}
// A jsr / bsr to a translated routine: its return address on the stack while it runs.
static void callC(Md* md, void (*fn)(Md*), uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  fn(md);
  A[7] += 4;
}
// movem.l of d0-d7/a0-a4/a6, the lowest register at the lowest address.
static int saved(int i) { return i < 8 ? i : 8 + (i - 8 < 5 ? i - 8 : 6); }
static uint32_t* reg(Md* md, int i) { int r = saved(i); return r < 8 ? &D[r] : &A[r - 8]; }

// $49CC: the vertical interrupt while $4714 is still running.
void md_port_lateVblank(Md* md) {
  A[7] -= 8;
  wl(md, A[7], A[3]);
  wl(md, A[7] + 4, A[4]);
  A[3] = 0xFF8408;
  A[5] = varl(md, -0x60EA);
  nzw(md, var(md, -0x6B6A));
  if(!eq(md)) {
    nzb(md, varb(md, -0x5FE2));
    if(eq(md)) {
      nzb(md, varb(md, -0x60D8));
      if(!eq(md)) A[5] = varl(md, -0x60DC);
      A[4] = varl(md, -0x60EA);
      nzb(md, varb(md, -0x60D7));
      if(!eq(md)) A[4] = varl(md, -0x60DC);
      A[4] += varl(md, -0x60E4);
      pl(md, 0xFF01E6, A[4]);
    }
  }
  ctlW(md, 0x8A00);
  ctlL(md, 0x80148164);
  ctlL(md, 0x40000010);
  A[3] = rl(md, A[7]);
  A[4] = rl(md, A[7] + 4);
  A[7] += 8;
}

// $47D6..$4880: the flashing colour and the two lights.
static void lights(Md* md) {
  mw(md, 0, var(md, -0x60F6));
  if(!eq(md)) {
    mw(md, 1, 0xCCC);
    ctlL(md, 0xC07E0000);
    D[0] = setlo(D[0], subw(md, W(0), 1));
    pw(md, A3(md, -0x60F6), W(0));
    D[0] = setlo(D[0], lsrw(md, W(0), 1));
    mw(md, 0, W(0) & 0xF);
    A[0] = 0x49BC;
    uint8_t b = rb(md, A[0] + sx(W(0)));
    D[0] = setb(D[0], b);
    nzb(md, b);
    if(eq(md)) mw(md, 1, var(md, -0x60F8));
    dataW(md, W(1));
  }
  nzw(md, var(md, -0x6BA2));
  if(flag(md, FN)) return;
  static const int32_t flagVar[2] = {-0x6A4C, -0x65F4}, lightVar[2] = {-0x6100, -0x60FE};
  static const uint32_t at[2] = {0xC00E0000, 0xC02E0000};
  for(int k = 0; k < 2; k++) {
    nzw(md, var(md, flagVar[k]));
    if(eq(md)) {
      nzw(md, var(md, lightVar[k]));
      if(flag(md, FN)) continue;
      ctlL(md, at[k]);
      pw(md, A3(md, lightVar[k]), 0xFFFF);
      dataW(md, 0xA);
    } else {
      nzw(md, var(md, lightVar[k]));
      if(eq(md)) continue;
      ctlL(md, at[k]);
      pw(md, A3(md, lightVar[k]), 0);
      dataW(md, 0xE);
    }
  }
}

static void lightsOff(Md* md) {
  pw(md, A3(md, -0x6100), 0xFFFF);
  pw(md, A3(md, -0x60FE), 0xFFFF);
  pw(md, A3(md, -0x6A4C), 0);
  pw(md, A3(md, -0x65F4), 0);
}

// Whether a car moved far enough since the last frame (sgt of the distance against $4000).
static void farEnough(Md* md, int32_t now, int32_t then, int32_t note) {
  ml(md, 0, varl(md, now));
  D[0] = subl(md, D[0], varl(md, then));
  cmpl(md, D[0], 0x4000);
  wb(md, A3(md, note), gt(md) ? 0xFF : 0);
}

void md_port_vblank(Md* md) {
  A[7] -= 56;
  for(int i = 0; i < 14; i++) wl(md, A[7] + 4u * (uint32_t) i, *reg(md, i));
  md->cpu.sr = 0x2700;
  pl(md, 0xFF01EC, 0x49CC);
  A[3] = 0xFF8408;
  md_port_call(md, 0x119A, 0x4732);   // the Z80 off the bus
  pw(md, 0xFF0108, rw(md, 0xFF0108) | 0x10);
  ctlW(md, rw(md, 0xFF0108));
  incW(md, 0xFF01C6);
  incW(md, A3(md, -0x607C));
  incB(md, A3(md, -0x5FE3));
  pw(md, A3(md, -0x5FE2), var(md, -0x5FE4));
  for(int k = 0; k < 3; k++) pw(md, A3(md, -0x6082 + 2 * k), 0);
  nzb(md, varb(md, -0x5FE4));
  if(!eq(md)) {
    callC(md, md_port_upload, 0x476C);
    pb(md, A3(md, -0x5FE4), 0);
  } else {
    nzb(md, varb(md, -0x6043));
    if(!eq(md)) {
      D[7] = setlo(D[7], 0xFFFF);   // move.w #$240 then dbra down to -1
      nzw(md, 0x240);
      md_port_call(md, 0x12F0, 0x4788);
      wb(md, A3(md, -0x6043), 0);
      md_port_call(md, 0x5218, 0x4790);
      lightsOff(md);
    } else {
      nzw(md, var(md, -0x610E));
      if(!flag(md, FN)) {
        D[4] = setb(D[4], 0);
        nzb(md, varb(md, -0x6044));
        if(!eq(md)) md_port_call(md, 0x52C2, 0x47BC);
        nzb(md, (uint8_t) D[4]);
        if(eq(md)) callC(md, md_port_dashUpload, 0x47C6);
        nzw(md, var(md, -0x5FEE));
        if(eq(md)) {
          nzw(md, var(md, -0x60D6));
          if(eq(md)) lights(md);
        }
      }
    }
  }
  // $4880
  pw(md, 0xFF0108, rw(md, 0xFF0108) & 0xFFEF);
  ctlW(md, rw(md, 0xFF0108));
  md_write16(md, 0xA11100, 0);   // the Z80 back on the bus
  nzw(md, 0);
  A[5] = varl(md, -0x60EA);
  ctlW(md, 0x8A00);
  ctlL(md, 0x80148164);
  ctlL(md, 0x40000010);
  md->cpu.sr = 0x2300;
  nzw(md, var(md, -0x6B6A));
  if(!eq(md)) {
    A[4] = A[5];
    nzb(md, varb(md, -0x5FE2));
    if(eq(md)) {
      nzb(md, varb(md, -0x60D8));
      if(!eq(md)) A[5] = varl(md, -0x60DC);
      nzb(md, varb(md, -0x60D7));
      if(!eq(md)) A[4] = varl(md, -0x60DC);
    }
    A[4] += varl(md, -0x60E4);
    pl(md, 0xFF01E6, A[4]);
  }
  mw(md, 0, var(md, -0x5FFA));
  mw(md, 0, W(0) | var(md, -0x6BCE));
  if(eq(md)) {
    A[4] = 0xFF8622;
    md_port_call(md, 0x70010, 0x48F8);
    A[4] = 0xFF862E;
    md_port_call(md, 0x7001C, 0x4904);
    A[3] = 0xFF8408;
  }
  mw(md, 0, var(md, -0x607C));
  mw(md, 0, W(0) & 1);
  if(eq(md)) {
    cmpw(md, var(md, -0x610E), 1);
    if(!lt(md)) {
      nzb(md, varb(md, -0x6043));
      if(eq(md)) md_port_call(md, 0x665A, 0x4928);
      lightsOff(md);
    }
  }
  mw(md, 0, var(md, -0x6082));
  D[0] = setlo(D[0], addw(md, W(0), var(md, -0x6080)));
  D[0] = setlo(D[0], addw(md, W(0), var(md, -0x607E)));
  cmpw(md, W(0), var(md, -0x6084));
  if(!flag(md, FC)) pw(md, A3(md, -0x6084), W(0));
  nzb(md, varb(md, -0x5FE2));
  if(!eq(md)) {
    pl(md, A3(md, -0x6882), varl(md, -0x6B36));
    pl(md, A3(md, -0x642A), varl(md, -0x66DE));
    pw(md, A3(md, -0x60D8), 0);
  }
  callC(md, md_port_raceLogic, 0x4970);   // the game's logic
  nzw(md, var(md, -0x6B6A));
  if(!eq(md)) {
    nzb(md, varb(md, -0x5FE2));
    if(eq(md)) {
      farEnough(md, -0x6B36, -0x6882, -0x60D8);
      farEnough(md, -0x66DE, -0x642A, -0x60D7);
    }
  }
  pb(md, A3(md, -0x6860), varb(md, -0x685F));
  pb(md, A3(md, -0x6408), varb(md, -0x6407));
  pl(md, 0xFF01EC, 0x4714);
  for(int i = 0; i < 14; i++) *reg(md, i) = rl(md, A[7] + 4u * (uint32_t) i);
  A[7] += 56;
}
