// The Mega Drive Top Gear 2's placing of an object beside the road, translated from its 68000
// code (see md_port.h).
//
// $B04C (player 1; $B1B2 is player 2's): a roadside object of the track (its type at -$6B8C,
// its shape list from the table at -$58D2), and $AFC2 / $B008: one from the list at -$6D62
// (by the low bits of -$6B90). Both end in $B314, which works out where on the screen the
// object goes:
// - from its segment d0 and fraction d2, the line it stands on and the line's width, through
//   the road's line table (-$71B4, 12 bytes a segment) and the scale table at -$61EA;
// - its sideways place d1 against the car's (-$6C16), scaled by the width and kept in range;
// - the lowest line it may cover (-$6BD2), and for most objects which of its shapes to draw
//   (the byte table at $57C8, by type, the slope and the car's lane);
// then hands the shapes to the object loop ($B5D8, md_race.c) and the sprite adder.
// Of the special types ($B65E's list) the structures over the road ($F8 $C404, $F9 $C3C4)
// and the closing of the sprite list ($B7C0, $B7CE) run in C (structures.c); signs, finish
// lines and the others run as the original.
//
// Every register and flag ends as the original leaves them.

#include "../md_port.h"
#include "../md_race.h"
#include "port.h"

#define SR_X 0x10u
#define SR_N 0x08u
#define SR_Z 0x04u
#define SR_V 0x02u
#define SR_C 0x01u

static uint32_t sx(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }
static uint16_t lo(uint32_t v) { return (uint16_t) v; }
static uint32_t setlo(uint32_t r, uint16_t v) { return (r & 0xFFFF0000u) | v; }

typedef struct Ctx {
  Md* md;
  uint32_t* d;
  uint32_t* a;
  uint32_t a3;
  bool x;      // the X flag as the original's last addition, subtraction or shift left it
} Ctx;

// Word arithmetic that sets X as the 68000 does.
static uint16_t addw(Ctx* c, uint16_t a, uint16_t b) { c->x = (uint32_t) a + b > 0xFFFF; return (uint16_t) (a + b); }
static uint16_t subw(Ctx* c, uint16_t a, uint16_t b) { c->x = b > a; return (uint16_t) (a - b); }
static uint16_t negw(Ctx* c, uint16_t a) { c->x = a != 0; return (uint16_t) -a; }
static uint16_t lsrn(Ctx* c, uint16_t v, unsigned n) { c->x = (v >> (n - 1)) & 1; return (uint16_t) (v >> n); }
static uint16_t asln(Ctx* c, uint16_t v, unsigned n) { c->x = (v >> (16 - n)) & 1; return (uint16_t) (v << n); }
static uint16_t asrn(Ctx* c, uint16_t v, unsigned n) { c->x = (v >> (n - 1)) & 1; return (uint16_t) ((int16_t) v >> n); }
// asr.w Dn,Dm: a count of 0 leaves X alone.
static uint16_t asrReg(Ctx* c, uint16_t v, unsigned n) {
  n &= 63;
  if(n == 0) return v;
  if(n >= 16) { c->x = (v & 0x8000) != 0; return (v & 0x8000) ? 0xFFFF : 0; }
  return asrn(c, v, n);
}
static uint32_t addl(Ctx* c, uint32_t v) { c->x = (v >> 31) != 0; return v + v; }
static void putX(Ctx* c) { c->md->cpu.sr = (uint16_t) ((c->md->cpu.sr & ~0x10u) | (c->x ? 0x10u : 0)); }

static uint32_t A3(Ctx* c, int32_t off) { return (c->a3 + (uint32_t) off) & 0xFFFFFFu; }
static uint16_t rw(Ctx* c, uint32_t a) { return md_read16(c->md, a & 0xFFFFFFu); }
static uint32_t rl(Ctx* c, uint32_t a) { return md_read32(c->md, a & 0xFFFFFFu); }
static void ww(Ctx* c, uint32_t a, uint16_t v) { md_write16(c->md, a & 0xFFFFFFu, v); }
static void wl(Ctx* c, uint32_t a, uint32_t v) { md_write32(c->md, a & 0xFFFFFFu, v); }
static uint16_t var(Ctx* c, int32_t off) { return rw(c, A3(c, off)); }
static void setVar(Ctx* c, int32_t off, uint16_t v) { ww(c, A3(c, off), v); }

