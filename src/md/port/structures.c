// The Mega Drive Top Gear 2's overhead structures and tunnels, translated from its 68000 code
// (see md_port.h).
//
// A structure over the road (a bridge, a gantry) is drawn on the road's own lines: on each
// line it covers, the road's scroll (-$611A, 8 bytes a line), its horizontal offset (-$6116,
// 4 a line) and the line's flag (-$249E) change, and its tiles are built in RAM ($300 bytes
// into -$602E's buffer) for the frame's DMA.
// - $C3C4 (the road objects' type $F9) notes where one starts ($C9B6: -$6040, -$603E).
// - $C404 (type $F8) draws one with its sides; when no $F9 came first, $CBAE a plain one.
// - $C3E2, after the objects, draws the one $C3C4 noted ($CA42).
// - $C180 and $C660 build their tiles: a row of tile numbers from $A186 and the patterns.
// A tunnel: $9612 (from $977C when -$604A bit 2 is set) finds the tunnel's walls among the
// ten track entries ahead and where its mouth is; $C2E2 and $C380 ($C366 for player 2) put
// the mouth on the road's lines. $B7C0 notes the frame's lowest sprite or, from $B7CE,
// closes the sprite list with it.
//
// Written instruction by instruction: every register, flag and byte ends as the original
// leaves it (the stack below the entry is the original's scratch and not written here).

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])

// move / add / sub / shifts on a data register's word, with the instruction's flags.
static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void aw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], addw(md, W(r), v)); }
static void sw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], subw(md, W(r), v)); }
static void lsr_(Md* md, int r, int n) { D[r] = setlo(D[r], lsrw(md, W(r), n)); }
static void lsl_(Md* md, int r, int n) { D[r] = setlo(D[r], lslw(md, W(r), n)); }
static void neg_(Md* md, int r) { D[r] = setlo(D[r], negw(md, W(r))); }
static void andw(Md* md, int r, uint16_t m) { mw(md, r, (uint16_t) (W(r) & m)); }
static void swp(Md* md, int r) { D[r] = swapl(md, D[r]); }
static void cw(Md* md, int r, uint16_t v) { cmpw(md, W(r), v); }     // cmp.w v,Dr
static void tw(Md* md, uint16_t v) { nzw(md, v); }
static bool dbra(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) (W(r) - 1)); return W(r) != 0xFFFF; }
// Stores, with move's flags.
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static uint16_t var(Md* md, int32_t off) { return var16(md, off); }
static void st(Md* md) { wb(md, A3(md, -0x6120), 0xFF); }           // st.b -$6120(a3)
static void bset(Md* md, int32_t off, int bit) {
  uint8_t v = rb(md, A3(md, off));
  btst(md, v, bit);
  wb(md, A3(md, off), (uint8_t) (v | (1 << bit)));
}

// movem.l d0-d7/a0-a2: what comes back at the end (flags untouched).
typedef struct { uint32_t d[8], a[3]; } Saved;
static Saved save(Md* md) {
  Saved s;
  for(int i = 0; i < 8; i++) s.d[i] = D[i];
  for(int i = 0; i < 3; i++) s.a[i] = A[i];
  return s;
}
static void restore(Md* md, const Saved* s) {
  for(int i = 0; i < 8; i++) D[i] = s->d[i];
  for(int i = 0; i < 3; i++) A[i] = s->a[i];
}

// $C442..$C456 (and $CA4C, $CBB2): the road's tables at line -$6112 - 1.
static void tables(Md* md) {
  mw(md, 7, var(md, -0x6112));
  mw(md, 4, W(7));
  sw(md, 4, 1);
  aw(md, 4, W(4));
  A[0] = A3(md, -0x249E) + sx(W(4));
  A[4] = rl(md, A3(md, -0x6116));
  A[1] = rl(md, A3(md, -0x611A));
}

// $C45A..$C4C8: the structure's width seen (d4's high word, -1 out of sight) and middle
// (d1) by its depth at var; d4 the first tile line, d0 its height. False when d0 < 0.
static bool spread(Md* md, int32_t depth) {
  mw(md, 0, var(md, depth));
  lsr_(md, 0, 4);
  mw(md, 4, W(0));
  lsr_(md, 0, 2);
  aw(md, 0, W(4));
  mw(md, 4, W(1));
  mw(md, 6, W(1));
  aw(md, 4, W(0));
  sw(md, 6, W(0));
  cw(md, 4, 0xFF80);
  if(lt(md)) goto out;
  cw(md, 6, 0x80);
  if(gt(md)) goto out;
  cw(md, 4, 0x80);
  if(lt(md)) goto left;
  mw(md, 4, 0x80);
  sw(md, 4, W(6));
  lsr_(md, 4, 1);
  mw(md, 1, 0x80);
  sw(md, 1, W(4));
  goto done;
left:
  cw(md, 6, 0xFF80);
  if(gt(md)) goto whole;
  aw(md, 4, 0x80);
  lsr_(md, 4, 1);
  mw(md, 1, W(4));
  sw(md, 1, 0x80);
  goto done;
out:
  mw(md, 4, 0xFFFF);
  goto done;
whole:
  mw(md, 4, W(0));
done:
  swp(md, 4);
  mw(md, 4, var(md, -0x602A));
  lsl_(md, 4, 2);
  mw(md, 3, W(4));
  aw(md, 4, W(4));
  aw(md, 4, W(3));
  aw(md, 4, 0x58);
  mw(md, 0, var(md, depth));
  lsr_(md, 0, 5);
  mw(md, 6, W(0));
  lsr_(md, 6, 1);
  aw(md, 0, W(6));
  return !mi(md);
}

