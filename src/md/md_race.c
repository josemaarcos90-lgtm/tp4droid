// C translations of the Mega Drive Top Gear 2's race object drawing routines.
//
// md_race_extraSprites is what the app uses: the same loop and adder, run beside the
// original as an observer, for the sprites a wider screen shows. md_race_objectLoop is the
// full translation that replaces the 68000 loop (checked by tools/md/md_c_verify).
//
// The first translation replaces the 68000 loop at $00B5D8 and the sprite adder
// at $00B6F0. The loop runs in the original every time the game draws an object
// group; the adder walks the shape records and writes OAM entries into the RAM
// sprite area. The translation keeps the same registers, reads and writes,
// including the movem stack traffic, so the state at $00B634 is the one the
// original code would leave. Only the horizontal screen limit is variable:
// margin extra pixels are allowed on both sides when the widescreen mode is on.

#include "md_race.h"
#include "md_port.h"

#include <stdint.h>
#include <string.h>

// 68000-style register helpers: word operations keep the upper half of a D
// register, as the 68000 does.
static uint16_t lo(uint32_t v) { return (uint16_t) v; }
static uint32_t setLo(uint32_t v, uint16_t w) { return (v & 0xFFFF0000u) | w; }

static uint16_t r16(Md* md, uint32_t a) { return md_read16(md, a); }
static uint8_t r8(Md* md, uint32_t a) { return md_read8(md, a); }
static uint32_t r32(Md* md, uint32_t a) { return ((uint32_t) r16(md, a) << 16) | r16(md, a + 2); }
static void w16(Md* md, uint32_t a, uint16_t v) { md_write16(md, a, v); }

// A MOVEM push/pop pair writes its registers to the stack even after they are
// restored; the game's RAM is compared against the original, so the C version
// leaves the same stack words behind.
static void push32(Md* md, uint32_t* sp, uint32_t v) {
  *sp -= 4;
  w16(md, *sp, (uint16_t) (v >> 16));
  w16(md, *sp + 2, (uint16_t) v);
}

static uint32_t pop32(Md* md, uint32_t* sp) {
  uint32_t v = r32(md, *sp);
  *sp += 4;
  return v;
}

// The X flag of add.w / sub.w (the carry or borrow), as the callers of $B314 get it back.
static bool addX(uint16_t a, uint16_t b) { return (uint32_t) a + b > 0xFFFF; }
static bool subX(uint16_t a, uint16_t b) { return b > a; }

