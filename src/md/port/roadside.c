// The Mega Drive Top Gear 2's roadside objects for player 1, translated from its 68000 code
// (see md_port.h).
//
// $977C runs once a race frame. It resets the sprite clipping and the object counters, copies
// the ten track entries ahead of the car into the list at -$7FB0, and then walks three lists
// from the far end toward the car, always taking whichever is farthest next:
// - $A312, the track's roadside objects (a word list at -$627A, four lines a step);
// - $A334, the objects of the list at -$7F90 (eight bytes each: position, side, kind);
// - $A38A, the cars (-$6C42, from $A3EA: the two players in order of distance).
// Each object goes to the screen through $A43C ($B04C), $A4E8 ($AFC2) or $A544 (a car: the
// other player's car's tiles, $AE7A; its rarer cases, $A59C, $A940 and $AB02, in
// carcases.c). A tunnel ahead goes through $9612 and its mouth through $C2E2/$C380
// (structures.c). Then the road's own sprites close the list: the structure $C3E2 and $B7C0
// (structures.c), and the player car's extra sprites (effects.c: the wheels $9AF2, the
// flame $9ED2, the sparks $9C12, the dust $9CF0, the spray $9DEA).
//
// Every register and flag ends as the original leaves them; X too, which the C keeps in
// md->cpu.sr as it goes, as the original's additions, subtractions and shifts leave it.

#include "../md_port.h"
#include "port.h"

#define SR_X 0x10u

static uint32_t sx(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }
static uint16_t lo(uint32_t v) { return (uint16_t) v; }
static uint32_t setlo(uint32_t r, uint16_t v) { return (r & 0xFFFF0000u) | v; }
static uint32_t swap(uint32_t v) { return (v << 16) | (v >> 16); }

static uint32_t A3(Md* md, int32_t off) { return (md->cpu.a[3] + (uint32_t) off) & 0xFFFFFFu; }
static uint16_t rw(Md* md, uint32_t a) { return md_read16(md, a & 0xFFFFFFu); }
static uint32_t rl(Md* md, uint32_t a) { return md_read32(md, a & 0xFFFFFFu); }
static uint8_t rb(Md* md, uint32_t a) { return md_read8(md, a & 0xFFFFFFu); }
static void ww(Md* md, uint32_t a, uint16_t v) { md_write16(md, a & 0xFFFFFFu, v); }
static void wl(Md* md, uint32_t a, uint32_t v) { md_write32(md, a & 0xFFFFFFu, v); }
static uint16_t var(Md* md, int32_t off) { return rw(md, A3(md, off)); }
static uint32_t varl(Md* md, int32_t off) { return rl(md, A3(md, off)); }
static void setVar(Md* md, int32_t off, uint16_t v) { ww(md, A3(md, off), v); }
static void setVarl(Md* md, int32_t off, uint32_t v) { wl(md, A3(md, off), v); }

static void setX(Md* md, bool x) { md->cpu.sr = (uint16_t) ((md->cpu.sr & ~SR_X) | (x ? SR_X : 0)); }
static uint16_t addw(Md* md, uint16_t a, uint16_t b) { setX(md, (uint32_t) a + b > 0xFFFF); return (uint16_t) (a + b); }
static uint16_t subw(Md* md, uint16_t a, uint16_t b) { setX(md, b > a); return (uint16_t) (a - b); }
static uint32_t addl(Md* md, uint32_t a, uint32_t b) { setX(md, (uint64_t) a + b > 0xFFFFFFFFu); return a + b; }
static uint32_t subl(Md* md, uint32_t a, uint32_t b) { setX(md, b > a); return a - b; }
// asl.w Dn,Dm: a count of 0 leaves X alone; past 16 every bit is out.
static uint16_t aslReg(Md* md, uint16_t v, unsigned n) {
  n &= 63;
  if(n == 0) return v;
  setX(md, n <= 16 ? ((v >> (16 - n)) & 1) != 0 : false);
  return n >= 16 ? 0 : (uint16_t) (v << n);
}

// The flags of tst / move: N and Z, V and C clear; X kept.
static void testFlags(Md* md, bool negative, bool zero) {
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x0Fu) | (negative ? 0x08u : 0) | (zero ? 0x04u : 0));
}