// The flags of cmp.w src,dst (dst - src); X is kept.
static void cmpFlags(Md* md, uint16_t dst, uint16_t src) {
  uint16_t r = (uint16_t) (dst - src);
  uint16_t f = 0;
  if(r & 0x8000) f |= SR_N;
  if(r == 0) f |= SR_Z;
  if(((dst ^ src) & (dst ^ r)) & 0x8000) f |= SR_V;
  if(src > dst) f |= SR_C;
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x0Fu) | f);
}

// The flags of tst / move / cmpa #0 of a value: N and Z, V and C clear; X is kept.
static void testFlags(Md* md, bool negative, bool zero) {
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x0Fu) | (negative ? SR_N : 0) | (zero ? SR_Z : 0));
}

static uint32_t muls(uint16_t a, uint16_t b) { return (uint32_t) ((int32_t) (int16_t) a * (int16_t) b); }
static uint32_t swap(uint32_t v) { return (v << 16) | (v >> 16); }

// A branch into original code that ends in rts: run as a call that comes back to an rts.
// A jump to a routine (the original's returns through $B6AE's rts): translated ones run in C.
static void tail(Ctx* c, uint32_t target) {
  MdPortFn* fn = target == 0xC404 ? md_port_structure : target == 0xC3C4 ? md_port_noteStructure
    : target == 0xB7C0 ? md_port_lowest : target == 0xB7CE ? md_port_lowestClose : NULL;
  if(fn) fn(c->md);                                // the original jumps there: same stack
  else md_port_call(c->md, target, 0x00B6AE);
}

static bool isOneOf(uint16_t t, const uint16_t* list, int n) {
  for(int i = 0; i < n; i++) if(t == list[i]) return true;
  return false;
}

