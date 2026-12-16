// The Mega Drive Top Gear 2's road stripes, translated from its 68000 code (see md_port.h).
//
// $79D6 (player 1; $7A10 is player 2's, which first clears 440 bytes below -$22E6): for each
// line from the horizon (-$6AA2) down to the last (-$6C4C), which of the road's stripe patterns
// the line shows, picked from a byte table ($FF8EBC, 4 bytes for each entry of the track's
// list at -$54BE) by the line's distance (-$7DAA, 6 bytes a line) plus the car's position
// (-$6AC2). Each pattern writes:
// - a word at -$2490 (2 a line): the pattern's sideways shift ($90, -$90, 0, $48, -$48);
// - in the table at -$60EE+$38 (8 a line) the line's counter, and for some patterns moves the
//   line's source row: +$90, or halfway toward the counter plus $120 or $168.
// Bit 3 or 4 of the car's flags (byte 3 of *-$5FEC) select two other pattern tables, where
// lines whose distance reaches $1100 (bit 3) or $A00 (bit 4) take the shifted patterns.
//
// The original jumps through each table with move.l / rts, so the last target stays on the
// stack below the return address; that is kept too. Every register and flag ends as the
// original leaves them.

#include "../md_port.h"
#include "port.h"

enum { P90, PF70, P00_168, P48_120, PB8_168 };

// Bit 3 / 4 off: the 16 entries at $7B08, by kind and handler address.
static const uint8_t plainKind[16] = {PF70, P90, PF70, P00_168, PB8_168, P48_120, PB8_168, P48_120,
                                      PB8_168, P48_120, PF70, P90, PF70, P90, PF70, P90};
static const uint16_t plainAt[16] = {0x7BA4, 0x7B88, 0x7BA4, 0x7BEC, 0x7C3E, 0x7C14, 0x7C3E, 0x7C14,
                                     0x7C3E, 0x7C14, 0x7BA4, 0x7B88, 0x7BA4, 0x7B88, 0x7BA4, 0x7B88};
// Bit 3 ($7CE4) and bit 4 ($7E78): 8 reachable entries each.
static const uint8_t farKind[8] = {PF70, P90, PF70, P90, PB8_168, P48_120, PB8_168, P48_120};
static const uint16_t bit3At[8] = {0x7D84, 0x7D64, 0x7D84, 0x7D64, 0x7DD2, 0x7DA8, 0x7DD2, 0x7DA8};
static const uint16_t bit4At[8] = {0x7F18, 0x7EF8, 0x7F18, 0x7EF8, 0x7F66, 0x7F3C, 0x7F66, 0x7F3C};

static uint16_t lo16(uint32_t v) { return (uint16_t) v; }
static uint32_t setlo(uint32_t r, uint16_t v) { return (r & 0xFFFF0000u) | v; }
static uint32_t sx(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }

