// The Mega Drive Top Gear 2's road, translated from its 68000 code (see md_port.h).
//
// $7F90 / $7FA8 (player 1 / player 2) and $7FC0: the 128 lines of the road from the camera to
// the horizon. The track is a list of 16-byte segments; each gives the change of the road's
// bend (first byte) and of its rise (second byte) along the segment's 16 lines. Line by line,
// the bend and the rise add up twice (a curve's direction turns, its position follows), and
// the rise, scaled by the line's distance from a table (a word per line, the scale $200 bytes
// on), gives the line's height on the screen. Each line is four words in a table at -$71B4:
// sideways position, height, the highest point so far (the horizon the road hides behind),
// and the bend. It stops early when a line rises past the top of the screen (-$6C4C), and in
// front a header: the number of lines and the horizon.
//
// The 68000 version keeps its counters in RAM and its sums in registers; this one does the
// same, and leaves every register and flag as the original does, so the original code after
// it (the next routines of the frame) finds what it expects.

#include "../md_port.h"
#include "port.h"

#define SR_X 0x10u
#define SR_N 0x08u
#define SR_Z 0x04u

typedef struct Road {
  Md* md;
  uint32_t a3;
  uint32_t d[8], a0, a1, a2, a4;
  bool x;
} Road;

static uint32_t at(const Road* r, int32_t off) { return (r->a3 + (uint32_t) off) & 0xFFFFFFu; }
static uint16_t rd(Road* r, int32_t off) { return md_read16(r->md, at(r, off)); }
static void wr(Road* r, int32_t off, uint16_t v) { md_write16(r->md, at(r, off), v); }
static void push(Road* r, uint16_t v) { md_write16(r->md, r->a2 & 0xFFFFFFu, v); r->a2 += 2; }

// move.b (a0)+,d4 / ext.w d4 / move.b (a0)+,d5 / ext.w d5 / ext.l d5 / lea 14(a0),a0
static void readSegment(Road* r) {
  int8_t bend = (int8_t) md_read8(r->md, r->a0 & 0xFFFFFFu);
  int8_t rise = (int8_t) md_read8(r->md, (r->a0 + 1) & 0xFFFFFFu);
  r->d[4] = md_setLo(r->d[4], (uint16_t) (int16_t) bend);
  r->d[5] = (uint32_t) (int32_t) rise;
  r->a0 += 16;
}

// One line ($8012..$8040, repeated through $8372..$83A0). False when the line rises past the
// top of the screen: then the line's height is written and nothing after it.
static bool line(Road* r) {
  uint32_t* d = r->d;
  uint16_t bend = (uint16_t) (md_lo(d[0]) + md_lo(d[4]));
  d[0] = md_setLo(d[0], bend);
  // asr.w #1 on a copy of d0, added into d2 (the copy's shift and the add both set X)
  uint16_t half = (uint16_t) ((int16_t) bend >> 1);
  uint32_t sum = (uint32_t) md_lo(d[2]) + half;
  d[2] = md_setLo(d[2], (uint16_t) sum);
  push(r, md_lo(d[2]));
  d[1] -= d[5];
  d[3] += d[1];
  int16_t scale = (int16_t) md_read16(r->md, (r->a4 + 0x200) & 0xFFFFFFu);
  uint32_t p = (uint32_t) ((int32_t) (int16_t) md_lo(d[3]) * scale);   // muls.w
  p <<= 2;                                                             // lsl.l #2
  p = (p << 16) | (p >> 16);                                           // swap
  uint16_t base = md_read16(r->md, r->a4 & 0xFFFFFFu);
  r->a4 += 2;
  uint32_t h = (uint32_t) md_lo(p) + base;
  r->x = h > 0xFFFF;
  d[6] = md_setLo(p, (uint16_t) h);
  push(r, md_lo(d[6]));
  if(md_lo(d[6]) >= rd(r, -0x6C4C)) return false;
  if((int16_t) (md_lo(d[6]) - md_lo(d[7])) < 0) d[7] = md_setLo(d[7], md_lo(d[6]));
  push(r, md_lo(d[7]));
  push(r, md_lo(d[0]));
  return true;
}

