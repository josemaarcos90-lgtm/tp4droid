// The Mega Drive Top Gear 2's sky and road scroll tables, translated from its 68000 code (see
// md_port.h).
//
// $8548 (player 1; $84E6 is player 2's): after the road's lines, the per-line values the
// horizontal interrupt and the picture's sending use.
// - Two scrolls: the far background's (-$6ABA, an eighth of it) and the near one's (-$6AB8,
//   shifted by a count the car's data gives, arithmetically or not as -$5FF3 says), each less
//   a base (-$606C, -$606E).
// - $85AA, the lines above the horizon: for each, a word pair in the table at -$60EE+$38 (a
//   line counter falling from $68 and the line's source row) and a scroll word at -$4B9C
//   ($100: no scroll, or the near scroll for the 64 lines just above the horizon). A track
//   segment marked 2 at both ends (+$08 and +$78) has no such band.
// - $8708, the lines from the horizon down: the road's sideways position, from the line's
//   offset and bend (multiplied, kept within +-$160) to two words a line at -$4B9E, and the
//   vertical scroll of the line from a table by its bend.
//
// Every register and flag ends as the original leaves them.

#include "../md_port.h"
#include "port.h"

typedef struct Regs {
  Md* md;
  uint32_t d[8], a[8];
  uint16_t sr;
} Regs;

#define SR_X 0x10u

static uint16_t rw(Regs* r, uint32_t a) { return md_read16(r->md, a & 0xFFFFFFu); }
static void ww(Regs* r, uint32_t a, uint16_t v) { md_write16(r->md, a & 0xFFFFFFu, v); }
static uint32_t sx(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }
static uint16_t lo(Regs* r, int n) { return (uint16_t) r->d[n]; }
static void setw(Regs* r, int n, uint16_t v) { r->d[n] = (r->d[n] & 0xFFFF0000u) | v; }
static uint32_t A3(Regs* r, int32_t off) { return (r->a[3] + (uint32_t) off) & 0xFFFFFFu; }

// lsr.w / asr.w by a register: the count is taken modulo 64.
static uint16_t lsrw(uint16_t v, unsigned c) { c &= 63; return c >= 16 ? 0 : (uint16_t) (v >> c); }
static uint16_t asrw(uint16_t v, unsigned c) {
  c &= 63;
  if(c >= 16) return (v & 0x8000) ? 0xFFFF : 0;
  return (uint16_t) ((int16_t) v >> c);
}

// One sky line ($85D2 and its copies): the scroll word, then the counter and the row.
static void skyLine(Regs* r, uint16_t scroll, uint16_t row) {
  ww(r, r->a[2], scroll);
  ww(r, r->a[0], lo(r, 3));
  ww(r, r->a[0] + 2, row);
  r->a[0] += 8;
  setw(r, 3, (uint16_t) (lo(r, 3) - 1));
}

// dbra on a data register's low word: true while the loop goes on.
static bool dbra(Regs* r, int n) {
  uint16_t c = (uint16_t) (lo(r, n) - 1);
  setw(r, n, c);
  return c != 0xFFFF;
}