// $00B6F0: add the sprite group at a1, count-1 in d7. Each record is eight
// bytes: y offset, size, tile word, x offset. The routine saves d1-d2/d6/a1
// around every sprite record and advances the restored a1 by eight.
static void addSprites(Md* md, uint32_t a3, uint32_t* sp,
                       uint32_t d1In, uint32_t d2In, uint32_t d6In,
                       uint32_t d7In, uint32_t a1In,
                       uint32_t d0In, uint32_t d3In, uint32_t d4In,
                       uint16_t xRight, uint16_t xLeft,
                       uint32_t* d0Out, uint32_t* d3Out, uint32_t* d4Out,
                       uint32_t* d7Out, uint32_t* a1Out, bool* x) {
  // The bottom of the screen moves down with a taller picture; a hill's crest doesn't.
  uint16_t yLimit = r16(md, a3 - 0x6BD2);
  if((int16_t) yLimit >= 198) yLimit = (uint16_t) (yLimit + md_port_view.bottom);
  const uint16_t yClip = r16(md, a3 - 0x6022);
  const uint16_t yOffset = r16(md, a3 - 0x5FB6);
  const bool clipped = r8(md, a3 - 0x6120) != 0;
  const uint16_t tileFlags = r16(md, a3 - 0x60BA);

  uint32_t d0 = d0In, d1 = d1In, d2 = d2In, d3 = d3In, d4 = d4In, d6 = d6In, d7 = d7In;
  uint32_t a1 = a1In;
  for(;;) {
    // movem.l d1-d2/d6/a1,-(a7): the predecrement form stores a1, d6, d2, d1.
    push32(md, sp, a1);
    push32(md, sp, d6);
    push32(md, sp, d2);
    push32(md, sp, d1);

    // $00B6F4: vertical offset and clipping.
    *x = addX(lo(d2), r16(md, a1));
    d2 = setLo(d2, (uint16_t) (lo(d2) + r16(md, a1)));
    a1 += 2;
    if((int16_t) lo(d2) >= (int16_t) yLimit) goto endSprite;
    d4 = setLo(d4, r16(md, a1));    // size word
    a1 += 2;
    d3 = setLo(d3, lo(d4));
    d3 = setLo(d3, (uint16_t) (lo(d3) & 0x00FF));
    *x = addX(lo(d3), lo(d2));
    d3 = setLo(d3, (uint16_t) (lo(d3) + lo(d2)));
    if((int16_t) lo(d3) >= (int16_t) yLimit) goto endSprite;
    d3 = setLo(d3, lo(d4));
    d3 = setLo(d3, (uint16_t) (lo(d3) & 0xFF00));
    *x = false;                     // lsr.w #6 of $xx00: bit 5 out
    d3 = setLo(d3, (uint16_t) (lo(d3) >> 6));
    d3 = setLo(d3, (uint16_t) (lo(d3) & 0x00FC));
    // The table gives the y offset in the low word and the height in the high
    // word, for the size in the record.
    d3 = r32(md, 0xB6B0u + (uint32_t) (int16_t) lo(d3));
    *x = addX(lo(d3), lo(d2));
    d3 = setLo(d3, (uint16_t) (lo(d3) + lo(d2)));
    if((int16_t) lo(d3) <= (int16_t) yClip) goto endSprite;
    d3 = (d3 << 16) | (d3 >> 16);

    // btst.b #$b,d6: a data register bit operation is a long operation on this
    // 68000 (the manual and the machine agree), so this is bit 11, the tile's
    // horizontal flip bit.
    if((lo(d6) & 0x0800u) != 0) {
      d1 = setLo(d1, (uint16_t) (lo(d1) - r16(md, a1 + 2)));
      *x = subX(lo(d1), lo(d3));
      d1 = setLo(d1, (uint16_t) (lo(d1) - lo(d3)));
    } else {
      *x = addX(lo(d1), r16(md, a1 + 2));
      d1 = setLo(d1, (uint16_t) (lo(d1) + r16(md, a1 + 2)));
    }
    if((int16_t) lo(d1) >= (int16_t) xRight) goto endSprite;
    *x = addX(lo(d3), lo(d1));
    d3 = setLo(d3, (uint16_t) (lo(d3) + lo(d1)));
    if((int16_t) lo(d3) <= (int16_t) xLeft) goto endSprite;

    d1 = setLo(d1, (uint16_t) (lo(d1) + 0x80));
    d2 = setLo(d2, (uint16_t) (lo(d2) + yOffset));
    d0 = setLo(d0, r16(md, a1));    // tile word
    a1 += 2;
    d3 = setLo(d3, lo(d0));
    d3 = setLo(d3, (uint16_t) (lo(d3) & 0x1800));
    d6 = setLo(d6, (uint16_t) (lo(d6) ^ lo(d3)));
    d0 = setLo(d0, (uint16_t) (lo(d0) & 0x07FF));
    *x = addX(lo(d6), lo(d0));
    d6 = setLo(d6, (uint16_t) (lo(d6) + lo(d0)));
    // bset.b #$f,d6: a data register bit operation is a long operation, so
    // this sets bit 15, the tile's priority bit.
    if(clipped) d6 = setLo(d6, (uint16_t) (lo(d6) | 0x8000));
    d6 = setLo(d6, (uint16_t) (lo(d6) | tileFlags));

    // The sprite list grows down from the end of the RAM buffer.
    uint32_t a2 = r32(md, a3 - 0x60F2);
    d3 = setLo(d3, r16(md, a3 - 0x6130));
    const uint16_t floor = r16(md, a3 - 0x612A);
    if((int16_t) lo(d3) <= (int16_t) floor) goto endSprite;
    d0 = setLo(d0, lo(d3));
    *x = (lo(d0) & 0x2000) != 0;    // asl.w #3: bit 13 out last
    d0 = setLo(d0, (uint16_t) (lo(d0) << 3));
    a2 += (uint32_t) (int32_t) (int16_t) lo(d0);
    d4 = setLo(d4, (uint16_t) (lo(d4) & 0xFF00));
    a2 -= 2; w16(md, a2, lo(d1));
    a2 -= 2; w16(md, a2, lo(d6));
    a2 -= 2; w16(md, a2, lo(d4));
    a2 -= 2; w16(md, a2, lo(d2));
    *x = lo(d3) == 0;
    d3 = setLo(d3, (uint16_t) (lo(d3) - 1));
    if((int16_t) lo(d3) < (int16_t) floor) goto endSprite;
    w16(md, a3 - 0x6130, lo(d3));
    *x = r16(md, a3 - 0x5FBA) == 0xFFFF;
    w16(md, a3 - 0x5FBA, (uint16_t) (r16(md, a3 - 0x5FBA) + 1));

  endSprite:
    // movem.l (a7)+,d1-d2/d6/a1
    d1 = pop32(md, sp);
    d2 = pop32(md, sp);
    d6 = pop32(md, sp);
    a1 = pop32(md, sp);
    a1 += 8;
    d7 = setLo(d7, (uint16_t) (lo(d7) - 1));
    if(lo(d7) != 0xFFFF) continue;
    break;
  }
  *d0Out = d0;
  *d3Out = d3;
  *d4Out = d4;
  *d7Out = d7;
  *a1Out = a1;
}