// The header in front of the lines ($83EA).
static void header(Road* r) {
  uint32_t a1 = r->a1 & 0xFFFFFFu;
  md_write16(r->md, a1, 0);
  md_write16(r->md, a1 + 2, rd(r, -0x6C4C));
  md_write16(r->md, a1 + 4, rd(r, -0x6C4C));
  md_write16(r->md, a1 + 6, 0);
}

// The line went past the top ($83B0): its height is cleared, and the count is the lines done.
static void stopEarly(Road* r) {
  uint32_t* d = r->d;
  md_write16(r->md, (r->a2 - 2) & 0xFFFFFFu, 0);
  bool above = (int16_t) (md_lo(d[6]) - rd(r, -0x6C4C)) >= 0;
  if(!above) {
    md_write16(r->md, r->a2 & 0xFFFFFFu, 0);
    d[1] = 0;
  } else {
    d[1] = md_setLo(d[1], md_lo(d[7]));
  }
  d[0] = r->a2 - r->a1;                              // sub.l a1,d0
  uint16_t n = md_lo(d[0]);
  r->x = (n >> 2) & 1;                               // lsr.w #3: the last bit out
  d[0] = md_setLo(d[0], (uint16_t) (n >> 3));
  if(!above) {
    uint32_t inc = (uint32_t) md_lo(d[0]) + 1;       // addq.w #1
    r->x = inc > 0xFFFF;
    d[0] = md_setLo(d[0], (uint16_t) inc);
  }
  header(r);
}

// $7FC0: d0 the player's position on the track (its top four bits: how far into the first
// segment), a0 the segment, a2 the table.
static void roadLines(Road* r) {
  uint32_t* d = r->d;
  wr(r, -0x6014, 0x7FFF);
  wr(r, -0x6012, 0x8001);
  md_write8(r->md, at(r, -0x604A), 0);
  md_write8(r->md, at(r, -0x6048), 0);
  r->a1 = r->a2;
  r->a4 = md_read32(r->md, at(r, -0x61EE));
  uint16_t into = (uint16_t) ((md_lo(d[0]) >> 12) & 0xF);   // rol.w #4 / andi.w #$f
  d[1] = md_setLo(d[1], into);
  uint16_t first = (uint16_t) (15 - into), last = (uint16_t) (into + 1);
  d[6] = md_setLo(15u, first);                       // moveq #$f / sub.w (then move.w d1)
  d[6] = md_setLo(d[6], (uint16_t) (into + 1));
  d[0] = d[2] = d[1] = d[3] = 0;
  d[7] = md_setLo(d[7], rd(r, -0x6C4C));
  readSegment(r);
  // The rest of the first segment, then seven whole ones, then the lines into the ninth.
  // The counters live in RAM, as the original keeps them (and leaves them where it stopped).
  wr(r, -0x6D5A, first);
  wr(r, -0x6D58, last);
  for(; first != 0; first--) {
    if(!line(r)) { wr(r, -0x6D5A, first); stopEarly(r); return; }
    r->x = false;                                    // subq.w #1 from 1 or more
  }
  wr(r, -0x6D5A, 0);
  for(uint16_t seg = 7; seg != 0; seg--) {
    wr(r, -0x6BA4, seg);
    readSegment(r);
    for(int i = 0; i < 16; i++)
      if(!line(r)) { stopEarly(r); return; }
    r->x = false;
  }
  wr(r, -0x6BA4, 0);
  readSegment(r);
  for(; last != 0; last--) {
    if(!line(r)) { wr(r, -0x6D58, last); stopEarly(r); return; }
    r->x = false;
  }
  wr(r, -0x6D58, 0);
  d[1] = md_setLo(d[1], md_lo(d[7]));
  d[0] = md_setLo(d[0], 0x80);
  header(r);
}