// The count d0 of lines from d2 up, clipped to the lines above limit's, less one: false
// when none are left. d3 = d2 - d0 on entry.
static bool clipLines(Md* md, int32_t limit) {
  tw(md, W(3));
  if(!mi(md)) {
    cw(md, 3, var(md, limit));
    if(ge(md)) return false;
    cw(md, 2, var(md, limit));
    if(!lt(md)) {
      mw(md, 2, var(md, limit));
      sw(md, 2, 1);
      mw(md, 0, W(2));
      sw(md, 0, W(3));
    }
  } else {
    aw(md, 0, W(3));
    aw(md, 0, 1);
  }
  sw(md, 0, 1);
  return !mi(md);
}

// The tables moved to line d2.
static void toLine(Md* md) {
  mw(md, 3, W(2));
  aw(md, 3, W(3));
  A[0] += sx(W(3));
  aw(md, 3, W(3));
  A[4] += sx(W(3));
  aw(md, 3, W(3));
  A[1] += sx(W(3));
}

// $C5AA..$C60A (and $CCD8..$CD38): the beam's lines, d0/d3/d7 as pushed at $C4D2.
// False to end ($C65A).
static bool beam(Md* md) {
  mw(md, 4, 0x71);
  aw(md, 4, var(md, -0x602A));
  lsr_(md, 0, 1);
  mw(md, 6, W(0));
  lsr_(md, 6, 1);
  aw(md, 0, W(6));
  aw(md, 0, 1);
  mw(md, 2, W(3));
  if(mi(md)) return false;
  mw(md, 3, W(2));
  sw(md, 3, W(0));
  if(!mi(md)) {
    cw(md, 3, var(md, -0x6BD2));
    if(ge(md)) return false;
    cw(md, 2, var(md, -0x6BD2));
    if(!lt(md)) {
      mw(md, 2, var(md, -0x6BD2));
      sw(md, 2, 1);
      mw(md, 0, W(2));
      sw(md, 0, W(3));
    }
  } else {
    aw(md, 0, W(3));
    aw(md, 0, 1);
  }
  A[1] = rl(md, A3(md, -0x611A));
  mw(md, 3, W(2));
  lsl_(md, 3, 3);
  A[1] += sx(W(3));
  sw(md, 0, 1);
  if(!mi(md)) {
    mw(md, 5, W(2));
    aw(md, 5, W(7));
    sw(md, 4, W(5));
    st(md);
    do {
      pw(md, A[1], W(4));
      A[1] -= 8;
      sw(md, 2, 1);
      aw(md, 4, 1);
    } while(dbra(md, 0));
  }
  return true;
}

// $C630..$C656 (and $CD46..$CD6C): the beam's underside down to line d3.
static void underside(Md* md) {
  mw(md, 4, W(2));
  aw(md, 4, 1);
  if(mi(md)) mw(md, 4, 0);
  cw(md, 4, W(3));
  if(le(md)) return;
  mw(md, 0, W(4));
  sw(md, 0, W(3));
  sw(md, 0, 1);
  mw(md, 4, 0x73);
  mw(md, 5, W(2));
  aw(md, 5, W(7));
  sw(md, 4, W(5));
  st(md);
  do {
    pw(md, A[1], W(4));
    A[1] -= 8;
    aw(md, 4, 1);
  } while(dbra(md, 0));
}

// The tile patterns: d4 the plain one, a2 the edges' table, a0 the buffer + $300.
static void patterns(Md* md) {
  ml(md, 4, 0xBBBBBBBB);
  A[2] = 0xC0A0;
  A[0] = rl(md, A3(md, -0x602E));
  tw(md, var(md, -0x602A));
  if(eq(md)) {
    ml(md, 4, 0xAAAAAAAA);
    A[2] = 0xC030;
  }
  A[0] += 0x300;
}

// $C288 / $C28A, $C85C / $C864, $C96C / $C974: all the tiles plain.
static void plain(Md* md, bool three, bool empty) {
  if(empty) {
    ml(md, 4, 0);
    if(three) ml(md, 5, 0x55555555);
  }
  mw(md, 0, 0xA186);
  swp(md, 0);
  mw(md, 0, 0xA186);
  ml(md, 1, D[0]);
  ml(md, 2, D[0]);
  ml(md, 3, D[0]);
  A[0] += 0x80;
  pl(md, A[0], D[4]);
  if(three) {
    pl(md, A[0] + 4, D[4]);
    pl(md, A[0] + 8, D[5]);
  }
  for(int i = 0; i < 8; i++) {
    A[0] -= 16;
    for(int k = 0; k < 4; k++) wl(md, A[0] + 4 * (uint32_t) k, D[k]);
  }
}