// $00B5D8: the loop that walks the object stream at a0, reads the shape
// descriptor at a2 and calls the sprite adder. The 68000 exits to $00B634
// either at the $8888 terminator or at one of the three horizontal/vertical
// clipping branches.
void md_race_objectLoop(Md* md, int margin) {
  if(margin < 0) margin = 0;
  if(md_port_watch) {   // as if the 68000 were at the loop's entry
    uint32_t pc = md->cpu.pc;
    md->cpu.pc = 0x00B5D8;
    md_port_watch(md);
    md->cpu.pc = pc;
  }
  M68k* cpu = &md->cpu;
  const uint32_t a3 = cpu->a[3];
  const uint16_t mode = r16(md, a3 - 0x6B90);
  const int16_t rightLimit = (int16_t) (0x100 + margin);
  const int16_t leftLimit = (int16_t) (-margin);
  // The adder's own clipping variables, widened by the same margin.
  const uint16_t adderRight = (uint16_t) (r16(md, a3 - 0x6028) + margin);
  const uint16_t adderLeft = (uint16_t) (r16(md, a3 - 0x6026) - margin);

  const uint32_t d1Saved = cpu->d[1], d2Saved = cpu->d[2];
  const uint32_t a2Base = cpu->a[2];
  const uint32_t d5 = cpu->d[5];
  uint32_t d0 = cpu->d[0], d3 = cpu->d[3], d4 = cpu->d[4], d6 = cpu->d[6], d7 = cpu->d[7];
  uint32_t a0 = cpu->a[0], a1 = cpu->a[1];
  uint32_t sp = cpu->a[7];
  bool x = (cpu->sr & 0x10) != 0;   // the X flag, which $B314's callers get back

  for(;;) {
    // movem.l d1-d2/a2,-(a7)
    push32(md, &sp, a2Base);
    push32(md, &sp, d2Saved);
    push32(md, &sp, d1Saved);

    // Group index, shape descriptor and the sprite data pointer.
    d7 = setLo(d7, r16(md, a0));
    a0 += 2;
    a1 = a2Base + 8 + (uint32_t) (int32_t) (int16_t) lo(d7);
    d7 = setLo(d7, r16(md, a1));
    a1 += 2;
    const uint32_t shapeOffset = r32(md, a1);
    a1 += 4;
    a1 = a2Base + shapeOffset;

    x = addX(lo(d1Saved), 0x80);
    uint32_t d1 = setLo(d1Saved, (uint16_t) (lo(d1Saved) + 0x80));
    uint32_t d2 = d2Saved;
    d3 = setLo(d3, lo(d1));
    d6 = setLo(d6, r16(md, a0));    // width
    a0 += 2;
    if(mode != 0xFD66) {
      x = subX(lo(d3), lo(d6));
      d3 = setLo(d3, (uint16_t) (lo(d3) - lo(d6)));
    }
    if((int16_t) lo(d3) >= rightLimit) goto cull;
    d3 = setLo(d3, (uint16_t) (lo(d3) + lo(d6)));
    x = addX(lo(d3), lo(d6));
    d3 = setLo(d3, (uint16_t) (lo(d3) + lo(d6)));
    if((int16_t) lo(d3) < leftLimit) goto cull;
    d4 = setLo(d4, r16(md, a0));    // height
    a0 += 2;
    if((int16_t) lo(d2) <= 0) goto cull;
    if(mode != 0xFD66) {
      if((r8(md, a0) & 0x08) != 0) {
        x = addX(lo(d1), lo(d6));
        d1 = setLo(d1, (uint16_t) (lo(d1) + lo(d6)));
      } else {
        x = subX(lo(d1), lo(d6));
        d1 = setLo(d1, (uint16_t) (lo(d1) - lo(d6)));
      }
    }
    x = subX(lo(d2), lo(d4));
    d2 = setLo(d2, (uint16_t) (lo(d2) - lo(d4)));
    d6 = setLo(d6, r16(md, a0));    // tile word
    a0 += 2;
    d6 = setLo(d6, (uint16_t) (lo(d6) | lo(d5)));
    x = lo(d7) == 0;
    d7 = setLo(d7, (uint16_t) (lo(d7) - 1));

    // The original bsr.w at $00B626.
    push32(md, &sp, 0xB62A);
    addSprites(md, a3, &sp, d1, d2, d6, d7, a1, d0, d3, d4, adderRight, adderLeft,
               &d0, &d3, &d4, &d7, &a1, &x);
    (void) pop32(md, &sp);    // rts of the adder

    // movem.l (a7)+,d1-d2/a2
    (void) pop32(md, &sp);
    (void) pop32(md, &sp);
    (void) pop32(md, &sp);
    d1 = d1Saved;
    d2 = d2Saved;
    const uint16_t term = r16(md, a0);
    a0 += 2;
    if(term != 0x8888) continue;
    break;

  cull:
    (void) pop32(md, &sp);
    (void) pop32(md, &sp);
    (void) pop32(md, &sp);
    break;
  }

  cpu->d[0] = d0;
  cpu->d[1] = d1Saved;
  cpu->d[2] = d2Saved;
  cpu->d[3] = d3;
  cpu->d[4] = d4;
  cpu->d[5] = d5;
  cpu->d[6] = d6;
  cpu->d[7] = d7;
  cpu->a[0] = a0;
  cpu->a[1] = a1;
  cpu->a[2] = a2Base;
  cpu->a[7] = sp;
  cpu->pc = 0xB634;
  cpu->sr = (uint16_t) ((cpu->sr & ~0x10u) | (x ? 0x10u : 0));
}