// $7F90 (player 1) and $7FA8 (player 2): the road's lines for one player, then the count and
// the horizon kept for the player.
static void roadFor(Md* md, int32_t pos, int32_t seg, int32_t count, int32_t horizon) {
  Road r;
  r.md = md;
  r.a3 = md->cpu.a[3];
  for(int i = 0; i < 8; i++) r.d[i] = md->cpu.d[i];
  r.a4 = md->cpu.a[4];
  r.x = (md->cpu.sr & SR_X) != 0;
  r.d[0] = md_read32(md, at(&r, pos));
  r.a2 = at(&r, -0x71B4);
  r.a0 = md_read32(md, at(&r, seg));
  roadLines(&r);
  wr(&r, count, md_lo(r.d[0]));
  wr(&r, horizon, md_lo(r.d[1]));
  for(int i = 0; i < 8; i++) md->cpu.d[i] = r.d[i];
  md->cpu.a[0] = r.a0;
  md->cpu.a[1] = r.a1;
  md->cpu.a[2] = r.a2;
  md->cpu.a[4] = r.a4;
  // move.w d1,-$6aa2(a3) last: N and Z from it, V and C clear; X from the shifts and adds.
  uint16_t sr = (uint16_t) (md->cpu.sr & ~0x1Fu);
  if(r.x) sr |= SR_X;
  if(md_lo(r.d[1]) & 0x8000) sr |= SR_N;
  if(md_lo(r.d[1]) == 0) sr |= SR_Z;
  md->cpu.sr = sr;
}

void md_port_roadP1(Md* md) { roadFor(md, -0x6AC2, -0x6A62, -0x6ACC, -0x6AA2); }
void md_port_roadP2(Md* md) { roadFor(md, -0x666A, -0x660A, -0x6674, -0x664A); }

// Not the game's. $7F90 takes the car's place by whole lines of the road (4096 a line), so a
// hill or a bend moves by steps of a line, at 60 steps a second near 200 km/h. What comes
// after it takes the place in full. Here the lines are the mix of the ones from the car's line
// and from the next, by how far between the two it is. Only memory changes.
// Player 2's (a race for two) is the same with its own place, segment, count and horizon.
static void roadBetween(Md* md, int32_t posOff, int32_t segOff, int32_t countOff, int32_t horizonOff, void (*road)(Md*)) {
  enum { kLines = 129 };
  const uint32_t table = (md->cpu.a[3] - 0x71B4) & 0xFFFFFFu, pos = (md->cpu.a[3] + (uint32_t) posOff) & 0xFFFFFFu;
  const uint32_t count = (md->cpu.a[3] + (uint32_t) countOff) & 0xFFFFFFu, horizon = (md->cpu.a[3] + (uint32_t) horizonOff) & 0xFFFFFFu;
  const uint32_t segment = (md->cpu.a[3] + (uint32_t) segOff) & 0xFFFFFFu;
  const uint32_t at = md_read32(md, pos), entry = md_read32(md, segment);
  const int part = (int) (at & 0xFFF);
  if(part == 0) return;
  uint32_t d[8], a[8];
  uint16_t sr = md->cpu.sr;
  for(int i = 0; i < 8; i++) { d[i] = md->cpu.d[i]; a[i] = md->cpu.a[i]; }
  int16_t here[kLines][4];
  int n = md_read16(md, count);
  if(n > kLines) n = kLines;
  for(int i = 0; i < n; i++)
    for(int k = 0; k < 4; k++) here[i][k] = (int16_t) md_read16(md, table + 8u * (uint32_t) i + 2u * (uint32_t) k);
  md_write32(md, pos, at + 0x1000);
  if((at & 0xF000) == 0xF000) md_write32(md, segment, entry + 16);
  road(md);
  md_write32(md, pos, at);
  md_write32(md, segment, entry);
  int next = md_read16(md, count);
  if(next < n) n = next;
  // The first is the header (the screen's bottom), the same in both.
  int16_t highest = here[0][2];
  for(int i = 1; i < n; i++) {
    uint32_t e = table + 8u * (uint32_t) i;
    for(int k = 0; k < 4; k++) {
      int from = here[i][k], to = (int16_t) md_read16(md, e + 2u * (uint32_t) k);
      int v = from + (((to - from) * part + 0x800) >> 12);
      if(k == 1 && v < highest) highest = (int16_t) v;
      if(k == 2) v = highest;                        // the highest so far, of the mixed heights
      md_write16(md, e + 2u * (uint32_t) k, (uint16_t) v);
    }
  }
  md_write16(md, count, (uint16_t) n);
  md_write16(md, horizon, (uint16_t) highest);
  for(int i = 0; i < 8; i++) { md->cpu.d[i] = d[i]; md->cpu.a[i] = a[i]; }
  md->cpu.sr = sr;
}