// bsr / jsr to a translated routine: the return address on the stack while it runs.
static void callC(Md* md, MdPortFn* fn, uint32_t ret) {
  md->cpu.a[7] -= 4;
  wl(md, md->cpu.a[7], ret);
  fn(md);
  md->cpu.a[7] += 4;
}

// $A896: the car's clipping limits.
void md_port_carLimits(Md* md) {
  uint32_t* d = md->cpu.d;
  setVar(md, -0x60BE, 0x8000);
  setVar(md, -0x60BA, 0x8000);
  setVar(md, -0x6C22, 0x80);
  d[3] = setlo(d[3], var(md, -0x6B6A) != 0 ? 0x5E : 0xC6);
  setVar(md, -0x6C1C, lo(d[3]));
  setVar(md, -0x6BD2, lo(d[3]));
  setVar(md, -0x5FBA, 0);
}

// $A8E8: clear the car's tile buffer ($108 bytes at $FF88C6, or the next one for -$6B90).
void md_port_clearCarTiles(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  a[0] = 0xFF88C6;
  if(var(md, -0x6B90) != 0) {
    md_write8(md, A3(md, -0x60BF), 0xFF);
    a[0] += 0x108;
  } else {
    md_write8(md, A3(md, -0x60C0), 0xFF);
  }
  a[1] = a[0] + 0x108;
  for(int i = 0; i < 8; i++) d[i] = 0x20002;
  while(a[1] != a[0]) { a[1] -= 4; wl(md, a[1], 0x20002); }
  testFlags(md, false, false);                      // move.l #$20002: N Z V C clear
}

// $AF58: a 4 by 4 block of tile words from d6 at a0 (rows d4 apart, each row back by d5).
static void tileBlock(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  uint16_t v = 0;
  for(int row = 0; row < 4; row++) {
    for(int i = 0; i < 4; i++) {
      ww(md, a[0], lo(d[6]));
      v = lo(d[6]);
      d[6] = setlo(d[6], (uint16_t) (v + 1));
      a[0] += sx(lo(d[4]));
    }
    a[0] -= sx(lo(d[5]));
  }
  // The last addq.w #1,d6: every flag.
  uint16_t r = (uint16_t) (v + 1);
  uint16_t f = (r & 0x8000 ? 0x08 : 0) | (r == 0 ? 0x04 : 0) | (v == 0x7FFF ? 0x02 : 0) | (v == 0xFFFF ? 0x11 : 0);
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | f);
}

static void callTiles(Md* md, uint32_t ret) {
  md->cpu.a[7] -= 4;
  wl(md, md->cpu.a[7], ret);
  tileBlock(md);
  md->cpu.a[7] += 4;
}

// $AEA6: the car's sprite: which view (by its side -$6B8E, the table at $57C8), then its
// tiles into the buffer, mirrored for the views that need it.
static void carTiles(Md* md) {
  uint32_t* d = md->cpu.d;
  d[0] = setlo(d[0], addw(md, var(md, -0x6B8E), 0x24));
  setX(md, (lo(d[0]) >> 2) & 1);                   // asr.w #3
  d[0] = setlo(d[0], (uint16_t) ((int16_t) lo(d[0]) >> 3));
  if(lo(d[0]) & 0x8000) d[0] = 0;
  if(!((uint16_t) (lo(d[0]) - 8) & 0x8000)) d[0] = 8;
  md_port_carView(md);
}