// ---------------------------------------------------------------------------------------
// The observer. Reads only: RAM, ROM and the CPU registers.

static uint16_t peek16(const Md* md, uint32_t a) {
  a &= 0xFFFFFF;
  if(a >= 0xFF0000) return (uint16_t) (md->ram[a & 0xFFFF] << 8 | md->ram[(a + 1) & 0xFFFF]);
  if(a + 1 < md->romSize) return (uint16_t) (md->rom[a] << 8 | md->rom[a + 1]);
  return 0;
}

static uint8_t peek8(const Md* md, uint32_t a) {
  a &= 0xFFFFFF;
  if(a >= 0xFF0000) return md->ram[a & 0xFFFF];
  return a < md->romSize ? md->rom[a] : 0;
}

static uint32_t peek32(const Md* md, uint32_t a) {
  return (uint32_t) peek16(md, a) << 16 | peek16(md, a + 2);
}

// The sprite adder's bottom limit when nothing hides the road ($FF1836).
enum { kScreenBottom = 198 };

typedef struct {
  const Md* md;
  uint32_t a3;
  int margin, top, bottom;
  uint16_t (*out)[4];
  int max, count;
  int16_t* ground;
  int16_t stands;
} Extras;

// $00B6F0 for one group, as the observer: every sprite record is checked against the wide
// limits and against the original ones; it is listed when only the wide screen shows it.
// `shown` is whether the original loop got this far (it stops at the first object it culls).
static void extraGroup(Extras* e, int16_t d1, int16_t d2, uint16_t d6, int count, uint32_t a1,
                       bool shown) {
  const Md* md = e->md;
  const uint32_t a3 = e->a3;
  const int16_t yLimit = (int16_t) peek16(md, a3 - 0x6BD2);
  const int16_t yClip = (int16_t) peek16(md, a3 - 0x6022);
  const uint16_t yOffset = peek16(md, a3 - 0x5FB6);
  const bool clipped = peek8(md, a3 - 0x6120) != 0;
  const uint16_t tileFlags = peek16(md, a3 - 0x60BA);
  const int16_t right = (int16_t) peek16(md, a3 - 0x6028);
  const int16_t left = (int16_t) peek16(md, a3 - 0x6026);
  // The limit is the bottom of the screen (198) or, on a hill, the crest: the road hides
  // what is past it. Only the screen's bottom moves down at full height.
  const int16_t yWide = (int16_t) (yLimit + (yLimit >= kScreenBottom ? e->bottom : 0));
  for(int n = 0; n <= count; n++, a1 += 8) {
    int16_t y = (int16_t) (d2 + (int16_t) peek16(md, a1));
    if(y >= yWide) continue;
    uint16_t size = peek16(md, a1 + 2);
    bool yShown = y < yLimit && (int16_t) ((size & 0xFF) + y) < yLimit;
    if((int16_t) ((size & 0xFF) + y) >= yWide) continue;
    uint32_t t = peek32(md, 0xB6B0u + (uint32_t) ((size & 0xFF00) >> 6 & 0xFC));
    if((int16_t) ((uint16_t) t + y) <= yClip - e->top) continue;
    yShown = yShown && (int16_t) ((uint16_t) t + y) > yClip;
    int16_t w = (int16_t) (t >> 16);  // the width, from the table's high word
    int16_t x = (d6 & 0x0800) ? (int16_t) (d1 - (int16_t) peek16(md, a1 + 6) - w)
                              : (int16_t) (d1 + (int16_t) peek16(md, a1 + 6));
    int16_t xEnd = (int16_t) (x + w);
    if(x >= right + e->margin || xEnd <= left - e->margin) continue;  // not even on the wide screen
    // Nothing inside the original screen: what the original draws there it draws, and what
    // it leaves out (everything after the object its loop stops at, things behind a hill
    // included) stays out.
    (void) shown;
    bool own = yShown && x < right && xEnd > left;
    if(own && e->ground == NULL) continue;
    uint16_t word = peek16(md, a1 + 4);
    uint16_t tile = (uint16_t) ((d6 ^ (word & 0x1800)) + (word & 0x07FF));
    if(clipped) tile |= 0x8000;
    tile |= tileFlags;
    if(e->count < e->max) {
      if(e->ground) e->ground[e->count] = (int16_t) (e->stands + yOffset - 128);
      uint16_t* o = e->out[e->count++];
      o[0] = (uint16_t) (y + yOffset);
      o[1] = (uint16_t) (size & 0xFF00);
      o[2] = tile;
      o[3] = (uint16_t) ((x + 0x80) & 0x1FF);
      if(yOffset >= 128 + MD_VIEW2_TOP) o[3] |= MD_EXTRA_VIEW2;
      if(own) o[3] |= MD_EXTRA_SHOWN;
    }
  }
}