// $C180: a plain structure's tiles, d4 its width seen.
static void plainTiles(Md* md) {
  mw(md, 0, W(4));
  if(eq(md)) return;
  patterns(md);
  tw(md, W(0));
  if(mi(md)) { plain(md, false, false); return; }
  cw(md, 0, 0x1FF);
  if(gt(md)) { plain(md, false, true); return; }
  A[1] = A[0] + 0x80;
  mw(md, 1, 0x20);
  mw(md, 2, W(0));
  mw(md, 3, 0xA186);
  lsr_(md, 0, 3);
  if(!eq(md)) {
    sw(md, 0, 1);
    mw(md, 5, 2);
    do {
      pw(md, A[0], W(5)); A[0] += 2;
      sw(md, 1, 1);
    } while(dbra(md, 0));
  }
  andw(md, 2, 7);
  if(!eq(md)) {
    sw(md, 2, 1);
    lsl_(md, 2, 2);
    pl(md, A[1], rl(md, A[2] + sx(W(2))));
    A[1] += 0xC;
    pw(md, A[0], W(3)); A[0] += 2;
    aw(md, 3, 1);
    sw(md, 1, 1);
    if(eq(md)) goto mirror;
  }
  pl(md, A[1], D[4]);
  A[1] += 0xC;
  sw(md, 1, 1);
  do {
    pw(md, A[0], W(3)); A[0] += 2;
  } while(dbra(md, 1));
mirror:
  A[1] = A[0];
  ml(md, 1, 0x08000800);
  for(int i = 0; i < 16; i++) {
    A[0] -= 4;
    ml(md, 0, rl(md, A[0]));
    ml(md, 0, D[0] ^ D[1]);
    swp(md, 0);
    pl(md, A[1], D[0]); A[1] += 4;
  }
}

// $C8A6: the tiles of a structure noted without sides (-$603E negative).
static void openTiles(Md* md) {
  uint32_t keep = A[4];
  patterns(md);
  ml(md, 5, D[4]);
  tw(md, W(0));
  if(mi(md)) { plain(md, true, false); A[4] = keep; return; }
  cw(md, 0, 0x1FF);
  if(gt(md)) { plain(md, true, true); A[4] = keep; return; }
  A[1] = A[0] + 0x80;
  A[4] = A[1];
  mw(md, 1, 0x20);
  mw(md, 2, W(0));
  mw(md, 3, 0xA186);
  lsr_(md, 0, 3);
  if(!eq(md)) {
    sw(md, 0, 1);
    do {
      pw(md, A[0], W(3)); A[0] += 2;
      A[4] -= 2; pw(md, A[4], W(3));
      sw(md, 1, 1);
    } while(dbra(md, 0));
    pl(md, A[1], 0);
    pl(md, A[1] + 4, 0x55555555);
    pl(md, A[1] + 8, 0x55555555);
    aw(md, 3, 1);
    A[1] += 0xC;
  }
  andw(md, 2, 7);
  if(!eq(md)) {
    sw(md, 2, 1);
    lsl_(md, 2, 2);
    uint32_t t = A[2] + sx(W(2));
    pl(md, A[1], rl(md, t));
    pl(md, A[1] + 4, rl(md, t + 0x1C));
    pl(md, A[1] + 8, rl(md, t + 0x1C));
    pw(md, A[0], W(3)); A[0] += 2;
    aw(md, 3, 1);
    A[1] += 0xC;
    pl(md, A[1], rl(md, t + 0x38));
    pl(md, A[1] + 4, rl(md, t + 0x54));
    pl(md, A[1] + 8, rl(md, t + 0x54));
    A[4] -= 2; pw(md, A[4], W(3));
    aw(md, 3, 1);
    A[1] += 0xC;
    sw(md, 1, 1);
    if(eq(md)) { A[4] = keep; return; }
  }
  pl(md, A[1], D[4]);
  pl(md, A[1] + 4, D[4]);
  pl(md, A[1] + 8, D[4]);
  A[1] += 0xC;
  sw(md, 1, 1);
  do {
    pw(md, A[0], W(3)); A[0] += 2;
    A[4] -= 2; pw(md, A[4], W(3));
  } while(dbra(md, 1));
  A[4] = keep;
}