// $AEC2: the view d0 (also from $AEC0, the cars' rarer cases).
void md_port_carView(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  a[1] = 0x57C8;
  d[0] = (d[0] & 0xFFFFFF00u) | rb(md, a[1] + sx(lo(d[0])));
  d[0] = setlo(d[0], lo(d[0]) & 0xFF);
  setVar(md, -0x610A, lo(d[0]));
  setX(md, false);                                 // lsl.w #2 of a byte: bit 14 out
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) << 2));
  a[7] -= 2;
  ww(md, a[7], lo(d[0]));
  callC(md, md_port_clearCarTiles, 0xAEDA);
  d[0] = setlo(d[0], rw(md, a[7]));
  a[7] += 2;
  a[1] = 0xFF8E94;
  a[2] = rl(md, a[1] + 4);
  a[2] = rl(md, a[2] + sx(lo(d[0])));
  d[6] = setlo(d[6], rw(md, a[1] + 8));
  a[1] = rl(md, a[1]);
  a[0] += 0xAC;
  d[0] = setlo(d[0], rw(md, a[2]));
  d[1] = swap(rl(md, a[2] + 6));
  a[2] = a[1] + sx(lo(d[0])) + 8;
  a[1] += rl(md, a[2] + 2);
  a[1] += 4;
  d[0] = setlo(d[0], rw(md, a[1]));
  d[6] = setlo(d[6], addw(md, lo(d[6]), lo(d[0])));
  d[6] = setlo(d[6], lo(d[6]) | lo(d[1]) | 0x8000);
  uint16_t side = var(md, -0x6B90) & 3;
  side = (uint16_t) ((side >> 3) | (side << 13));  // ror.w #3
  d[4] = setlo(d[4], side);
  d[6] = setlo(d[6], lo(d[6]) | side);
  d[3] = setlo(d[3], lo(d[6]));
  d[4] = setlo(d[4], 0x18);
  d[1] = swap(d[1]);
  if(lo(d[1]) == 0) {
    // Both halves, the second mirrored.
    d[5] = setlo(d[5], 0x5E);
    callTiles(md, 0xAF2E);
    d[6] = setlo(d[6], lo(d[3]) ^ 0x800);
    a[0] += 6;
    d[5] = setlo(d[5], 0x62);
    tileBlock(md);
  } else if(!(d[6] & 0x800)) {
    d[5] = setlo(d[5], 0x5E);
    callTiles(md, 0xAF4A);
    tileBlock(md);
  } else {
    d[5] = setlo(d[5], 0x62);
    a[0] += 0xE;
    callTiles(md, 0xAF58);
    tileBlock(md);
  }
}

// $A544: a car, from the cars' list.
void md_port_carP1(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  d[0] = setlo(d[0], var(md, -0x6C46));
  d[1] = setlo(d[1], lo(d[0]));
  d[0] = setlo(d[0], (uint16_t) (int16_t) (int8_t) (uint8_t) d[0]);
  setVar(md, -0x6B8E, lo(d[0]));
  setVar(md, -0x6B8E, var(md, -0x6B8E) & 0xFFFC);
  d[2] = setlo(d[2], lo(d[1]));
  d[1] = setlo(d[1], lo(d[1]) & 3);
  setVar(md, -0x6B90, lo(d[1]));
  d[2] = setlo(d[2], lo(d[2]) & 0xFF00);
  setVar(md, -0x6C2E, lo(d[2]));
  d[0] = setlo(d[0], var(md, -0x6BFA));
  setVar(md, -0x6B76, lo(d[0]));
  d[2] = setlo(d[2], var(md, -0x6BF8));
  d[1] = setlo(d[1], var(md, -0x6C02));
  a[0] = varl(md, -0x61E2);
  d[6] = setlo(d[6], addw(md, lo(d[0]), lo(d[0])));
  d[7] = setlo(d[7], rw(md, a[0] + sx(lo(d[6]))));
  if(lo(d[7]) & 0x8000) { testFlags(md, true, false); return; }
  if(var(md, -0x6B90) != 0) { callC(md, md_port_listedP1, 0xA666); return; }
  setVar(md, -0x60CC, 0);
  if(var(md, -0x6C2E) != 0) { md_port_carTurned(md); return; }   // bne.w: a jump
  // $A636
  if(var(md, -0x686C) != 0) { callC(md, md_port_listedP1, 0xA666); return; }
  if(var(md, -0x6B24) == 2) {
    callC(md, md_port_listedP1, 0xA66C);
    md_port_clearCarTiles(md);
    return;
  }
  if(rb(md, A3(md, -0x6047)) == 0x0C) { callC(md, md_port_listedP1, 0xA666); return; }
  d[0] = setlo(d[0], var(md, -0x6866));
  if(lo(d[0]) != 0) { md_port_carSpinP1(md); return; }   // bne.w: a jump
  d[0] = setlo(d[0], var(md, -0x6864));
  if(lo(d[0]) != 0) { md_port_carFlipP1(md); return; }   // bne.w: a jump
  // $AE7A: the other player's car.
  a[1] = varl(md, -0x6D62);
  if(a[1] == 0) { testFlags(md, false, true); return; }
  callC(md, md_port_carLimits, 0xAE8A);
  callC(md, carTiles, 0xAE8E);
}

