// The Mega Drive Top Gear 2's messages to a player during a race, translated from its 68000
// code (see md_port.h).
//
// $102DC puts message d0 up for the player whose car block is a4 (none in the demo):
// - d0 positive: a message from the race (the countdown, a pickup, a crash, a placing...).
//   Its priority (0 for message 1, 1 for 2 to 4, 2 from 5 on) must beat the one showing
//   (+$2A2 the message, +$2A4 its priority); the one showing moves to +$29F / +$2A0, the new
//   one gets its time (+$2A6, from the cartridge's table at $102A6), d1 (+$2B9) and +$D3
//   (+$2B8). Its art: the VRAM place (+$2A8: $3520 for player 1, $3760 for player 2, there
//   message 2 is the next one along) as a VDP write command (+$2B4), the source in the
//   message bank at $FF9F3C ($10458) as the DMA's source registers (+$2AE, +$2B2) and
//   +$2AA; message 2 also gets 64 bytes of the car's own picture (from the cartridge at
//   $A1352, by the car of -$5FEC less +$CA). +$2A3 = $12 starts it. d0 = 0 if a message
//   with a higher priority was showing.
// - d0 negative: the message is taken down (priority 3, $1E frames); +$29E cleared unless
//   the one before was still showing.
//
// Every register, flag and byte ends as the original leaves it.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])
#define B(r) ((uint8_t) D[r])
#define C4(o) (A[4] + (uint32_t) (o))

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }
static void tw(Md* md, uint32_t a) { nzw(md, rw(md, a)); }
static void addr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) adds(md, W(r), v, 2)); }
static void subr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) subs(md, W(r), v, 2)); }
static void shw(Md* md, int r, int type, bool left, int n) { D[r] = setlo(D[r], (uint16_t) shifts(md, W(r), 2, type, left, n)); }
static void shl_(Md* md, int r, bool left, int n) { D[r] = shifts(md, D[r], 4, 1, left, n); }
static void swp(Md* md, int r) { D[r] = (D[r] << 16) | (D[r] >> 16); nzl(md, D[r]); }

// The message showing moves to +$29F / +$2A0, and the new one d0 takes its place.
static void replace(Md* md) {
  pb(md, C4(0x29F), rb(md, C4(0x2A2)));
  pw(md, C4(0x2A0), rw(md, C4(0x2A6)));
  pb(md, C4(0x2A3), 0);
  pb(md, C4(0x2A2), B(0));
}

void md_port_noticeArt(Md* md) {   // $10458: d0 the message; a1 its art, a2 its entry, d0 its size
  A[0] = 0xFF9F3C;
  A[1] = A[0] + rl(md, A[0] + 4);
  addr_(md, 0, W(0));
  mw(md, 1, W(0));
  addr_(md, 0, W(0));
  addr_(md, 0, W(1));
  addr_(md, 0, 8);
  A[2] = A[0] + rl(md, A[0] + sx(W(0)) + 2);
  mw(md, 0, rw(md, A[0] + sx(W(0))));
}

void md_port_notice(Md* md) {   // $102DC
  tw(md, A3(md, -0x6BCE));
  if(!eq(md)) return;
  nzw(md, W(0));
  if(eq(md)) return;
  if(mi(md)) {
    // Take it down.
    tw(md, C4(0x2A2));
    if(!eq(md)) {
      cmps(md, rw(md, C4(0x2A4)), 3, 2);
      if(lt(md)) return;
    }
    replace(md);
    pw(md, C4(0x2A4), 3);
    pw(md, C4(0x2A6), 0x1E);
    nzb(md, rb(md, C4(0x29F)));
    if(mi(md)) {
      tw(md, C4(0x2A0));
      if(!eq(md)) return;
    }
    wb(md, C4(0x29E), 0);
    return;
  }
  mw(md, 3, W(1));
  mw(md, 2, W(0));
  subr_(md, 2, 1);
  addr_(md, 2, W(2));
  mw(md, 2, rw(md, 0x102A6 + sx(W(2))));
  mw(md, 1, 0);
  cmps(md, W(0), 1, 2);
  if(!eq(md)) {
    mw(md, 1, 2);
    cmps(md, W(0), 5, 2);
    if(lt(md)) mw(md, 1, 1);
  }
  tw(md, C4(0x2A2));
  if(!eq(md)) {
    cmps(md, W(1), rw(md, C4(0x2A4)), 2);
    if(ge(md)) { mw(md, 0, 0); return; }
  }
  replace(md);
  pw(md, C4(0x2A4), W(1));
  pw(md, C4(0x2A6), W(2));
  pb(md, C4(0x2B9), B(3));
  pb(md, C4(0x2B8), rb(md, C4(0xD3)));
  // Where its art goes.
  mw(md, 2, 0);
  mw(md, 1, 0x3520);
  mw(md, 5, 0x1A9);
  cmps(md, A[4], 0xFF18CA, 4);
  if(!eq(md)) {
    mw(md, 1, 0x3760);
    mw(md, 5, 0x1BB);
    cmps(md, W(0), 2, 2);
    if(eq(md)) addr_(md, 2, 1);
  }
  pw(md, C4(0x2A8), W(1));
  A[7] -= 2;
  ww(md, A[7], W(1));
  mw(md, 1, W(1) & 0x3FFF);
  btst(md, D[1], 14);
  D[1] |= 1u << 14;
  swp(md, 1);
  mw(md, 1, rw(md, A[7]));
  A[7] += 2;
  shw(md, 1, 1, false, 8);
  shw(md, 1, 1, false, 6);
  mw(md, 1, W(1) | 0x80);
  pl(md, C4(0x2B4), D[1]);
  // Its source, as the DMA's registers.
  A[7] -= 2;
  ww(md, A[7], W(0));
  subr_(md, 0, 1);
  addr_(md, 0, W(2));
  A[7] -= 4;
  wl(md, A[7], 0x10390);
  md_port_noticeArt(md);
  A[7] += 4;
  mw(md, 0, rw(md, A[2] + 4));
  mw(md, 0, W(0) & 0x3FF);
  shw(md, 0, 1, true, 5);
  A[1] += sx(W(0));
  A[0] = A[1];
  pl(md, C4(0x2AA), A[1]);
  D[1] = A[1];
  nzl(md, D[1]);
  shl_(md, 1, false, 1);
  mw(md, 0, 0x9500);
  mb(md, 0, B(1));
  swp(md, 0);
  shl_(md, 1, false, 8);
  mw(md, 0, 0x9600);
  mb(md, 0, B(1));
  shl_(md, 1, false, 8);
  mw(md, 1, W(1) & 0x7F);
  mw(md, 1, W(1) | 0x9700);
  pl(md, C4(0x2AE), D[0]);
  pw(md, C4(0x2B2), W(1));
  mw(md, 0, rw(md, A[7]));
  A[7] += 2;
  cmps(md, W(0), 2, 2);
  if(eq(md)) {
    // The car's own picture.
    mw(md, 1, 0);
    A[1] = rl(md, A3(md, -0x5FEC));
    mb(md, 1, rb(md, A[1] + 7));
    subr_(md, 1, rw(md, C4(0xCA)));
    shw(md, 1, 1, true, 6);
    A[2] = 0xA1352 + sx(W(1));
    for(int k = 0; k < 16; k++) {
      pl(md, A[0], rl(md, A[2]));
      A[0] += 4;
      A[2] += 4;
    }
  }
  pb(md, C4(0x2A3), 0x12);
}