// $C660: the tiles of a structure with sides (-$6040 where, -$603E how wide): the sides'
// mask at -$21E6, the beam at -$2266 (and + $200), merged, then each column's three longs
// into the buffer with a tile number per column (a column like the last shares its tile),
// the two halves of the numbers swapped.
static void sideTiles(Md* md) {
  mw(md, 0, W(4));
  if(eq(md)) return;
  tw(md, var(md, -0x603E));
  if(mi(md)) { openTiles(md); return; }
  uint32_t keep = A[4];
  patterns(md);
  ml(md, 5, D[4]);
  tw(md, W(0));
  if(mi(md)) { plain(md, true, false); A[4] = keep; return; }
  cw(md, 0, 0x1FF);
  if(gt(md)) { plain(md, true, true); A[4] = keep; return; }
  uint32_t buffer = A[0], pattern = D[4];
  A[0] = A3(md, -0x21E6);
  mw(md, 4, 0x3F);
  mw(md, 7, var(md, -0x6040));
  sw(md, 1, 0x80);
  sw(md, 7, W(1));
  aw(md, 7, 0x100);
  mw(md, 6, var(md, -0x603E));
  mw(md, 5, W(7));
  sw(md, 7, W(6));
  if(mi(md)) goto fill;
  cw(md, 7, 0x200);
  if(ge(md)) goto fill;
  aw(md, 5, W(6));
  if(mi(md)) goto fill;
  cw(md, 5, 0x200);
  if(ge(md)) goto fill;
  cw(md, 6, 4);
  if(lt(md)) goto fill;
  mw(md, 3, W(7));
  mw(md, 2, W(5));
  lsr_(md, 5, 3);
  lsr_(md, 7, 3);
  if(!eq(md)) {
    sw(md, 7, 1);
    ml(md, 1, 0x55555555);
    do {
      pl(md, A[0], D[1]); A[0] += 4;
      sw(md, 4, 1);
      sw(md, 5, 1);
    } while(dbra(md, 7));
  }
  andw(md, 3, 7);
  if(!eq(md)) {
    sw(md, 3, 1);
    lsl_(md, 3, 2);
    A[4] = 0xC164;
    pl(md, A[0], rl(md, A[4] + sx(W(3)))); A[0] += 4;
  } else {
    pl(md, A[0], 0); A[0] += 4;
  }
  sw(md, 4, 1);
  sw(md, 5, 1);
  if(!eq(md)) {
    sw(md, 5, 1);
    ml(md, 1, 0);
    do {
      pl(md, A[0], D[1]); A[0] += 4;
      sw(md, 4, 1);
    } while(dbra(md, 5));
  }
  andw(md, 2, 7);
  if(!eq(md)) {
    sw(md, 2, 1);
    lsl_(md, 2, 2);
    A[4] = 0xC110;
    pl(md, A[0], rl(md, A[4] + sx(W(2)))); A[0] += 4;
  } else {
    pl(md, A[0], 0x55555555); A[0] += 4;
  }
  sw(md, 4, 1);
  if(mi(md)) goto beams;
fill:
  ml(md, 1, 0x55555555);
  do {
    pl(md, A[0], D[1]); A[0] += 4;
  } while(dbra(md, 4));
beams:
  // $C74A: the beam, from the middle out.
  mw(md, 7, 0x1F);
  A[0] = A3(md, -0x2266);
  A[1] = A[0];
  mw(md, 1, W(0));
  lsr_(md, 0, 3);
  if(!eq(md)) {
    ml(md, 2, 0);
    ml(md, 3, 0x55555555);
    sw(md, 0, 1);
    do {
      pl(md, A[0] + 0x200, D[3]);
      pl(md, A[1] + 0x1FC, D[3]);
      pl(md, A[0], D[2]); A[0] += 4;
      A[1] -= 4; pl(md, A[1], D[2]);
      sw(md, 7, 1);
    } while(dbra(md, 0));
  }
  ml(md, 3, 0xFFFFFFFF);
  ml(md, 4, pattern);
  andw(md, 1, 7);
  if(!eq(md)) {
    sw(md, 1, 1);
    lsl_(md, 1, 2);
    pl(md, A[0] + 0x200, rl(md, A[2] + 0x1C + sx(W(1))));
    A[4] = 0xC12C;
    pl(md, A[0], rl(md, A[4] + sx(W(1)))); A[0] += 4;
    pl(md, A[1] + 0x1FC, rl(md, A[2] + 0x54 + sx(W(1))));
    A[4] = 0xC148;
    A[1] -= 4; pl(md, A[1], rl(md, A[4] + sx(W(1))));
  } else {
    pl(md, A[0] + 0x200, D[4]);
    pl(md, A[1] + 0x1FC, D[4]);
    pl(md, A[0], D[3]); A[0] += 4;
    A[1] -= 4; pl(md, A[1], D[3]);
  }
  sw(md, 7, 1);
  if(!mi(md)) {
    do {
      pl(md, A[0] + 0x200, D[4]);
      pl(md, A[1] + 0x1FC, D[4]);
      pl(md, A[0], D[3]); A[0] += 4;
      A[1] -= 4; pl(md, A[1], D[3]);
    } while(dbra(md, 7));
  }
  // $C7C2: the beam over the sides.
  mw(md, 7, 0x3F);
  A[0] = A3(md, -0x22E6);
  A[1] = A3(md, -0x21E6);
  do {
    ml(md, 0, rl(md, A[0]));
    ml(md, 1, D[0]);
    ml(md, 0, D[0] & D[4]);
    ml(md, 1, ~D[1]);
    ml(md, 1, D[1] & rl(md, A[1]));
    ml(md, 1, D[1] | D[0]);
    pl(md, A[0], D[0]); A[0] += 4;
    pl(md, A[1], D[1]); A[1] += 4;
  } while(dbra(md, 7));
  // $C7E2: into the buffer.
  A[0] = buffer;
  A[4] = A[0];
  A[1] = A[0] + 0x80;
  A[2] = A3(md, -0x22E6);
  mw(md, 7, 0x3E);
  ml(md, 0, rl(md, A[2]));
  ml(md, 1, rl(md, A[2] + 0x100));
  ml(md, 2, rl(md, A[2] + 0x200));
  pl(md, A[1], D[0]);
  pl(md, A[1] + 4, D[1]);
  pl(md, A[1] + 8, D[2]);
  A[1] += 0xC;
  mw(md, 3, 0xA186);
  pw(md, A[0], W(3)); A[0] += 2;
  A[2] += 4;
  do {
    ml(md, 4, rl(md, A[2]));
    ml(md, 5, rl(md, A[2] + 0x100));
    ml(md, 6, rl(md, A[2] + 0x200));
    cmpl(md, D[4], D[0]);
    bool same = eq(md);
    if(same) { cmpl(md, D[5], D[1]); same = eq(md); }
    if(same) { cmpl(md, D[6], D[2]); same = eq(md); }
    if(!same) {
      ml(md, 0, D[4]);
      ml(md, 1, D[5]);
      ml(md, 2, D[6]);
      pl(md, A[1], D[0]);
      pl(md, A[1] + 4, D[1]);
      pl(md, A[1] + 8, D[2]);
      A[1] += 0xC;
      aw(md, 3, 1);
    }
    pw(md, A[0], W(3)); A[0] += 2;
    A[2] += 4;
  } while(dbra(md, 7));
  A[0] = A[4] + 0x40;
  mw(md, 7, 0x1F);
  do {
    mw(md, 0, rw(md, A[4]));
    pw(md, A[4], rw(md, A[0])); A[4] += 2;
    pw(md, A[0], W(0)); A[0] += 2;
  } while(dbra(md, 7));
  A[4] = keep;
}