// $A312: the next roadside object of the track (four lines back), or -$6C00 = $FFFF when done.
static void nextTrackObject(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  for(;;) {
    uint16_t at = subw(md, var(md, -0x6C00), 4);
    setVar(md, -0x6C00, at);
    if(at & 0x8000) { setVar(md, -0x6C00, 0xFFFF); return; }
    a[2] -= 2;
    d[0] = setlo(d[0], rw(md, a[2]));
    setVar(md, -0x6C08, lo(d[0]));
    d[0] = setlo(d[0], lo(d[0]) & 0xFF00);
    if(lo(d[0]) != 0 && lo(d[0]) < 0xFF00) return;
  }
}

// $A334: the next object of the list at a0, or -$6BFE = $FFFF when done.
static void nextListed(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  for(;;) {
    uint16_t left = subw(md, var(md, -0x6BF6), 1);
    setVar(md, -0x6BF6, left);
    if(left & 0x8000) { setVar(md, -0x6BFE, 0xFFFF); return; }
    d[0] = rl(md, a[0]);
    a[0] += 4;
    setVar(md, -0x6C04, rw(md, a[0]));
    a[0] += 2;
    setVar(md, -0x6C44, rw(md, a[0]));
    a[0] += 2;
    d[0] = subl(md, d[0], varl(md, -0x6B84));
    setVarl(md, -0x6B84, addl(md, varl(md, -0x6B84), d[0]));
    d[0] = addl(md, d[0], varl(md, -0x6B80));
    if(d[0] & 0x80000000u) {
      d[0] = swap(d[0]);
      d[0] = setlo(d[0], addw(md, lo(d[0]), var(md, -0x6D54)));
      d[0] = swap(d[0]);
    }
    setVarl(md, -0x6B80, d[0]);
    if(d[0] >= 0x80000u) {
      if(var(md, -0x6C24) != 0) { setVar(md, -0x6BFE, 0xFFFF); return; }
      continue;
    }
    setX(md, (d[0] >> 28) & 1);                    // asl.l #4
    d[0] <<= 4;
    setVar(md, -0x6BFC, lo(d[0]));
    d[0] = swap(d[0]);
    setVar(md, -0x6BFE, lo(d[0]));
    setVar(md, -0x6C24, 1);
    return;
  }
}

// $A38A: the next car of the list at a1, or -$6BFA = $FFFF when done.
static void nextCar(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  for(;;) {
    uint16_t left = subw(md, var(md, -0x6BF4), 1);
    setVar(md, -0x6BF4, left);
    if(left & 0x8000) { setVar(md, -0x6BFA, 0xFFFF); return; }
    d[0] = rl(md, a[1]);
    a[1] += 4;
    setVar(md, -0x6C02, rw(md, a[1]));
    a[1] += 2;
    setVar(md, -0x6C46, rw(md, a[1]));
    a[1] += 2;
    if(d[0] == 0xFFFFFFFFu || d[0] >= 0x80000u) continue;
    setX(md, (d[0] >> 28) & 1);                    // asl.l #4
    d[0] <<= 4;
    setVar(md, -0x6BF8, lo(d[0]));
    d[0] = swap(d[0]);
    setVar(md, -0x6BFA, lo(d[0]));
    return;
  }
}

// $A3C0: a car's track position d0 relative to a1 (the segment wrapped into the track's
// length -$6D54), or -1 for a car not on the track.
static void relative(Md* md) {
  uint32_t* d = md->cpu.d;
  d[0] = swap(d[0]);
  if(lo(d[0]) == 0) { d[0] = 0xFFFFFFFFu; return; }
  d[0] = swap(d[0]);
  d[0] = subl(md, d[0], md->cpu.a[1]);
  d[0] = swap(d[0]);
  uint16_t len = var(md, -0x6D54);
  if(lo(d[0]) & 0x8000) {
    do d[0] = setlo(d[0], addw(md, lo(d[0]), len)); while(lo(d[0]) & 0x8000);
  } else {
    do d[0] = setlo(d[0], subw(md, lo(d[0]), len)); while(!(lo(d[0]) & 0x8000));
    d[0] = setlo(d[0], addw(md, lo(d[0]), len));
  }
  d[0] = swap(d[0]);
}