// $B314 to the end.
static void place(Ctx* c) {
  Md* md = c->md;
  uint32_t* d = c->d;
  uint32_t* a = c->a;
  setVar(c, -0x6C2C, lo(d[4]));
  uint16_t t = var(c, -0x6B8C);
  static const uint16_t wide[] = {0xF8, 0xF9, 0xFC, 0xFD, 0x8A};
  static const uint16_t flat[] = {0x83, 0x84, 0xBD};
  static const uint16_t clamp[] = {0x82, 0xF8, 0xF9, 0xFD, 0xFC};
  bool simple;                                     // $B43E's way
  if(isOneOf(t, wide, 5)) {
    setVar(c, -0x6B90, 0xFFFE);
    d[1] = setlo(d[1], 0);
    simple = true;                                 // $B36A: -$6B90 is $FFFE
  } else {
    bool toB37C = false;
    if(isOneOf(t, flat, 3)) {
      setVar(c, -0x6B90, 0xFFFE);
      toB37C = true;
    }
    simple = !toB37C && (lo(d[0]) >= 0x40 || var(c, -0x6B90) == 0xFFFE);
    if(!simple) {
      // $B37C
      setVar(c, -0x6C18, subw(c, var(c, -0x6C18), 1));
      if(t == 0x82) {
        simple = true;
      } else {
        uint16_t last = var(c, -0x6C18);
        if(lo(d[0]) >= last) { cmpFlags(md, lo(d[0]), last); putX(c); return; }   // $B6AE
      }
    }
  }
  uint32_t e;
  if(!simple) {
    // $B3A2: between the segment's two lines.
    d[2] = setlo(d[2], lsrn(c, lo(d[2]), 1));
    d[3] = setlo(d[3], lo(d[2]));
    d[0] = setlo(d[0], addw(c, lo(d[0]), lo(d[0])));
    d[4] = setlo(d[4], lo(d[0]));
    d[4] = setlo(d[4], addw(c, lo(d[4]), lo(d[4])));
    d[4] = setlo(d[4], addw(c, lo(d[4]), lo(d[4])));
    a[0] = A3(c, -0x71B4);
    e = a[0] + sx(lo(d[4]));
    setVar(c, -0x6BD2, rw(c, e + 4));
    setVar(c, -0x6C2A, rw(c, e + 6));
    d[2] = setlo(d[2], rw(c, e + 8));
    d[5] = setlo(d[5], rw(c, e));
    d[2] = setlo(d[2], subw(c, lo(d[2]), lo(d[5])));
    d[5] = setlo(d[5], asrn(c, lo(d[5]), 1));
    d[2] = swap(muls(lo(d[3]), lo(d[2])));
    d[2] = setlo(d[2], addw(c, lo(d[2]), lo(d[5])));
    uint16_t v = subw(c, lo(d[1]), var(c, -0x6C16));
    v = subw(c, v, lo(d[2]));
    if(v & 0x8000) {
      v = negw(c, v);
      v = addw(c, v, v);
      if(v & 0x8000) v = 0x8001;
      else {
        v = addw(c, v, v);
        v = (v & 0x8000) ? 0x8001 : negw(c, v);
      }
    } else {
      v = addw(c, v, v);
      if(v & 0x8000) v = 0x7FFF;
      else {
        v = addw(c, v, v);
        if(v & 0x8000) v = 0x7FFF;
      }
    }
    d[1] = setlo(d[1], v);
    d[2] = setlo(d[2], rw(c, e + 0xA));
    d[5] = setlo(d[5], rw(c, e + 2));
    d[2] = setlo(d[2], subw(c, lo(d[2]), lo(d[5])));
    d[2] = muls(lo(d[3]), lo(d[2]));
    d[2] = swap(addl(c, d[2]));
    d[2] = setlo(d[2], addw(c, lo(d[2]), lo(d[5])));
    a[0] = rl(c, A3(c, -0x61EA));
    uint32_t s = a[0] + sx(lo(d[0]));
    setVar(c, -0x6C28, rw(c, s));
    d[4] = setlo(d[4], rw(c, s + 2));
    d[5] = setlo(d[5], rw(c, s));
    d[4] = setlo(d[4], subw(c, lo(d[4]), lo(d[5])));
    d[4] = muls(lo(d[3]), lo(d[4]));
    d[4] = swap(addl(c, d[4]));
    d[4] = setlo(d[4], addw(c, lo(d[4]), lo(d[5])));
    d[4] = setlo(d[4], asln(c, lo(d[4]), 2));
    d[1] = swap(muls(lo(d[4]), lo(d[1])));
  } else {
    // $B43E: on the segment's first line.
    uint16_t last = var(c, -0x6C18);
    if(isOneOf(t, clamp, 5)) {
      if(lo(d[0]) >= last) d[0] = setlo(d[0], subw(c, last, 1));
    } else if(lo(d[0]) >= last) {
      cmpFlags(md, lo(d[0]), last);                // $B6AE
      putX(c);
      return;
    }
    d[0] = setlo(d[0], addw(c, lo(d[0]), lo(d[0])));
    d[2] = setlo(d[2], lo(d[0]));
    d[2] = setlo(d[2], addw(c, lo(d[2]), lo(d[2])));
    d[2] = setlo(d[2], addw(c, lo(d[2]), lo(d[2])));
    a[0] = A3(c, -0x71B4);
    e = a[0] + sx(lo(d[2]));
    setVar(c, -0x6BD2, rw(c, e + 4));
    setVar(c, -0x6C2A, rw(c, e + 6));
    uint16_t v = subw(c, lo(d[1]), var(c, -0x6C16));
    v = asln(c, v, 3);
    v = asrn(c, v, 1);
    d[1] = setlo(d[1], v);
    uint16_t w = rw(c, e);
    if(w & 0x8000) {
      w = negw(c, w);
      w = addw(c, w, w);
      w = (w & 0x8000) ? 0x8001 : negw(c, w);
    } else {
      w = addw(c, w, w);
      if(w & 0x8000) w = 0x7FFF;
    }
    d[4] = setlo(d[4], w);
    d[1] = setlo(d[1], subw(c, lo(d[1]), w));
    d[2] = setlo(d[2], rw(c, e + 2));
    a[0] = rl(c, A3(c, -0x61EA));
    d[4] = setlo(d[4], rw(c, a[0] + sx(lo(d[0]))));
    setVar(c, -0x6C28, lo(d[4]));
    d[4] = setlo(d[4], asln(c, lo(d[4]), 2));
    d[1] = swap(muls(lo(d[4]), lo(d[1])));
  }
  d[6] = setlo(d[6], subw(c, var(c, -0x6C4C), 2));
  if(lo(d[2]) >= lo(d[6])) d[2] = setlo(d[2], lo(d[6]));
  // $B4E2
  if((uint16_t) (lo(d[2]) - var(c, -0x6BD2)) & 0x8000) setVar(c, -0x6BD2, lo(d[2]));
  d[6] = setlo(d[6], var(c, -0x6C2C));
  if(lo(d[6]) != 0) {
    d[6] = swap(muls(var(c, -0x6C28), lo(d[6])));
    d[4] = setlo(d[4], var(c, -0x5FDE));
    d[6] = setlo(d[6], asrReg(c, lo(d[6]), lo(d[4])));
    d[2] = setlo(d[2], subw(c, lo(d[2]), lo(d[6])));
  }
  if(t == 0x82) {
    d[6] = setlo(d[6], lsrn(c, var(c, -0x6C28), 5));
    d[4] = setlo(d[4], lsrn(c, lo(d[6]), 1));
    d[6] = setlo(d[6], addw(c, lo(d[6]), lo(d[4])));
    d[2] = setlo(d[2], subw(c, lo(d[2]), lo(d[6])));
  }
  if(var(c, -0x6B90) != 0xFFFE && (int32_t) a[1] >= (int32_t) 0xFF8E94) {
    // $B52A: which shape, by type, slope and lane.
    d[6] = setlo(d[6], lo(d[7]));
    d[7] = setlo(d[7], asln(c, lo(d[7]), 3));
    d[7] = setlo(d[7], addw(c, lo(d[7]), lo(d[6])));
    d[6] = setlo(d[6], negw(c, lo(d[1])));
    d[6] = setlo(d[6], addw(c, lo(d[6]), 0x90));
    d[6] = setlo(d[6], asrn(c, lo(d[6]), 2));
    uint16_t mode = var(c, -0x6B90);
    d[4] = setlo(d[4], var(c, -0x6C32));
    bool lane = lo(d[4]) == mode;
    if(!lane && var(c, -0x6B6A) != 0) {
      d[4] = setlo(d[4], var(c, -0x6C30));
      lane = lo(d[4]) == mode;
    }
    if(lane) {
      d[4] = setlo(d[4], var(c, -0x6B8E));
      d[6] = setlo(d[6], addw(c, lo(d[6]), lo(d[4])));
    }
    d[4] = setlo(d[4], asrn(c, var(c, -0x6C2A), 2));
    d[6] = setlo(d[6], subw(c, lo(d[6]), lo(d[4])));
    d[6] = setlo(d[6], asrn(c, lo(d[6]), 3));
    if(lo(d[6]) & 0x8000) d[6] = 0;
    if(!((uint16_t) (lo(d[6]) - 8) & 0x8000)) d[6] = 8;
    d[7] = setlo(d[7], addw(c, lo(d[7]), lo(d[6])));
    d[7] = setlo(d[7], addw(c, lo(d[7]), var(c, -0x6B74)));
    a[0] = 0x57C8;
    d[7] = setlo(d[7], md_read8(md, (a[0] + sx(lo(d[7]))) & 0xFFFFFFu));
  }
  // $B584
  setVar(c, -0x5FBA, 0);
  setVar(c, -0x6C22, lo(d[1]));
  setVar(c, -0x6C1C, lo(d[2]));
  setVar(c, -0x610A, lo(d[7]));
  putX(c);
  if(var(c, -0x6B90) == 0xFFFE) {
    // $B65E: the special types.
    static const struct { uint16_t type; uint32_t at; } special[] = {
      {0x83, 0xB990}, {0x84, 0xB986}, {0xBD, 0xB99A}, {0xF8, 0xC404},
      {0xF9, 0xC3C4}, {0x8A, 0xB9FA}, {0xFD, 0xBEC2}, {0xFC, 0xBCFC},
    };
    for(int i = 0; i < 8; i++) {
      if(t == special[i].type) {
        testFlags(md, false, true);
        tail(c, special[i].at);
        return;
      }
    }
    cmpFlags(md, t, 0xFC);
    return;
  }
  if((int32_t) a[1] <= 0) { testFlags(md, (int32_t) a[1] < 0, a[1] == 0); return; }
  a[2] = rl(c, a[1]);
  a[0] = rl(c, a[1] + 4);
  if((int32_t) a[0] <= 0) { testFlags(md, (int32_t) a[0] < 0, a[0] == 0); return; }
  d[5] = setlo(d[5], rw(c, a[1] + 8));
  if((int32_t) a[2] <= 0) { testFlags(md, (int32_t) a[2] < 0, a[2] == 0); return; }
  d[7] = setlo(d[7], addw(c, lo(d[7]), lo(d[7])));
  d[7] = setlo(d[7], addw(c, lo(d[7]), lo(d[7])));
  putX(c);
  a[0] = rl(c, a[0] + sx(lo(d[7])));
  if(a[0] == 0) { testFlags(md, false, true); return; }
  md_race_objectLoop(md, md_port_view.margin);     // $B5D8 to $B634, X kept as the original
  // $B634
  uint16_t lowest = var(c, -0x6BD2);
  int16_t diff = (int16_t) (lo(d[2]) - lowest);
  bool over = (((lo(d[2]) ^ lowest) & (lo(d[2]) ^ (uint16_t) diff)) & 0x8000) != 0;
  bool le = diff == 0 || (((uint16_t) diff & 0x8000) != 0) != over;
  if(!le && var(c, -0x5FBA) != 0) {
    setVar(c, -0x5FBA, lowest);
    testFlags(md, (lowest & 0x8000) != 0, lowest == 0);
    tail(c, 0xB7C0);
    return;
  }
  // $B650
  uint16_t pending = var(c, -0x60E6);
  testFlags(md, (pending & 0x8000) != 0, pending == 0);
  if(!(pending & 0x8000)) tail(c, 0xB7CE);
}