// One line of a structure: its scroll bent toward the middle where it would run past $120.
static void bend(Md* md) {
  mw(md, 6, rw(md, A[1] + 2));
  aw(md, 6, W(3));
  cw(md, 6, 0x120);
  if(ge(md)) return;
  sw(md, 6, 0x90);
  lsr_(md, 6, 1);
  aw(md, 6, 0x168);
  sw(md, 6, W(3));
  pw(md, A[1] + 2, W(6));
  pw(md, A[0], 0);
}

static void line(Md* md) {
  pw(md, A[1], W(4));
  pw(md, A[4], W(1));
  A[4] -= 4;
  A[1] -= 8;
}

// $CBAE: a structure without sides.
static void openStructure(Md* md) {
  Saved s = save(md);
  tables(md);
  if(!spread(md, -0x6C28)) { restore(md, &s); return; }
  mw(md, 3, W(2));
  sw(md, 3, W(0));
  uint16_t k0 = W(0), k3 = W(3), k7 = W(7);
  if(clipLines(md, -0x6BD2)) {
    toLine(md);
    mw(md, 5, W(2));
    aw(md, 5, W(7));
    sw(md, 4, W(5));
    mw(md, 3, W(5));
    neg_(md, 5);
    aw(md, 5, 0x1B0);
    aw(md, 1, 0x80);
    st(md);
    do {
      sw(md, 3, 1);
      sw(md, 2, 1);
      cw(md, 2, var(md, -0x604C));
      if(!ge(md)) pw(md, A[1] + 2, W(5));
      else bend(md);
      aw(md, 5, 1);
      line(md);
      A[0] -= 2;
      aw(md, 4, 1);
    } while(dbra(md, 0));
    swp(md, 4);
    plainTiles(md);
  }
  D[0] = sx(k0); D[3] = sx(k3); D[7] = sx(k7);
  if(beam(md)) {
    mw(md, 3, var(md, -0x604C));
    sw(md, 3, 3);
    if(mi(md)) mw(md, 3, 0);
    underside(md);
  }
  restore(md, &s);
}

// $C404 (the road objects' type $F8): a structure, with its sides when $C3C4 came first.
void md_port_structure(Md* md) {
  tw(md, W(2));
  if(mi(md)) return;
  bset(md, -0x6048, 0);
  btst(md, rb(md, A3(md, -0x6048)), 1);
  if(eq(md)) { openStructure(md); return; }
  Saved s = save(md);
  mw(md, 0, var(md, -0x603A));
  lsr_(md, 0, 5);
  mw(md, 6, W(0));
  lsr_(md, 6, 1);
  aw(md, 0, W(6));
  neg_(md, 0);
  aw(md, 0, var(md, -0x6042));
  swp(md, 0);
  mw(md, 0, var(md, -0x6042));
  cw(md, 0, var(md, -0x603C));
  if(gt(md)) pw(md, A3(md, -0x6042), var(md, -0x603C));
  tables(md);
  if(!spread(md, -0x6C28)) { restore(md, &s); return; }
  mw(md, 3, W(2));
  sw(md, 3, W(0));
  uint16_t k0 = W(0), k3 = W(3), k7 = W(7);
  if(clipLines(md, -0x6BD2)) {
    toLine(md);
    mw(md, 5, W(2));
    aw(md, 5, W(7));
    sw(md, 4, W(5));
    mw(md, 3, W(5));
    aw(md, 1, 0x80);
    st(md);
    do {
      sw(md, 3, 1);
      sw(md, 2, 1);
      cw(md, 2, var(md, -0x6042));
      if(le(md)) break;
      bend(md);
      line(md);
      A[0] -= 2;
      aw(md, 4, 1);
    } while(dbra(md, 0));
    // $C554: the lines below -$6042 go straight, down to -$603C.
    tw(md, W(0));
    if(!mi(md)) {
      aw(md, 4, 1);
      swp(md, 0);
      cw(md, 0, var(md, -0x603C));
      if(gt(md)) goto c58e;
      swp(md, 0);
      mw(md, 6, W(2));
      sw(md, 6, W(0));
      swp(md, 0);
      cw(md, 0, W(6));
      if(lt(md)) goto c590;
      mw(md, 6, W(2));
      sw(md, 6, W(0));
      sw(md, 6, 1);
      if(mi(md)) goto c58e;
      swp(md, 0);
      do {
        line(md);
        aw(md, 4, 1);
        sw(md, 3, 1);
        sw(md, 2, 1);
        sw(md, 0, 1);
      } while(dbra(md, 6));
      swp(md, 0);
    c58e:
      aw(md, 4, 1);
    c590:
      swp(md, 0);
      do {
        line(md);
        aw(md, 4, 1);
        sw(md, 3, 1);
        sw(md, 2, 1);
      } while(dbra(md, 0));
    }
    swp(md, 4);
    sideTiles(md);
  }
  D[0] = sx(k0); D[3] = sx(k3); D[7] = sx(k7);
  if(beam(md)) {
    mw(md, 0, var(md, -0x603A));
    lsr_(md, 0, 5);
    mw(md, 6, W(0));
    lsr_(md, 6, 1);
    aw(md, 0, W(6));
    lsr_(md, 0, 1);
    mw(md, 6, W(0));
    lsr_(md, 6, 1);
    aw(md, 0, W(6));
    aw(md, 0, 1);
    neg_(md, 0);
    aw(md, 0, var(md, -0x6042));
    mw(md, 3, W(0));
    if(mi(md)) mw(md, 3, 0);
    underside(md);
  }
  restore(md, &s);
}