// $A3EA: the two cars, the farther first, at -$6C42.
static void carsInOrder(Md* md) {
  uint32_t* d = md->cpu.d;
  d[0] = varl(md, -0x6672);
  md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], 0xA3F0); relative(md); md->cpu.a[7] += 4;
  d[2] = d[0];
  d[0] = varl(md, -0x6ACA);
  md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], 0xA3F8); relative(md); md->cpu.a[7] += 4;
  d[1] = varl(md, -0x6AC6);
  d[3] = varl(md, -0x666E);
  if(d[2] >= d[0]) {
    uint32_t t = d[0]; d[0] = d[2]; d[2] = t;
    t = d[1]; d[1] = d[3]; d[3] = t;
  }
  md->cpu.a[1] = A3(md, -0x6C42);
  for(int i = 0; i < 4; i++) wl(md, md->cpu.a[1] + 4 * (uint32_t) i, d[i]);
}

// $A43C: a roadside object of the track, through $B04C.
static void trackObject(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  d[4] = setlo(d[4], 0);
  d[5] = setlo(d[5], 5);
  d[7] = setlo(d[7], 4);
  d[1] = setlo(d[1], var(md, -0x6C08));
  d[2] = setlo(d[2], lo(d[1]) & 0xFF00);
  setX(md, false);                                 // lsr.w #8 of $xx00: bit 7 out
  d[2] = setlo(d[2], lo(d[2]) >> 8);
  setVar(md, -0x6B8C, lo(d[2]));
  if(lo(d[2]) == 0x81 || lo(d[2]) == 0x86) {
    // $A41C: the object's own entry in the table at -$5CD2.
    d[7] = setlo(d[7], lo(d[1]) & 0xFF);
    a[0] = A3(md, -0x5CD2);
    setX(md, false);                               // lsl.w #4 of a byte: bit 12 out
    d[7] = setlo(d[7], (uint16_t) (lo(d[7]) << 4));
    a[0] += sx(lo(d[7]));
    d[1] = (d[1] & 0xFFFFFF00u) | rb(md, a[0]);
    d[4] = setlo(d[4], rw(md, a[0] + 2));
    d[5] = setlo(d[5], 2);
    d[7] = setlo(d[7], 5);
  }
  setVar(md, -0x5FDE, lo(d[5]));
  setVar(md, -0x6C06, lo(d[1]));
  d[1] = setlo(d[1], (uint16_t) (int16_t) (int8_t) (uint8_t) d[1]);
  d[1] = setlo(d[1], aslReg(md, lo(d[1]), lo(d[7])));
  // A moving object's place has a fraction the game leaves out: steps of 32 otherwise.
  if(md_port_view.smooth && lo(d[7]) == 5) d[1] = setlo(d[1], (uint16_t) ((int16_t) rw(md, a[0]) >> 3));
  d[0] = setlo(d[0], var(md, -0x6C00));
  a[0] = varl(md, -0x61E6);
  d[6] = setlo(d[6], addw(md, lo(d[0]), lo(d[0])));
  d[7] = setlo(d[7], rw(md, a[0] + sx(lo(d[6]))));
  if(lo(d[7]) & 0x8000) return;
  d[2] = setlo(d[2], var(md, -0x6B8A));
  callC(md, md_port_sceneryP1, 0xA490);
}

// $A4E8: an object of the list, through $AFC2.
static void listedObject(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  d[0] = setlo(d[0], var(md, -0x6BFE));
  setVar(md, -0x6B76, lo(d[0]));
  d[2] = setlo(d[2], var(md, -0x6BFC));
  d[1] = setlo(d[1], var(md, -0x6C04));
  a[0] = varl(md, -0x61E2);
  d[6] = setlo(d[6], addw(md, lo(d[0]), lo(d[0])));
  d[7] = setlo(d[7], rw(md, a[0] + sx(lo(d[6]))));
  if(lo(d[7]) & 0x8000) return;
  setVar(md, -0x6B90, var(md, -0x6C44));
  setVar(md, -0x6C2E, 0);
  callC(md, md_port_listedP1, 0xA514);
}

static void pushA0A2(Md* md) {
  for(int i = 2; i >= 0; i--) { md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], md->cpu.a[i]); }
}
static void popA0A2(Md* md) {
  for(int i = 0; i < 3; i++) { md->cpu.a[i] = rl(md, md->cpu.a[7]); md->cpu.a[7] += 4; }
}

// cmp.w -$601C/-$601A,dN; bgt: the clipping marks the original sets when an object is
// nearer than the last one drawn.
static bool gt(uint16_t dn, uint16_t m) { return (int16_t) dn > (int16_t) m; }

