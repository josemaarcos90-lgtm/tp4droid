// The Mega Drive Top Gear 2's pad reading, translated from its 68000 code (see md_port.h).
//
// $D7A6 reads player 1's pad ($A10003; in a two-player race, player 2's at $A10005 too) with
// the Z80 off the bus and the interrupts masked: the two halves of the TH cycle, joined into
// one byte of buttons (up, down, left, right, B, C, A, START, active high, with up+down and
// left+right cancelled out) at +$F4. The car's setup (+$E4..+$F0, a bit number for each
// button) turns them into its controls: +$30 now, +$32 last frame, +$2DF a copy, +$2C held and
// +$2E newly pressed.
//
// Every register, flag and byte ends as the original leaves it.

#include "flags.h"
#include "port.h"

MdPortPad* md_port_pad;

enum { kCar1 = 0xFF18CA, kCar2 = 0xFF1D22 };   // the players' cars

// Of the two pads, the one of the player whose car it is. NULL for another car.
static const MdPortPad* padOf(const MdPortPad* pads, uint32_t car) {
  car &= 0xFFFFFF;
  return pads == NULL ? NULL : car == kCar1 ? pads : car == kCar2 ? pads + 1 : NULL;
}

uint8_t md_port_padActions(MdPortPad* pads, uint32_t car, uint8_t actions) {
  MdPortPad* pad = (MdPortPad*) padOf(pads, car);
  if(pad == NULL) return actions;
  if((actions & 8) && pad->gas > 0) {
    pad->gasPulse += pad->gas;
    if(pad->gasPulse >= 64) pad->gasPulse -= 64;
    else actions &= (uint8_t) ~8;
  }
  if((actions & 4) && pad->brake > 0) {
    pad->brakePulse += pad->brake;
    if(pad->brakePulse >= 64) pad->brakePulse -= 64;
    else actions &= (uint8_t) ~4;
  }
  return actions;
}

int16_t md_port_padTurn(const MdPortPad* pads, uint32_t car, uint8_t actions, int16_t turn) {
  const MdPortPad* pad = padOf(pads, car);
  if(pad == NULL || pad->steer <= 0) return turn;
  int most = (32 * pad->steer * pad->steer + 65024) / 65025;
  if((actions & 2) && turn > most) return (int16_t) most;
  if((actions & 1) && turn < -most) return (int16_t) -most;
  return turn;
}

#define D md->cpu.d
#define A md->cpu.a
#define B(r) ((uint8_t) D[r])

static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }

// One pad: a0 its data port, a4 its car.
static void pad(Md* md, uint32_t port, int32_t car) {
  A[0] = port;
  A[4] = A3(md, car);
  D[0] = 0;
  setNZVC(md, FZ);
  A[7] -= 2;
  ww(md, A[7], md->cpu.sr);
  md->cpu.sr |= 0x700;
  md_write16(md, 0xA11100, 0x100);
  md_write8(md, A[0], 0);
  D[0] = setb(D[0], rb(md, A[0]));
  md_write8(md, A[0], 0x40);
  D[1] = setb(D[1], rb(md, A[0]));
  md_write16(md, 0xA11100, 0);
  md->cpu.sr = rw(md, A[7]);
  A[7] += 2;
  // asl.b #2: X and C the last bit out, V if the sign changed on the way.
  uint8_t v = B(0), r = (uint8_t) (v << 2), top = v & 0xE0;
  setAll(md, (v & 0x40 ? FX | FC : 0) | (r & 0x80 ? FN : 0) | (r == 0 ? FZ : 0) |
    (top != 0 && top != 0xE0 ? FV : 0));
  D[0] = setb(D[0], r);
  mb(md, 0, B(0) & 0xC0);
  mb(md, 1, B(1) & 0x3F);
  mb(md, 0, B(0) | B(1));
  mb(md, 0, (uint8_t) ~B(0));
  mb(md, 1, B(0));
  mb(md, 1, (uint8_t) ~B(1));
  mb(md, 1, B(1) & 0xA);
  v = B(1);
  D[1] = setb(D[1], (uint8_t) (v >> 1));
  setAll(md, (v & 1 ? FX | FC : 0) | (v >> 1 == 0 ? FZ : 0));
  mb(md, 1, B(1) & B(0));
  mb(md, 0, B(0) & 0xFA);
  mb(md, 0, B(0) | B(1));
  pb(md, A[4] + 0xF4, B(0));
  mb(md, 3, 0);
  static const uint8_t order[7] = {0, 1, 2, 3, 4, 6, 5};
  for(int k = 0; k < 7; k++) {
    D[1] = setlo(D[1], rw(md, A[4] + 0xE4 + 2u * (uint32_t) k));
    nzw(md, lo(D[1]));
    btst(md, D[0], order[k]);
    if(!eq(md)) {
      btst(md, D[3], (int) (D[1] & 31));
      D[3] |= 1u << (D[1] & 31);
    }
  }
  btst(md, D[0], 7);
  if(!eq(md)) {
    btst(md, D[3], 7);
    D[3] |= 0x80;
  }
  mb(md, 0, B(3));
  pb(md, A[4] + 0x32, rb(md, A[4] + 0x30));
  pb(md, A[4] + 0x30, md_port_padActions(md_port_pad, A[4], B(0)));
  pb(md, A[4] + 0x2DF, B(0));
  mb(md, 0, rb(md, A[4] + 0x2C));
  mb(md, 1, rb(md, A[4] + 0x30));
  mb(md, 2, B(0));
  mb(md, 2, B(2) ^ B(1));
  mb(md, 2, B(2) & B(1));
  pb(md, A[4] + 0x2C, B(1));
  pb(md, A[4] + 0x2E, B(2));
}

void md_port_pads(Md* md) {
  pad(md, 0xA10003, -0x6B3E);
  nzw(md, var16(md, -0x6B6A));
  if(eq(md)) return;
  pad(md, 0xA10005, -0x66E6);
}