// $8414 (player 1) and $8402 (player 2): from the road's lines to the screen's. Going from the
// horizon down, each road line covers the screen lines from its height to the next one's: for
// each, three words in the table at -$7DB4 (player 1) or -$77B4: the road's side position,
// its bend (stepped between the two road lines by a slope from the table at -$7DB8, by how
// far apart they are) and a counter that falls by one per screen line, by -$6B72 within a
// road line, and its high byte by one per road line. A road line hidden behind a nearer one
// (higher on the screen) moves the table back up and writes nothing; one that sits exactly
// a line above the last writes one entry.
typedef struct Lines {
  Md* md;
  uint32_t a3;
  uint32_t d[8], a0, a1, a2, a4;
  uint16_t sr;
} Lines;

static uint16_t w16(Md* md, uint32_t a) { return md_read16(md, a & 0xFFFFFFu); }

static void put3(Lines* l, uint16_t a, uint16_t b, uint16_t c) {
  md_write16(l->md, l->a1 & 0xFFFFFFu, a);
  md_write16(l->md, (l->a1 + 2) & 0xFFFFFFu, b);
  md_write16(l->md, (l->a1 + 4) & 0xFFFFFFu, c);
  l->a1 += 6;
}

static uint32_t sext16(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }

static void screenLines(Lines* l) {
  Md* md = l->md;
  uint32_t* d = l->d;
  uint32_t a3 = l->a3;
  uint16_t count = md_lo(d[0]);
  d[7] = md_setLo(d[7], count);
  uint16_t twice = (uint16_t) (count * 2);
  d[7] = md_setLo(d[7], (uint16_t) ((uint16_t) (count - 1) << 8));
  l->a0 = md_read32(md, (a3 - 0x61EA) & 0xFFFFFFu) + sext16(twice);
  l->a4 += sext16((uint16_t) (twice * 4));
  l->a2 = md_read32(md, (a3 - 0x7DB8) & 0xFFFFFFu);
  l->a4 -= 4;
  l->a4 -= 2;
  d[1] = md_setLo(d[1], w16(md, l->a4));
  l->a4 -= 6;
  l->a0 -= 2;
  d[0] = md_setLo(d[0], w16(md, l->a0));
  uint16_t at = (uint16_t) (md_lo(d[1]) * 6);
  d[3] = md_setLo(d[3], at);
  l->a1 += sext16(at);
  d[6] = 0xFFFFFFFFu;
  for(;;) {
    l->a4 -= 2;
    d[5] = md_setLo(d[5], w16(md, l->a4));
    l->a4 -= 2;
    d[2] = md_setLo(d[2], w16(md, l->a4));
    l->a4 -= 4;
    l->a0 -= 2;
    d[4] = md_setLo(d[4], w16(md, l->a0));
    if(md_lo(d[1]) == md_lo(d[5])) {
      d[0] = md_setLo(d[0], md_lo(d[4]));
    } else {
      uint16_t gap = (uint16_t) (md_lo(d[1]) - md_lo(d[5]));
      d[1] = md_setLo(d[1], gap);
      if(gap == 0xFFFF) {
        put3(l, md_lo(d[2]), md_lo(d[0]), md_lo(d[7]));
      } else if((uint16_t) (gap + 1) & 0x8000) {
        // cmp.w d6,d1 / bmi: the next road line is lower on the screen, |gap| lines down.
        uint16_t n = (uint16_t) -gap;
        d[1] = md_setLo(d[1], n);
        d[0] = sext16(md_lo(d[0]));                              // ext.l d0
        uint16_t i = (uint16_t) (n * 4);
        uint32_t step = md_read32(md, (l->a2 + 0x40 + sext16(i)) & 0xFFFFFFu);
        step <<= 4;                                              // asl.l #4
        step = (step << 16) | (step >> 16);                      // swap
        md_write16(md, (a3 - 0x6B72) & 0xFFFFFFu, md_lo(step));
        uint16_t k = (uint16_t) (md_lo(d[4]) - md_lo(d[0]));
        k = (uint16_t) ((k & 0xFFF0) + n);
        k = (uint16_t) (k * 4);
        d[3] = md_read32(md, (l->a2 + sext16(k)) & 0xFFFFFFu);
        d[1] = md_setLo(d[1], (uint16_t) (n - 2));
        // -$6B72 is read again on every line, as the original does (its writes could reach it).
        for(;;) {
          d[7] = md_setLo(d[7], (uint16_t) (md_lo(d[7]) - md_read16(md, (a3 - 0x6B72) & 0xFFFFFFu)));
          put3(l, md_lo(d[2]), md_lo(d[0]), md_lo(d[7]));
          uint32_t v = (d[0] << 16) | (d[0] >> 16);                // swap / add.l / swap
          v += d[3];
          d[0] = (v << 16) | (v >> 16);
          uint16_t c = (uint16_t) (md_lo(d[1]) - 1);                // dbra
          d[1] = md_setLo(d[1], c);
          if(c == 0xFFFF) break;
        }
        d[7] = md_setLo(d[7], (uint16_t) (md_lo(d[7]) - md_read16(md, (a3 - 0x6B72) & 0xFFFFFFu)));
        put3(l, md_lo(d[2]), md_lo(d[0]), md_lo(d[7]));
        d[7] = md_setLo(d[7], (uint16_t) ((md_lo(d[7]) & 0xFF00) + 0x100));
      } else {
        // Higher on the screen: hidden behind the last one; the table goes back up.
        l->a1 -= sext16((uint16_t) (gap * 2));
        l->a1 -= sext16((uint16_t) (gap * 4));
        d[0] = md_setLo(d[0], md_lo(d[4]));
        d[1] = md_setLo(d[1], md_lo(d[5]));
        goto next;
      }
      d[0] = md_setLo(d[0], md_lo(d[4]));
      d[1] = md_setLo(d[1], md_lo(d[5]));
    }
  next:;
    // subi.w #$100,d7 / bpl
    uint16_t before = md_lo(d[7]);
    uint16_t after = (uint16_t) (before - 0x100);
    d[7] = md_setLo(d[7], after);
    if(!(after & 0x8000)) continue;
    uint16_t sr = (uint16_t) (l->sr & ~0x1Fu);
    bool borrow = before < 0x100;
    bool overflow = ((before ^ 0x100) & (before ^ after) & 0x8000) != 0;
    sr |= SR_N;
    if(after == 0) sr |= SR_Z;
    if(overflow) sr |= 0x02;
    if(borrow) sr |= 0x01 | SR_X;
    l->sr = sr;
    return;
  }
}