// $85AA: the lines above the horizon (d6 of them), from row d2 and counter d3.
static void sky(Regs* r) {
  uint32_t a1 = r->a[1];
  if(rw(r, a1 + 8) == 2 && rw(r, a1 + 0x78) == 2) {
    uint32_t f = A3(r, -0x604A);
    md_write8(r->md, f, (uint8_t) (md_read8(r->md, f) | 4));
    setw(r, 0, (uint16_t) (lo(r, 6) - 1));
    if(lo(r, 0) & 0x8000) return;
    setw(r, 4, (uint16_t) (0x1B0 - lo(r, 2)));
    do {
      skyLine(r, 0x100, lo(r, 4));
      r->a[2] += 4;
      setw(r, 4, (uint16_t) (lo(r, 4) - 1));
    } while(dbra(r, 0));
    return;
  }
  if(!(lo(r, 0) & 0x8000)) {
    // $85F2: the lines from the top down to d0 (the near band's start), then the band of up
    // to 64 lines with the near scroll, then the rest without.
    if((int16_t) lo(r, 6) <= (int16_t) lo(r, 0)) {
      setw(r, 1, (uint16_t) (lo(r, 6) - lo(r, 0)));
      goto below;   // $86E2
    }
    setw(r, 1, (uint16_t) (lo(r, 6) - lo(r, 0)));
    bool none = (int16_t) lo(r, 1) <= 0x40;
    setw(r, 1, (uint16_t) (lo(r, 1) - 0x40));
    if(!none) {
      setw(r, 0, (uint16_t) (lo(r, 1) - 1));
      do {
        skyLine(r, 0x100, (uint16_t) (0x1C0 - lo(r, 2)));
        setw(r, 4, (uint16_t) (0x1C0 - lo(r, 2)));
        r->a[2] += 4;
        setw(r, 2, (uint16_t) (lo(r, 2) + 1));
      } while(dbra(r, 0));
    }
    setw(r, 1, (uint16_t) (lo(r, 1) + 0x40));
    setw(r, 0, lo(r, 1));
    if((int16_t) lo(r, 0) > 0x40) r->d[0] = 0x40;
    setw(r, 0, (uint16_t) (lo(r, 0) - 1));
    setw(r, 4, (uint16_t) (0x1FF - lo(r, 0) - lo(r, 2)));
    do {
      skyLine(r, lo(r, 7), lo(r, 4));
      r->a[2] += 4;
      setw(r, 2, (uint16_t) (lo(r, 2) + 1));
    } while(dbra(r, 0));
    bool rest = (int16_t) lo(r, 6) > (int16_t) lo(r, 1);
    setw(r, 5, (uint16_t) (lo(r, 6) - lo(r, 1)));
    if(!rest) return;
    setw(r, 5, (uint16_t) (lo(r, 5) - 1));
    setw(r, 4, (uint16_t) (0x1B9 - lo(r, 2)));
    do {
      skyLine(r, 0x100, lo(r, 4));
      r->a[2] += 4;
      setw(r, 4, (uint16_t) (lo(r, 4) - 1));
    } while(dbra(r, 5));
    return;
  }
  // $8670: the band starts above the top.
  {
    bool none = (int16_t) lo(r, 0) <= -0x40;
    setw(r, 0, (uint16_t) (lo(r, 0) + 0x40));
    if(none) {
      // $86BE
      setw(r, 0, (uint16_t) (lo(r, 6) - 1));
      if(lo(r, 0) & 0x8000) return;
      do {
        setw(r, 4, (uint16_t) (0x1C0 - lo(r, 2)));
        skyLine(r, 0x100, lo(r, 4));
        r->a[2] += 4;
        setw(r, 2, (uint16_t) (lo(r, 2) + 1));
      } while(dbra(r, 0));
      return;
    }
    bool more = (int16_t) lo(r, 6) > (int16_t) lo(r, 0);
    setw(r, 1, (uint16_t) (lo(r, 6) - lo(r, 0)));
    if(!more) {
      setw(r, 4, (uint16_t) (0x1C0 - lo(r, 1)));
    } else {
      setw(r, 1, (uint16_t) (lo(r, 1) - 1));
      do {
        setw(r, 4, (uint16_t) (0x1C0 - lo(r, 2)));
        skyLine(r, 0x100, lo(r, 4));
        r->a[2] += 4;
        setw(r, 2, (uint16_t) (lo(r, 2) + 1));
      } while(dbra(r, 1));
      setw(r, 4, 0x1C0);
    }
    // $86A6
    setw(r, 0, (uint16_t) (lo(r, 0) - 1));
    setw(r, 4, (uint16_t) (lo(r, 4) - lo(r, 2)));
    do {
      skyLine(r, lo(r, 7), lo(r, 4));
      r->a[2] += 4;
      setw(r, 2, (uint16_t) (lo(r, 2) + 1));
    } while(dbra(r, 0));
    return;
  }
below:
  // $86E2: no band at all.
  setw(r, 0, (uint16_t) (lo(r, 6) - 1));
  if(lo(r, 0) & 0x8000) return;
  do {
    setw(r, 4, (uint16_t) (0x1B9 - lo(r, 2)));
    skyLine(r, 0x100, lo(r, 4));
    r->a[2] += 4;
    setw(r, 2, (uint16_t) (lo(r, 2) + 1));
  } while(dbra(r, 0));
}