// $CA42: the structure noted by $C3C4, its middle d1 and its line d2.
static void notedStructure(Md* md) {
  tw(md, W(2));
  if(mi(md)) return;
  Saved s = save(md);
  tables(md);
  if(!spread(md, -0x603A)) { restore(md, &s); return; }
  mw(md, 3, W(2));
  sw(md, 3, W(0));
  uint16_t k3 = W(3), k7 = W(7);
  if(clipLines(md, -0x603C)) {
    toLine(md);
    mw(md, 3, W(2));
    aw(md, 3, W(7));
    sw(md, 4, W(3));
    aw(md, 1, 0x80);
    st(md);
    do {
      sw(md, 3, 1);
      sw(md, 2, 1);
      cw(md, 2, var(md, -0x604C));
      if(!lt(md)) {
        mw(md, 6, rw(md, A[1] + 2));
        aw(md, 6, W(3));
        cw(md, 6, 0x120);
        if(!lt(md)) {
          sw(md, 6, 0x120);
          aw(md, 6, W(6));
          sw(md, 6, W(3));
          pw(md, A[1] + 2, W(6));
          pw(md, A[0], 0);
        }
      }
      pw(md, A[1], W(4));
      A[1] -= 8;
      pw(md, A[4], W(1));
      A[4] -= 4;
      A[0] -= 2;
      aw(md, 4, 1);
    } while(dbra(md, 0));
    swp(md, 4);
    plainTiles(md);
  }
  // $CB5C: the beam's lines from the top of the screen.
  D[3] = sx(k3); D[7] = sx(k7);
  mw(md, 2, W(3));
  if(mi(md)) { restore(md, &s); return; }
  mw(md, 0, W(3));
  mw(md, 3, 0);
  cw(md, 3, var(md, -0x603C));
  if(ge(md)) { restore(md, &s); return; }
  cw(md, 2, var(md, -0x603C));
  if(!lt(md)) {
    mw(md, 2, var(md, -0x603C));
    sw(md, 2, 1);
    mw(md, 0, W(2));
  }
  tw(md, W(0));
  if(mi(md)) { restore(md, &s); return; }
  A[1] = rl(md, A3(md, -0x611A));
  mw(md, 3, W(2));
  lsl_(md, 3, 3);
  A[1] += sx(W(3));
  mw(md, 4, 0x71);
  aw(md, 4, var(md, -0x602A));
  aw(md, 2, W(7));
  sw(md, 4, W(2));
  st(md);
  do {
    pw(md, A[1], W(4));
    A[1] -= 8;
    aw(md, 4, 1);
  } while(dbra(md, 0));
  restore(md, &s);
}

// $C3E2: after the road objects, the structure noted by $C3C4 unless $C404 drew one.
void md_port_notedStructure(Md* md) {
  D[0] = setb(D[0], rb(md, A3(md, -0x6048)));
  nzb(md, (uint8_t) D[0]);
  btst(md, D[0], 0);
  if(!eq(md)) return;
  btst(md, rb(md, A3(md, -0x6048)), 1);
  if(eq(md)) return;
  mw(md, 1, var(md, -0x6040));
  mw(md, 2, var(md, -0x6042));
  notedStructure(md);
}

// $C9B6: where the structure is and how wide ($C3E2 draws it).
static void noteStructure(Md* md) {
  st(md);
  bset(md, -0x6048, 1);
  tw(md, W(2));
  if(mi(md)) return;
  mw(md, 0, var(md, -0x6C28));
  lsr_(md, 0, 4);
  if(eq(md)) goto hidden;
  mw(md, 4, W(0));
  lsr_(md, 0, 2);
  aw(md, 0, W(4));
  mw(md, 4, W(1));
  mw(md, 6, W(1));
  aw(md, 4, W(0));
  sw(md, 6, W(0));
  cw(md, 4, 0xFF80);
  if(lt(md)) goto hidden;
  cw(md, 6, 0x80);
  if(gt(md)) goto hidden;
  mw(md, 4, W(0));
  goto height;
hidden:
  mw(md, 4, 0xFFFF);
height:
  mw(md, 0, var(md, -0x6C28));
  lsr_(md, 0, 5);
  mw(md, 6, W(0));
  lsr_(md, 6, 1);
  aw(md, 0, W(6));
  if(mi(md)) return;
  mw(md, 3, W(2));
  sw(md, 3, W(0));
  tw(md, W(3));
  if(!mi(md)) {
    cw(md, 3, var(md, -0x603C));
    if(ge(md)) { mw(md, 4, 0xFFFF); goto store; }
    cw(md, 2, var(md, -0x603C));
    if(!lt(md)) {
      mw(md, 2, var(md, -0x603C));
      sw(md, 2, 1);
      mw(md, 0, W(2));
      sw(md, 0, W(3));
    }
  } else {
    aw(md, 0, W(3));
    aw(md, 0, 1);
  }
  sw(md, 0, 1);
  if(mi(md)) return;
  mw(md, 0, W(4));
  if(eq(md)) return;
store:
  pw(md, A3(md, -0x6040), W(1));
  pw(md, A3(md, -0x603E), W(0));
}