static Ctx ctxOf(Md* md) { return (Ctx) {md, md->cpu.d, md->cpu.a, md->cpu.a[3], (md->cpu.sr & 0x10) != 0}; }

// $B04C / $B1B2.
static void scenery(Md* md, bool p2) {
  Ctx c = ctxOf(md);
  uint32_t* d = c.d;
  uint32_t* a = c.a;
  setVar(&c, -0x6C18, var(&c, p2 ? -0x6674 : -0x6ACC));
  setVar(&c, -0x6C16, var(&c, p2 ? -0x6666 : -0x6ABE));
  wl(&c, A3(&c, -0x6C14), rl(&c, A3(&c, p2 ? -0x666A : -0x6AC2)));
  uint16_t t = var(&c, -0x6B8C);
  d[6] = setlo(d[6], t);
  d[6] = setlo(d[6], addw(&c, lo(d[6]), lo(d[6])));
  d[6] = setlo(d[6], addw(&c, lo(d[6]), lo(d[6])));
  a[1] = rl(&c, A3(&c, -0x58D2) + sx(lo(d[6])));
  setVar(&c, -0x6B90, 0xFFFF);
  int32_t flags = p2 ? -0x6414 : -0x686C, pick = p2 ? -0x6404 : -0x685C;
  if(t == 0x8A || t == 0xF8 || t == 0xF9 || t == 0xFC || t == 0xFD) {
    uint32_t f = A3(&c, flags);
    md_write8(md, f, (uint8_t) (md_read8(md, f) | (t == 0x8A ? 1 : 2)));
    uint32_t a1 = a[1];
    uint32_t sp = a[7] - 4;
    wl(&c, sp, a1);                                // move.l a1,-(a7)
    if(t == 0x8A) {
      a[1] = rl(&c, rl(&c, A3(&c, -0x5FEC)) + 0x84);
      d[3] = setlo(d[3], lsrn(&c, var(&c, -0x6C00), 3));
      d[3] = setlo(d[3], addw(&c, lo(d[3]), lo(d[3])));
      setVar(&c, pick, rw(&c, a[1] + sx(lo(d[3]))));
    } else {
      setVar(&c, pick, (t == 0xF8 || t == 0xFC) ? 0x888 : 0);
    }
    wl(&c, A3(&c, -0x611A), rl(&c, A3(&c, -0x60EE)) + (p2 ? 0x370 : 0x38));
    wl(&c, A3(&c, -0x6116), A3(&c, p2 ? -0x4A02 : -0x4B9E));
    setVar(&c, -0x6112, p2 ? 0x6F : 8);
    if(t != 0x8A) setVar(&c, -0x604C, var(&c, p2 ? -0x664A : -0x6AA2));
    a[1] = a1;
  }
  place(&c);
}