// $8708 (player 1) / $8726 (player 2) from $8744: the lines from the horizon d0 down.
static void road(Regs* r) {
  Md* md = r->md;
  r->a[2] = md_read32(md, A3(r, -0x61DE));
  setw(r, 7, (uint16_t) (rw(r, A3(r, -0x6C4C)) - lo(r, 0) - 1));
  uint16_t twice = (uint16_t) (lo(r, 0) * 2);
  setw(r, 1, twice);
  r->a[4] += sx(twice) * 3;
  setw(r, 1, (uint16_t) (rw(r, r->a[4] + 2) >> 4));
  ww(r, A3(r, -0x60FA), lo(r, 1));
  setw(r, 4, (uint16_t) (lo(r, 4) << 1));
  setw(r, 1, (uint16_t) (lo(r, 0) * 4));
  r->a[1] += sx(lo(r, 1));
  setw(r, 1, (uint16_t) (lo(r, 1) * 2));
  r->a[0] += sx(lo(r, 1));
  bool carry = false;
  do {
    setw(r, 0, rw(r, r->a[4]));
    setw(r, 1, rw(r, r->a[4] + 2));
    r->a[4] += 6;
    ww(r, r->a[4] - 4, lo(r, 1));
    uint16_t idx = (uint16_t) ((lo(r, 1) >> 4) * 2);
    setw(r, 5, idx);
    setw(r, 5, rw(r, r->a[2] + sx(idx)));
    setw(r, 0, (uint16_t) -(uint16_t) (lo(r, 0) + lo(r, 4)));
    uint32_t p = (uint32_t) ((int32_t) (int16_t) lo(r, 1) * (int16_t) lo(r, 0));   // muls.w
    p <<= 3;                                                                       // lsl.l #3
    r->d[1] = (p << 16) | (p >> 16);                                               // swap
    uint16_t x = lo(r, 1);
    if(x & 0x8000) {
      uint16_t n = (uint16_t) -x;
      setw(r, 1, n);
      if((int16_t) n < 0x160) {
        setw(r, 1, x);                        // neg.w back
        ww(r, r->a[4] - 6, x);
        setw(r, 1, (uint16_t) (x + 0x80));
      } else {
        uint16_t far = (uint16_t) -(uint16_t) (n + 0x80);
        ww(r, r->a[4] - 6, far);
        setw(r, 1, 0x160);
        setw(r, 5, 0);
      }
    } else if((int16_t) x < 0x160) {
      ww(r, r->a[4] - 6, x);
      setw(r, 1, (uint16_t) (x + 0x80));
    } else {
      ww(r, r->a[4] - 6, x);
      setw(r, 1, 0x160);
      setw(r, 5, 0);
    }
    ww(r, r->a[1], lo(r, 1));
    ww(r, r->a[1] + 2, lo(r, 1));
    r->a[1] += 4;
    setw(r, 5, (uint16_t) (lo(r, 5) - lo(r, 2)));
    ww(r, r->a[0], lo(r, 5));
    r->a[0] += 8;
    carry = lo(r, 2) == 0xFFFF;               // addq.w #1,d2: the last X
    setw(r, 2, (uint16_t) (lo(r, 2) + 1));
  } while(dbra(r, 7));
  setw(r, 2, 0xFF);
  // move.w #$ff,d2 last: N, Z, V and C clear; X from the last addq.
  r->sr = (uint16_t) ((r->sr & ~0x1Fu) | (carry ? SR_X : 0));
}

static void scrollsFor(Md* md, bool p2) {
  Regs r;
  r.md = md;
  for(int i = 0; i < 8; i++) { r.d[i] = md->cpu.d[i]; r.a[i] = md->cpu.a[i]; }
  r.sr = md->cpu.sr;
  // The far scroll: an eighth, rounded toward zero.
  setw(&r, 0, rw(&r, A3(&r, p2 ? -0x6662 : -0x6ABA)));
  if(lo(&r, 0) & 0x8000) setw(&r, 0, (uint16_t) -(uint16_t) ((uint16_t) -lo(&r, 0) >> 3));
  else setw(&r, 0, (uint16_t) (lo(&r, 0) >> 3));
  setw(&r, 0, (uint16_t) (lo(&r, 0) - rw(&r, A3(&r, -0x606C))));
  // The near scroll, shifted by the car data's count.
  setw(&r, 6, 0);
  r.a[0] = md_read32(md, A3(&r, -0x5FEC));
  setw(&r, 6, md_read8(md, (r.a[0] + 0x20) & 0xFFFFFFu));
  setw(&r, 7, rw(&r, A3(&r, p2 ? -0x6660 : -0x6AB8)));
  unsigned c = lo(&r, 6);
  if(md_read8(md, A3(&r, -0x5FF3)) != 0) setw(&r, 7, asrw(lo(&r, 7), c));
  else if(lo(&r, 7) & 0x8000) setw(&r, 7, (uint16_t) -(uint16_t) lsrw((uint16_t) -lo(&r, 7), c));
  else setw(&r, 7, lsrw(lo(&r, 7), c));
  setw(&r, 7, (uint16_t) (lo(&r, 7) - rw(&r, A3(&r, -0x606E))));
  r.a[1] = md_read32(md, A3(&r, p2 ? -0x660A : -0x6A62));
  r.a[0] = md_read32(md, A3(&r, -0x60EE)) + (p2 ? 0x370 : 0x38);
  r.a[2] = A3(&r, p2 ? -0x4A00 : -0x4B9C);
  r.d[2] = p2 ? 0x6F : 8;                                   // moveq
  setw(&r, 3, (uint16_t) (0x70 - lo(&r, 2)));
  setw(&r, 6, rw(&r, A3(&r, p2 ? -0x664A : -0x6AA2)));
  sky(&r);
  // $8708 / $8726
  setw(&r, 0, rw(&r, A3(&r, p2 ? -0x664A : -0x6AA2)));
  setw(&r, 2, (uint16_t) (lo(&r, 0) + (p2 ? 0x6F : 8)));
  setw(&r, 4, rw(&r, A3(&r, p2 ? -0x6666 : -0x6ABE)));
  r.a[0] = md_read32(md, A3(&r, -0x60EE)) + (p2 ? 0x372 : 0x3A);
  r.a[1] = A3(&r, p2 ? -0x4A02 : -0x4B9E);
  r.a[4] = A3(&r, p2 ? -0x77B4 : -0x7DB4);
  road(&r);
  for(int i = 0; i < 8; i++) { md->cpu.d[i] = r.d[i]; md->cpu.a[i] = r.a[i]; }
  md->cpu.sr = r.sr;
}

void md_port_scrollsP1(Md* md) { scrollsFor(md, false); }
void md_port_scrollsP2(Md* md) { scrollsFor(md, true); }