// $C3C4 (the road objects' type $F9).
void md_port_noteStructure(Md* md) {
  pw(md, A3(md, -0x603C), var(md, -0x6BD2));
  pw(md, A3(md, -0x6042), W(2));
  pw(md, A3(md, -0x603A), var(md, -0x6C28));
  uint32_t keep[8];
  for(int i = 0; i < 8; i++) keep[i] = D[i];
  noteStructure(md);
  for(int i = 0; i < 8; i++) D[i] = keep[i];
}

// $95BC: d6 + 1 track entries from a1 (d3 bytes apart, backwards) into a0's list, the first
// shifted by d0 words; the walls d1 and d2 noted in -$604A and counted in d4; d5 collects
// the entries' kinds.
static void wallEntries(Md* md) {
  tw(md, W(0));
  if(eq(md)) goto top;
  sw(md, 0, 1);
  if(eq(md)) {
    A[0] -= 4; pl(md, A[0], 0);
    A[1] -= 2;
    A[1] -= 2; A[0] -= 2; pw(md, A[0], rw(md, A[1]));
    goto kind;
  }
  sw(md, 0, 1);
  if(eq(md)) {
    A[0] -= 4; pl(md, A[0], 0);
    A[0] -= 2; pw(md, A[0], 0);
    A[1] -= 4;
    goto kind;
  }
  A[0] -= 4; pl(md, A[0], 0);
  A[0] -= 4; pl(md, A[0], 0);
  A[1] -= 6;
  goto next;
top:
  A[0] -= 2; pw(md, A[0], 0);
  A[1] -= 4; A[0] -= 4; pl(md, A[0], rl(md, A[1]));
kind:
  A[1] -= 2; mw(md, 0, rw(md, A[1]));
  if(!eq(md)) {
    cmpw(md, W(1), W(0));
    if(eq(md)) { bset(md, -0x604A, 0); aw(md, 4, 1); }
    else {
      cmpw(md, W(2), W(0));
      if(eq(md)) { bset(md, -0x604A, 1); aw(md, 4, 1); }
    }
  }
  A[0] -= 2; pw(md, A[0], W(0));
next:
  mw(md, 5, (uint16_t) (W(5) | rw(md, A[1] - 2)));
  A[1] -= sx(W(3));
  if(dbra(md, 6)) goto top;
}

// $96F4 / $9726: the mouth at the entry a0, d5 its height.
static void mouth(Md* md, bool near) {
  bset(md, -0x604A, near ? 3 : 4);
  pw(md, A3(md, -0x6020), W(2));
  mw(md, 0, rw(md, A[0] + 4));
  lsr_(md, 0, 8);
  pw(md, A3(md, -0x601C), W(0));
  lsr_(md, 0, 4);
  aw(md, 0, W(0));
  uint16_t t = rw(md, 0x9716 + sx(W(0)));
  if(near) sw(md, 5, t); else aw(md, 5, t);
  pw(md, A3(md, -0x601E), W(5));
}

// $9612: a tunnel ahead.
void md_port_tunnel(Md* md) {
  mw(md, 1, 0xFD00);
  mw(md, 2, 0xFC00);
  mw(md, 4, 0);
  mw(md, 5, 0);
  sw(md, 6, 1);
  uint16_t v = W(0);
  v = (uint16_t) ((v << 2) | (v >> 14));                // rol.w #2: C the last bit out, X kept
  D[0] = setlo(D[0], v);
  setNZVC(md, (v & 0x8000 ? FN : 0) | (v == 0 ? FZ : 0) | (v & 1 ? FC : 0));
  mw(md, 0, (uint16_t) ~W(0));
  andw(md, 0, 3);
  swp(md, 7);
  mw(md, 7, W(0));
  wallEntries(md);
  mw(md, 6, 0);
  mw(md, 0, W(7));
  wallEntries(md);
  swp(md, 7);
  tw(md, W(4));
  if(!eq(md)) return;
  mw(md, 4, W(5));
  andw(md, 5, 0xFF00);
  if(eq(md)) {
    andw(md, 4, 0xFF);
    if(eq(md)) return;
    // $964E: the line where the road runs nearest under the tunnel's roof.
    mw(md, 7, 0x3F);
    mw(md, 6, 0);
    mw(md, 5, 0x8001);
    mw(md, 3, W(5));
    mw(md, 4, 6);
    A[4] = A3(md, -0x71B2);
    A[0] = rl(md, A3(md, -0x61EA));
    do {
      mw(md, 0, rw(md, A[0])); A[0] += 2;
      lsr_(md, 0, 5);
      mw(md, 1, W(0));
      lsr_(md, 1, 1);
      aw(md, 1, W(0));
      mw(md, 0, rw(md, A[4])); A[4] += 2;
      sw(md, 0, W(1));
      cw(md, 0, W(5));
      if(!le(md)) {
        cw(md, 0, rw(md, A[4]));
        if(!gt(md)) {
          mw(md, 5, W(0));
          mw(md, 3, W(6));
        }
      }
      aw(md, 6, 1);
      A[4] += sx(W(4));
    } while(dbra(md, 7));
    pw(md, A3(md, -0x601A), W(3));
    pw(md, A3(md, -0x6018), W(5));
    bset(md, -0x604A, 5);
    return;
  }
  // $969A: the mouth, among the sprite lines.
  mw(md, 0, W(7));
  mw(md, 7, var(md, -0x6C4C));
  sw(md, 7, 0x20);
  mw(md, 2, W(7));
  sw(md, 7, W(0));
  sw(md, 7, 1);
  mw(md, 0, W(2));
  aw(md, 0, W(0));
  mw(md, 6, W(0));
  aw(md, 0, W(0));
  aw(md, 0, W(6));
  A[4] += sx(W(0));
  mw(md, 6, 2);
  btst(md, D[5], 15);
  bool near = eq(md);
  mw(md, 5, near ? 0x8001 : 0x7FFF);
  for(;;) {
    mw(md, 4, 0);
  again:
    A[4] -= sx(W(6));
    A[4] -= 2; mw(md, 0, rw(md, A[4]));
    lsr_(md, 0, 4);
    if(near) neg_(md, 0);
    A[4] -= 2; aw(md, 0, rw(md, A[4]));
    cw(md, 0, W(5));
    if(near ? !lt(md) : !gt(md)) {
      A[0] = A[4];
      mw(md, 5, W(0));
      sw(md, 2, 1);
      if(dbra(md, 7)) continue;
      break;
    }
    cw(md, 7, 1);
    if(lt(md)) break;
    sw(md, 7, 1);
    if(mi(md)) break;
    aw(md, 4, 1);
    cw(md, 4, 2);
    if(lt(md)) goto again;
    break;
  }
  mouth(md, near);
}