void md_port_roadsideP1(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  setVar(md, -0x60E6, 0xFFFF);
  setVar(md, -0x6026, 0);
  setVar(md, -0x6028, 0x130);
  setVar(md, -0x6026, 0);
  d[0] = setlo(d[0], var(md, -0x6C4C));
  setX(md, (lo(d[0]) >> 13) & 1);                  // lsl.w #3
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) << 3));
  setVar(md, -0x6024, lo(d[0]));
  md_write8(md, A3(md, -0x6120), 0);
  if(rb(md, A3(md, -0x5FF0)) != 0) setVar(md, -0x686C, 3);
  setVar(md, -0x6A46, 0);
  setVar(md, -0x5FBA, 0);
  setVar(md, -0x5FB6, 0x88);
  setVar(md, -0x6BD2, var(md, -0x6C4C));
  setVar(md, -0x6C24, 0);
  setVarl(md, -0x6B84, varl(md, -0x6AC2));
  setVarl(md, -0x6B88, varl(md, -0x6AC2));
  // The list's first object, relative to the car.
  a[0] = A3(md, -0x7F90);
  d[1] = rl(md, a[0]);
  setVarl(md, -0x6B84, d[1]);
  d[1] = subl(md, d[1], varl(md, -0x6AC2));
  d[0] = setlo(d[0], lo(d[1]));
  d[1] = swap(d[1]);
  do d[1] = setlo(d[1], addw(md, lo(d[1]), var(md, -0x6D54))); while(lo(d[1]) & 0x8000);
  a[0] = A3(md, -0x54BE);
  d[1] = (d[1] & 0xFFFFFF00u) | rb(md, a[0] + sx(lo(d[1])));
  d[1] = setlo(d[1], lo(d[1]) & 0xFF);
  d[1] = swap(d[1]);
  d[1] = setlo(d[1], lo(d[0]));
  setVarl(md, -0x6B80, d[1]);
  // The ten track entries ahead, into -$7FB0.
  a[4] = A3(md, -0x7DB4);
  d[7] = setlo(d[7], var(md, -0x6AA2));
  a[0] = A3(md, -0x7FB0);
  d[1] = varl(md, -0x6AC2);
  d[0] = setlo(d[0], lo(d[1]));
  d[1] = swap(d[1]);
  a[1] = A3(md, -0x54BE);
  d[1] = (d[1] & 0xFFFFFF00u) | rb(md, a[1] + sx(lo(d[1])));
  d[1] = setlo(d[1], lo(d[1]) & 0xFF);
  setX(md, false);                                 // asl.w #4 of a byte: bit 12 out
  d[1] = setlo(d[1], (uint16_t) (lo(d[1]) << 4));
  a[1] = A3(md, -0x1FE6) + sx(lo(d[1])) + 0x88;
  d[6] = setlo(d[6], 9);
  d[3] = setlo(d[3], 0xA);
  setVar(md, -0x601C, 0x8000);
  setVar(md, -0x601A, 0x8000);
  if(rb(md, A3(md, -0x604A)) & 4) {
    callC(md, md_port_tunnel, 0x984A);
  } else {
    do {
      a[0] -= 2; ww(md, a[0], 0);
      a[1] -= 2; a[0] -= 2; ww(md, a[0], rw(md, a[1]));
      a[1] -= 4; a[0] -= 4; wl(md, a[0], rl(md, a[1]));
      a[1] -= sx(lo(d[3]));
      d[6] = setlo(d[6], (uint16_t) (lo(d[6]) - 1));
    } while(lo(d[6]) != 0xFFFF);
  }
  // $985A: where the track's object list starts, by the car's place in its segment.
  d[1] = varl(md, -0x6AC2) & 0xFFFF0000u;
  d[1] = addl(md, d[1], 0x90000u);
  d[1] = subl(md, d[1], varl(md, -0x6AC2));
  setX(md, (d[1] >> 28) & 1);                      // asl.l #4
  d[1] <<= 4;
  setVar(md, -0x6B8A, lo(d[1]));
  d[1] = swap(d[1]);
  a[2] = A3(md, -0x7FB0);
  d[0] = setlo(d[0], (uint16_t) ((lo(d[1]) & 3) | 0x7C));
  setVar(md, -0x6C00, lo(d[0]));
  d[1] = setlo(d[1], subw(md, lo(d[1]), lo(d[0])));
  setX(md, lo(d[1]) & 1);                          // lsr.w #1
  d[1] = setlo(d[1], (uint16_t) (lo(d[1]) >> 1));
  a[2] -= sx(lo(d[1]));
  setVarl(md, -0x627A, a[2]);
  setVarl(md, -0x627A, subl(md, varl(md, -0x627A), 0x40));
  d[0] = setlo(d[0], addw(md, var(md, -0x628A), 1));
  setVar(md, -0x6BF6, lo(d[0]));
  setVar(md, -0x6BF4, 2);
  a[0] = A3(md, -0x7F90);
  md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], 0x98AE); nextTrackObject(md); md->cpu.a[7] += 4;
  md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], 0x98B2); nextListed(md); md->cpu.a[7] += 4;
  a[1] = varl(md, -0x6AC2);
  md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], 0x98BA); carsInOrder(md); md->cpu.a[7] += 4;
  a[1] = A3(md, -0x6C42);
  md->cpu.a[7] -= 4; wl(md, md->cpu.a[7], 0x98C2); nextCar(md); md->cpu.a[7] += 4;
  setVar(md, -0x6C4A, 0xFFE0);

  // $98C8: the farthest of the three next.
  for(;;) {
    d[0] = setlo(d[0], var(md, -0x6C00));
    d[1] = setlo(d[1], var(md, -0x6BFE));
    d[2] = setlo(d[2], var(md, -0x6BFA));
    d[6] = setlo(d[6], lo(d[0]) & lo(d[1]) & lo(d[2]));
    d[6] = setlo(d[6], addw(md, lo(d[6]), 1));
    if(lo(d[6]) == 0) break;
    int which;                                     // 0 track, 1 list, 2 car
    if(!((uint16_t) (lo(d[1]) - lo(d[0])) & 0x8000))
      which = ((uint16_t) (lo(d[1]) - lo(d[2])) & 0x8000) ? 2 : 1;
    else
      which = ((uint16_t) (lo(d[0]) - lo(d[2])) & 0x8000) ? 2 : 0;
    static const uint32_t clipRet[3][2] = {{0x98FC, 0x9906}, {0x9922, 0x992C}, {0x9948, 0x9952}};
    uint16_t at = lo(d[which]);
    if(!gt(at, var(md, -0x601C))) callC(md, md_port_mouthP1, clipRet[which][0]);
    if(!gt(at, var(md, -0x601A))) callC(md, md_port_mouthFarP1, clipRet[which][1]);
    pushA0A2(md);
    if(which == 0) callC(md, trackObject, 0x990E);
    else if(which == 1) callC(md, listedObject, 0x9934);
    else callC(md, md_port_carP1, 0x995A);
    popA0A2(md);
    md->cpu.a[7] -= 4;
    if(which == 0) { wl(md, md->cpu.a[7], 0x9916); nextTrackObject(md); }
    else if(which == 1) { wl(md, md->cpu.a[7], 0x993C); nextListed(md); }
    else { wl(md, md->cpu.a[7], 0x9962); nextCar(md); }
    md->cpu.a[7] += 4;
  }

  // $9966: the road's own sprites.
  callC(md, md_port_notedStructure, 0x996A);
  if(!(var(md, -0x60E6) & 0x8000)) callC(md, md_port_lowest, 0x9974);
  setVar(md, -0x60FC, var(md, -0x5FBA));
  if(var(md, -0x6B90) == 0 && var(md, -0x6B24) == 0 && (var(md, -0x6864) | var(md, -0x6866)) == 0) {
    d[0] = setlo(d[0], var(md, -0x6864) | var(md, -0x6866));
    bool done = false;                              // a sign was drawn: on to $9AB0
    bool last = true;                               // $9A6A next
    a[0] = A3(md, -0x6062);
    ww(md, a[0], 0);
    if(rb(md, A3(md, -0x6858)) != 0) {
      d[0] = setlo(d[0], var(md, -0x610A));
      if(var(md, -0x6C2E) != 0) d[0] = setlo(d[0], 2);
      if(lo(d[0]) >= 5) done = true;
      else {
        d[7] = setlo(d[7], 0x818F);
        a[4] = A3(md, -0x6B3E);
        callC(md, md_port_flame, 0x99C4);
        if(lo(d[0]) != 0) done = true;
      }
    } else {
      // $99CE
      a[0] = A3(md, -0x6062);
      ww(md, a[0], 0);
      bool skipTo9A00 = true;
      if(rb(md, A3(md, -0x6A9B)) != 0) {
        d[0] = setlo(d[0], var(md, -0x610A));
        if(var(md, -0x6C2E) == 0) {
          skipTo9A00 = false;
          if(lo(d[0]) >= 5) done = true;
          else {
            d[7] = setlo(d[7], 0x818F);
            a[4] = A3(md, -0x6B3E);
            callC(md, md_port_sparks, 0x99F8);
            if(lo(d[0]) != 0) done = true;
          }
        }
      }
      if(!done && skipTo9A00) {
        // $9A00
        a[0] = A3(md, -0x6062);
        ww(md, a[0], 0);
        bool try9cf0 = var(md, -0x6A80) != 0;
        if(!try9cf0) {
          d[0] = setlo(d[0], var(md, -0x6852) & 0xFF);
          try9cf0 = lo(d[0]) != 0;
        }
        if(try9cf0) {
          d[0] = setlo(d[0], var(md, -0x610A));
          if(var(md, -0x6C2E) == 0) {
            if(lo(d[0]) >= 5) done = true;
            else {
              d[7] = setlo(d[7], 0x818F);
              a[4] = A3(md, -0x6B3E);
              callC(md, md_port_dust, 0x9A34);
              if(lo(d[0]) != 0) done = true;
            }
          }
        }
        if(!done) {
          // $9A3A
          a[0] = A3(md, -0x6062);
          ww(md, a[0], 0);
          if(var(md, -0x6850) != 0) {
            d[0] = setlo(d[0], var(md, -0x610A));
            if(var(md, -0x6C2E) == 0) {
              if(lo(d[0]) >= 5) done = true;
              else {
                d[7] = setlo(d[7], 0x818F);
                a[4] = A3(md, -0x6B3E);
                callC(md, md_port_spray, 0x9A64);
                if(lo(d[0]) != 0) done = true;
              }
            }
          }
        }
      }
    }
    if(!done && last) {
      // $9A6A
      a[0] = A3(md, -0x6062);
      ww(md, a[0], 0);
      d[0] = setlo(d[0], var(md, -0x610A));
      if(var(md, -0x6C2E) != 0) d[0] = setlo(d[0], 2);
      if(lo(d[0]) < 5) {
        d[7] = setlo(d[7], 4);
        if(var(md, -0x6B6A) != 0) d[7] = setlo(d[7], subw(md, lo(d[7]), 1));
        d[6] = setlo(d[6], 0);
        if(var(md, -0x6B30) != 0) d[6] = setlo(d[6], var(md, -0x6AC8));
        unsigned n = lo(d[7]) & 63;
        uint16_t v = lo(d[6]);
        for(unsigned i = 0; i < n; i++) v = (uint16_t) ((v << 1) | (v >> 15));   // rol.w: X kept
        d[6] = setlo(d[6], v & 3);
        d[7] = setlo(d[7], 0x818F);
        a[4] = A3(md, -0x6B3E);
        callC(md, md_port_wheels, 0x9AB0);
      }
    }
  } else if(var(md, -0x6B90) == 0 && var(md, -0x6B24) == 0) {
    d[0] = setlo(d[0], var(md, -0x6864) | var(md, -0x6866));
  }
  // $9AB0
  uint8_t clipped = rb(md, A3(md, -0x6120));
  testFlags(md, (clipped & 0x80) != 0, clipped == 0);
  if(clipped == 0) return;
  a[2] = varl(md, -0x60F2);
  d[3] = setlo(d[3], var(md, -0x6130));
  setX(md, (lo(d[3]) >> 13) & 1);                  // asl.w #3
  d[3] = setlo(d[3], (uint16_t) (lo(d[3]) << 3));
  a[2] += sx(lo(d[3]));
  static const uint16_t closing[8] = {0, 0x100, 0x300, 0x68, 1, 0x105, 0x300, 0x68};
  for(int i = 0; i < 8; i++) { a[2] -= 2; ww(md, a[2], closing[i]); }
  // subq.w #2,-$6130(a3): every flag.
  uint16_t n = var(md, -0x6130), r = (uint16_t) (n - 2);
  setVar(md, -0x6130, r);
  uint16_t f = (r & 0x8000 ? 0x08 : 0) | (r == 0 ? 0x04 : 0) | (((n & ~r) & 0x8000) ? 0x02 : 0) | (n < 2 ? 0x11 : 0);
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | f);
}