static void linesFor(Md* md, int32_t out, int32_t count, int32_t pos) {
  Lines l;
  l.md = md;
  l.a3 = md->cpu.a[3];
  for(int i = 0; i < 8; i++) l.d[i] = md->cpu.d[i];
  l.a0 = md->cpu.a[0];
  l.sr = md->cpu.sr;
  l.a4 = (l.a3 - 0x71B4) & 0xFFFFFFu;
  l.a1 = (l.a3 + (uint32_t) out) & 0xFFFFFFu;
  l.d[0] = md_setLo(l.d[0], md_read16(md, (l.a3 + (uint32_t) count) & 0xFFFFFFu));
  l.d[4] = md_read32(md, (l.a3 + (uint32_t) pos) & 0xFFFFFFu);
  screenLines(&l);
  for(int i = 0; i < 8; i++) md->cpu.d[i] = l.d[i];
  md->cpu.a[0] = l.a0;
  md->cpu.a[1] = l.a1;
  md->cpu.a[2] = l.a2;
  md->cpu.a[4] = l.a4;
  md->cpu.sr = l.sr;
}

void md_port_linesP1(Md* md) { linesFor(md, -0x7DB4, -0x6ACC, -0x6AC2); }
void md_port_linesP2(Md* md) { linesFor(md, -0x77B4, -0x6674, -0x666A); }

void md_port_roadBetween(Md* md) { roadBetween(md, -0x6AC2, -0x6A62, -0x6ACC, -0x6AA2, md_port_roadP1); }
void md_port_roadBetweenP2(Md* md) { roadBetween(md, -0x666A, -0x660A, -0x6674, -0x664A, md_port_roadP2); }