// $C2E2 (player 1): the tunnel's mouth on the road's lines, its scroll by -$601E.
void md_port_mouthP1(Md* md) {
  uint8_t f = (uint8_t) (rb(md, A3(md, -0x686C)) | 2);
  wb(md, A3(md, -0x686C), f);
  nzb(md, f);
  uint32_t k0 = D[0], k1 = D[1], k2 = D[2], ka0 = A[0], ka1 = A[1];
  A[1] = A3(md, -0x4B9E);
  A[0] = rl(md, A3(md, -0x60EE)) + 0x38;
  mw(md, 2, 8);
  mw(md, 0, var(md, -0x601E));
  btst(md, rb(md, A3(md, -0x604A)), 4);
  if(eq(md)) {
    aw(md, 0, 0x80);
    if(mi(md)) goto end;
    cw(md, 0, 0x100);
    if(ge(md)) mw(md, 0, 0);
    else aw(md, 0, 0x100);
  } else {
    aw(md, 0, 0x80);
    if(mi(md)) mw(md, 0, 0);
    else {
      cw(md, 0, 0x100);
      if(ge(md)) goto end;
      aw(md, 0, 0x200);
    }
  }
  mw(md, 7, var(md, -0x6020));
  sw(md, 7, 1);
  if(mi(md)) goto end;
  mw(md, 4, 0x78);
  sw(md, 4, W(2));
  do {
    pw(md, A[0], W(4)); A[0] += 8;
    pw(md, A[1], W(0)); A[1] += 4;
    sw(md, 4, 1);
  } while(dbra(md, 7));
  st(md);
end:
  pw(md, A3(md, -0x601C), 0x8000);
  A[0] = ka0; A[1] = ka1;
  D[0] = sx(lo(k0)); D[1] = sx(lo(k1)); D[2] = sx(lo(k2));
}

// $C366 / $C380: the mouth's lines in the sprites' table.
static void mouthFar(Md* md, int32_t flagVar, uint32_t at, uint16_t first) {
  uint8_t f = (uint8_t) (rb(md, A3(md, flagVar)) | 2);
  wb(md, A3(md, flagVar), f);
  nzb(md, f);
  uint32_t k0 = D[0], k1 = D[1], k2 = D[2], ka0 = A[0];
  A[0] = rl(md, A3(md, -0x60EE)) + at;
  mw(md, 2, first);
  mw(md, 4, 0x68);
  mw(md, 7, var(md, -0x6018));
  sw(md, 7, 1);
  if(!mi(md)) {
    sw(md, 4, W(2));
    do {
      st(md);
      pw(md, A[0], W(4)); A[0] += 8;
      sw(md, 4, 1);
    } while(dbra(md, 7));
  }
  pw(md, A3(md, -0x601C), 0x8000);
  A[0] = ka0;
  D[0] = sx(lo(k0)); D[1] = sx(lo(k1)); D[2] = sx(lo(k2));
}

void md_port_mouthFarP2(Md* md) { mouthFar(md, -0x6414, 0x370, 0x6F); }
void md_port_mouthFarP1(Md* md) { mouthFar(md, -0x686C, 0x38, 8); }

// $B7CE: the sprite list closed with two sprites at line d0.
void md_port_lowestClose(Md* md) {
  A[2] = rl(md, A3(md, -0x60F2));
  mw(md, 3, var(md, -0x6130));
  if(!le(md)) {
    lsl_(md, 3, 3);
    A[2] += sx(W(3));
    static const uint16_t words[8] = {0, 3, 0x300, 0, 1, 3, 0x300, 0};
    for(int i = 0; i < 8; i++) {
      A[2] -= 2;
      pw(md, A[2], (i & 3) == 3 ? W(0) : words[i]);
    }
    pw(md, A3(md, -0x60E6), 0xFFFF);
    ww(md, A3(md, -0x6130), subw(md, var(md, -0x6130), 2));
  }
  pw(md, A3(md, -0x5FBA), 0);
}

// $B7C0: the frame's lowest sprite line noted at -$60E6 (or the list closed); -$5FBA
// cleared.
void md_port_lowest(Md* md) {
  mw(md, 0, var(md, -0x5FBA));
  aw(md, 0, var(md, -0x5FB6));
  tw(md, var(md, -0x60E6));
  if(mi(md)) { md_port_lowestClose(md); return; }
  cw(md, 0, var(md, -0x60E6));
  if(!ge(md)) pw(md, A3(md, -0x60E6), W(0));
  pw(md, A3(md, -0x5FBA), 0);
}