// $AFC2 / $B008.
static void listed(Md* md, bool p2) {
  Ctx c = ctxOf(md);
  uint32_t* d = c.d;
  uint32_t* a = c.a;
  setVar(&c, -0x6C18, var(&c, p2 ? -0x6674 : -0x6ACC));
  setVar(&c, -0x6C16, var(&c, p2 ? -0x6666 : -0x6ABE));
  wl(&c, A3(&c, -0x6C14), rl(&c, A3(&c, p2 ? -0x666A : -0x6AC2)));
  if(!p2) a[2] = 0;                                // suba.l a2,a2 ($B008 has none)
  a[1] = rl(&c, A3(&c, -0x6D62));
  if(a[1] == 0) { testFlags(md, false, true); return; }
  uint16_t k = var(&c, -0x6B90) & 3;
  k = addw(&c, k, k);
  a[1] += sx(k);
  k = addw(&c, k, k);
  a[1] += sx(k) * 2;
  d[4] = setlo(d[4], k);
  d[4] = setlo(d[4], var(&c, -0x6C2E));
  setVar(&c, -0x6B8C, 0);
  setVar(&c, -0x5FDE, 5);
  place(&c);
}

void md_port_sceneryP1(Md* md) { scenery(md, false); }
void md_port_sceneryP2(Md* md) { scenery(md, true); }
void md_port_listedP1(Md* md) { listed(md, false); }
void md_port_listedP2(Md* md) { listed(md, true); }