static void stripes(Md* md, bool p2) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  uint32_t a3 = a[3];
#define A3(o) ((a3 + (uint32_t) (o)) & 0xFFFFFFu)
  if(p2) {
    // $7A10: eleven movem.l of d0-d7/a0-a1 (all zero) below -$22E6.
    uint32_t end = A3(-0x22E6);
    for(uint32_t i = 1; i <= 440; i++) md_write8(md, (end - i) & 0xFFFFFFu, 0);
    for(int i = 0; i < 8; i++) d[i] = 0;
    a[0] = a[1] = 0;
  }
  d[1] = setlo(d[1], md_read16(md, A3(p2 ? -0x66D8 : -0x6B30)));
  d[2] = setlo(d[2], md_read16(md, A3(p2 ? -0x66CC : -0x6B24)));
  a[1] = md_read32(md, A3(-0x60EE)) + (p2 ? 0x370 : 0x38);
  a[2] = A3(p2 ? -0x77AA : -0x7DAA);
  d[0] = setlo(d[0], md_read16(md, A3(p2 ? -0x664A : -0x6AA2)));
  d[4] = setlo(d[4], p2 ? 1 : 0x68);
  d[5] = md_read32(md, A3(p2 ? -0x666A : -0x6AC2));
  d[6] = setlo(d[6], md_read16(md, A3(-0x6C4C)));
  d[7] = setlo(d[7], p2 ? 0x6E : 7);
  a[4] = A3(p2 ? -0x23C2 : -0x2490);
  d[3] = setlo(d[3], 0);                               // both of $7A02's ways clear d3
  a[0] = md_read32(md, A3(-0x5FEC));
  uint8_t flags = md_read8(md, (a[0] + 3) & 0xFFFFFFu);
  int mode = (flags & 8) ? 1 : (flags & 0x10) ? 2 : 0;

  uint16_t h = lo16(d[0]);
  uint16_t first = (uint16_t) (lo16(d[7]) + h);        // add.w d0,d7, pushed
  uint32_t sp = a[7];
  md_write16(md, (sp - 2) & 0xFFFFFFu, first);
  uint16_t entry = (uint16_t) (d[5] >> 16);
  d[2] = setlo(d[2], h);
  uint16_t twice = (uint16_t) (h * 2);
  a[4] += sx(twice);
  a[2] += sx(twice);
  a[2] += sx((uint16_t) (twice * 2));
  a[1] += sx((uint16_t) (twice * 4));
  d[0] = setlo(d[0], (uint16_t) (twice * 4));
  uint8_t which = md_read8(md, (A3(-0x54BE) + sx(entry)) & 0xFFFFFFu);
  a[0] = 0x00FF8EBCu + (uint32_t) which * 4;
  uint32_t car = d[5];
  uint16_t r = lo16(d[5]);
  r = (uint16_t) ((r >> 4) | (r << 12));               // ror.w #4
  d[5] = setlo(d[5], r & 0x3FF);
  uint32_t shifted = car << 2;
  uint16_t phase = (uint16_t) ((shifted >> 16) & 3);
  d[1] = setlo(d[1], phase);
  d[4] = setlo(d[4], (uint16_t) (lo16(d[4]) - h));
  if(mode) d[3] = 0;                                   // swap d3 / clr.w d3 (d3 was $xxxx0000)
  d[7] = ((shifted & 0xFFFF) << 16) | first;

  uint16_t far = mode == 1 ? 0x1100 : 0xA00;
  uint16_t step = lo16(d[5]);
  uint32_t target = 0;
  do {
    uint16_t dist = md_read16(md, a[2] & 0xFFFFFFu);
    bool farLine = mode && (int16_t) dist >= (int16_t) far;
    if(mode) d[3] = farLine ? 0xFF : 0;                // sge.b d3 (d3's top word stays 0)
    uint16_t v = (uint16_t) (dist + step);
    if(v & 0x8000) v = 0x7FFF;
    unsigned idx = (unsigned) (v >> 10) + phase;
    uint8_t b = md_read8(md, (a[0] + idx) & 0xFFFFFFu);
    int kind;
    if(mode == 0) {
      b &= 0xF;
      kind = plainKind[b];
      target = plainAt[b];
    } else {
      b &= 7;
      kind = farKind[b];
      target = mode == 1 ? bit3At[b] : bit4At[b];
      if(farLine) kind = kind == P90 ? P48_120 : kind == PF70 ? PB8_168 : kind;
    }
    d[0] = target;
    uint16_t line = lo16(d[4]);
    uint32_t a1 = a[1] & 0xFFFFFFu;
    static const uint16_t shift[] = {0x90, 0xFF70, 0, 0x48, 0xFFB8};
    md_write16(md, a[4] & 0xFFFFFFu, shift[kind]);
    a[4] += 2;
    md_write16(md, a1, line);
    if(kind == PF70) {
      md_write16(md, (a1 + 2) & 0xFFFFFFu, (uint16_t) (md_read16(md, (a1 + 2) & 0xFFFFFFu) + 0x90));
    } else if(kind != P90) {
      uint16_t row = (uint16_t) (md_read16(md, (a1 + 2) & 0xFFFFFFu) + lo16(d[7]));
      row = (uint16_t) ((row >> 1) - lo16(d[7]) + (kind == P48_120 ? 0x120 : 0x168));
      md_write16(md, (a1 + 2) & 0xFFFFFFu, row);
      d[0] = row;                                      // the move.l left d0's top word 0
    }
    d[4] = setlo(d[4], (uint16_t) (line - 1));
    a[1] += 8;
    a[2] += 6;
    d[7] = setlo(d[7], (uint16_t) (lo16(d[7]) + 1));
    d[2] = setlo(d[2], (uint16_t) (lo16(d[2]) + 1));
  } while(lo16(d[2]) != lo16(d[6]));
  md_write32(md, (sp - 4) & 0xFFFFFFu, target);        // the last move.l d0,-(a7)
  // cmp.w d6,d2 equal: Z set, N V C clear; X from the last addq.w #1,d2.
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | 0x04 | (lo16(d[2]) == 0 ? 0x10 : 0));
#undef A3
}

void md_port_stripesP1(Md* md) { stripes(md, false); }
void md_port_stripesP2(Md* md) { stripes(md, true); }