int md_race_extraSprites(const Md* md, int margin, int top, int bottom, uint16_t (*out)[4], int16_t* ground, int max) {
  if(margin <= 0 && bottom <= 0 && top <= 0 && ground == NULL) return 0;
  if(top < 0) top = 0;
  if(margin < 0) margin = 0;
  if(bottom < 0) bottom = 0;
  const M68k* cpu = &md->cpu;
  Extras e = {md, cpu->a[3], margin, top, bottom, out, max, 0, ground, (int16_t) cpu->d[2]};
  const uint16_t mode = peek16(md, e.a3 - 0x6B90);
  const uint32_t a2 = cpu->a[2];
  const int16_t d1Saved = (int16_t) cpu->d[1], d2 = (int16_t) cpu->d[2];
  const uint16_t d5 = (uint16_t) cpu->d[5];
  uint32_t a0 = cpu->a[0];
  bool shown = true;  // the original loop is still going
  for(int guard = 0; guard < 256; guard++) {
    uint16_t group = peek16(md, a0);
    a0 += 2;
    uint32_t a1 = a2 + 8 + (uint32_t) (int32_t) (int16_t) group;
    int count = (int16_t) peek16(md, a1) - 1;  // the adder's d7: records - 1
    a1 = a2 + peek32(md, a1 + 2);
    int16_t d1 = (int16_t) (d1Saved + 0x80);
    int16_t width = (int16_t) peek16(md, a0);
    a0 += 2;
    int16_t x = mode != 0xFD66 ? (int16_t) (d1 - width) : d1;
    if(x >= 0x100 + margin) break;
    bool cullRight = x >= 0x100;
    x = (int16_t) (x + 2 * width);
    if(x < -margin) break;
    bool cullLeft = x < 0;
    int16_t height = (int16_t) peek16(md, a0);
    a0 += 2;
    if(d2 <= 0) break;
    if(cullRight || cullLeft) shown = false;  // the original stops here
    if(mode != 0xFD66) d1 = (peek8(md, a0) & 0x08) ? (int16_t) (d1 + width) : (int16_t) (d1 - width);
    uint16_t d6 = (uint16_t) (peek16(md, a0) | d5);
    a0 += 2;
    extraGroup(&e, d1, (int16_t) (d2 - height), d6, count, a1, shown);
    if(peek16(md, a0) == 0x8888) break;
    a0 += 2;
  }
  return e.count;
}
