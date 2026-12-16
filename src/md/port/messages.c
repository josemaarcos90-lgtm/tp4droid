// The Mega Drive Top Gear 2's race messages, translated from its 68000 code (see md_port.h).
//
// $FF6A puts each player's message sprites at the end of the sprite list (-$60F2, count
// -$6130), the player's data at a4:
// - $101BA, in the attract demo (-$6BCE): the blinking "demo" banner;
// - $1016C, every other frame (-$60D6 odd): the nitro sign;
// - $1023C, at the end of the race (-$6047 $B or $C): the finish banner;
// - $1012A, the car off the track ($1A = 2): its marker;
// - $102DC, posts message 1 (the lap) when the car is on the line ($1A = 1);
// - $FFF0 on: the message posted (+$2A2, its group from $10458's table at $FF9F3C), placed
//   by its kind, or cleared when its lap has passed (+$2B9/+$2B8).
//
// Every register and flag ends as the original leaves them.

#include "../md_port.h"
#include "port.h"

#include "flags.h"

#define D md->cpu.d
#define A md->cpu.a

static void movew(Md* md, uint32_t* r, uint16_t v) { *r = setlo(*r, v); nzw(md, v); }
static void putWord(Md* md, uint16_t v) { ww(md, A[0], v); A[0] += 2; nzw(md, v); }

static bool playerOne(Md* md) { cmpl(md, A[4], 0xFF18CA); return eq(md); }

// d3 = the sprite count less n (none if it's under n); a0 at the first of them. False if
// there's no room.
static bool take(Md* md, uint16_t n) {
  movew(md, &D[3], var16(md, -0x6130));
  cmpw(md, lo(D[3]), n);
  if(lt(md)) return false;
  D[3] = setlo(D[3], subw(md, lo(D[3]), n));
  ww(md, A3(md, -0x6130), lo(D[3]));
  nzw(md, lo(D[3]));
  D[3] = setlo(D[3], lslw(md, lo(D[3]), 3));
  A[0] = rl(md, A3(md, -0x60F2)) + sx(lo(D[3]));
  return true;
}

static void sprite(Md* md, uint16_t size) {
  putWord(md, lo(D[6]));
  putWord(md, size);
  putWord(md, lo(D[4]));
  putWord(md, lo(D[5]));
}

// d6 = d7 less d0's word (-$28, or -$30 with two players): the messages' height.
static void height(Md* md, uint16_t two) {
  movew(md, &D[0], 0xFFD8);
  nzw(md, var16(md, -0x6B6A));
  if(!eq(md)) movew(md, &D[0], two);
  movew(md, &D[6], lo(D[7]));
  D[6] = setlo(D[6], subw(md, lo(D[6]), lo(D[0])));
}

// $10458: message group d0 in the table at $FF9F3C: a1 the tiles, a2 the sprites, d0 their
// count.
static void group(Md* md) {
  A[0] = 0xFF9F3C;
  A[1] = A[0] + rl(md, A[0] + 4);
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  movew(md, &D[1], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), 8));
  A[2] = A[0] + rl(md, A[0] + sx(lo(D[0])) + 2);
  movew(md, &D[0], rw(md, A[0] + sx(lo(D[0]))));
}

// $102DC: post message d0 (its priority d1 0..2, from the table at $102A6 how long it stays);
// a weaker one than the one showing is dropped (d0 = 0). A negative d0 is the "clear" kind.
static void post(Md* md) {
  uint32_t p = A[4];
  nzw(md, var16(md, -0x6BCE));
  if(!eq(md)) return;
  nzw(md, lo(D[0]));
  if(eq(md)) return;
  if(lo(D[0]) & 0x8000) {
    // $10414
    nzw(md, rw(md, p + 0x2A2));
    if(!eq(md)) {
      cmpw(md, rw(md, p + 0x2A4), 3);
      if(lt(md)) return;
    }
    uint8_t b = rb(md, p + 0x2A2); wb(md, p + 0x29F, b); nzb(md, b);
    uint16_t w = rw(md, p + 0x2A6); ww(md, p + 0x2A0, w); nzw(md, w);
    wb(md, p + 0x2A3, 0); nzb(md, 0);
    wb(md, p + 0x2A2, (uint8_t) D[0]); nzb(md, (uint8_t) D[0]);
    ww(md, p + 0x2A4, 3); nzw(md, 3);
    ww(md, p + 0x2A6, 0x1E); nzw(md, 0x1E);
    nzb(md, rb(md, p + 0x29F));
    if(flag(md, FN)) {
      nzw(md, rw(md, p + 0x2A0));
      if(!eq(md)) return;
    }
    wb(md, p + 0x29E, 0);
    return;
  }
  movew(md, &D[3], lo(D[1]));
  movew(md, &D[2], lo(D[0]));
  D[2] = setlo(D[2], subw(md, lo(D[2]), 1));
  D[2] = setlo(D[2], addw(md, lo(D[2]), lo(D[2])));
  movew(md, &D[2], rw(md, 0x102A6 + sx(lo(D[2]))));
  movew(md, &D[1], 0);
  cmpw(md, lo(D[0]), 1);
  if(!eq(md)) {
    movew(md, &D[1], 2);
    cmpw(md, lo(D[0]), 5);
    if(!ge(md)) movew(md, &D[1], 1);
  }
  nzw(md, rw(md, p + 0x2A2));
  if(!eq(md)) {
    cmpw(md, lo(D[1]), rw(md, p + 0x2A4));
    if(ge(md)) { D[0] = setlo(D[0], 0); nzw(md, 0); return; }
  }
  uint8_t b = rb(md, p + 0x2A2); wb(md, p + 0x29F, b); nzb(md, b);
  uint16_t w = rw(md, p + 0x2A6); ww(md, p + 0x2A0, w); nzw(md, w);
  wb(md, p + 0x2A3, 0); nzb(md, 0);
  wb(md, p + 0x2A2, (uint8_t) D[0]); nzb(md, (uint8_t) D[0]);
  ww(md, p + 0x2A4, lo(D[1])); nzw(md, lo(D[1]));
  ww(md, p + 0x2A6, lo(D[2])); nzw(md, lo(D[2]));
  wb(md, p + 0x2B9, (uint8_t) D[3]); nzb(md, (uint8_t) D[3]);
  b = rb(md, p + 0xD3); wb(md, p + 0x2B8, b); nzb(md, b);
  D[2] = setlo(D[2], 0); nzw(md, 0);
  movew(md, &D[1], 0x3520);
  movew(md, &D[5], 0x1A9);
  if(!playerOne(md)) {
    movew(md, &D[1], 0x3760);
    movew(md, &D[5], 0x1BB);
    cmpw(md, lo(D[0]), 2);
    if(eq(md)) D[2] = setlo(D[2], addw(md, lo(D[2]), 1));
  }
  // The message's VRAM address as a VDP command, and its tiles' DMA source.
  ww(md, p + 0x2A8, lo(D[1])); nzw(md, lo(D[1]));
  uint16_t keep = lo(D[1]);
  D[1] = setlo(D[1], lo(D[1]) & 0x3FFF); nzw(md, lo(D[1]));
  bool was = (D[1] >> 14) & 1;
  D[1] |= 1u << 14;
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~FZ) | (was ? 0 : FZ));
  D[1] = (D[1] << 16) | (D[1] >> 16); nzl(md, D[1]);
  movew(md, &D[1], keep);
  D[1] = setlo(D[1], lsrw(md, lo(D[1]), 8));
  D[1] = setlo(D[1], lsrw(md, lo(D[1]), 6));
  D[1] = setlo(D[1], lo(D[1]) | 0x80); nzw(md, lo(D[1]));
  wl(md, p + 0x2B4, D[1]); nzl(md, D[1]);
  uint16_t message = lo(D[0]);
  D[0] = setlo(D[0], subw(md, lo(D[0]), 1));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[2])));
  group(md);
  movew(md, &D[0], rw(md, A[2] + 4));
  D[0] = setlo(D[0], lo(D[0]) & 0x3FF); nzw(md, lo(D[0]));
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 5));
  A[1] += sx(lo(D[0]));
  A[0] = A[1];
  wl(md, p + 0x2AA, A[1]); nzl(md, A[1]);
  D[1] = A[1]; nzl(md, D[1]);
  D[1] = lsrl(md, D[1], 1);
  movew(md, &D[0], 0x9500);
  D[0] = setb(D[0], (uint8_t) D[1]); nzb(md, (uint8_t) D[1]);
  D[0] = (D[0] << 16) | (D[0] >> 16); nzl(md, D[0]);
  D[1] = lsrl(md, D[1], 8);
  movew(md, &D[0], 0x9600);
  D[0] = setb(D[0], (uint8_t) D[1]); nzb(md, (uint8_t) D[1]);
  D[1] = lsrl(md, D[1], 8);
  D[1] = setlo(D[1], lo(D[1]) & 0x7F); nzw(md, lo(D[1]));
  D[1] = setlo(D[1], lo(D[1]) | 0x9700); nzw(md, lo(D[1]));
  wl(md, p + 0x2AE, D[0]); nzl(md, D[0]);
  ww(md, p + 0x2B2, lo(D[1])); nzw(md, lo(D[1]));
  movew(md, &D[0], message);
  cmpw(md, lo(D[0]), 2);
  if(eq(md)) {
    // The nitro count's digit into the message's tiles.
    D[1] = setlo(D[1], 0); nzw(md, 0);
    A[1] = rl(md, A3(md, -0x5FEC));
    D[1] = setb(D[1], rb(md, A[1] + 7)); nzb(md, (uint8_t) D[1]);
    D[1] = setlo(D[1], subw(md, lo(D[1]), rw(md, p + 0xCA)));
    D[1] = setlo(D[1], lslw(md, lo(D[1]), 6));
    A[2] = 0xA1352 + sx(lo(D[1]));
    for(int i = 0; i < 16; i++) {
      uint32_t v = rl(md, A[2]);
      wl(md, A[0], v);
      nzl(md, v);
      A[2] += 4;
      A[0] += 4;
    }
  }
  wb(md, p + 0x2A3, 0x12); nzb(md, 0x12);
}

// $1016C: the nitro sign, two sprites.
static void nitroSign(Md* md) {
  height(md, 0xFFD8);
  movew(md, &D[5], 0xEC);
  movew(md, &D[4], 0x819F);
  if(!take(md, 2)) return;
  sprite(md, 0xD00);
  D[5] = setlo(D[5], addw(md, lo(D[5]), 0x20));
  D[4] = setlo(D[4], addw(md, lo(D[4]), 8));
  sprite(md, 0x100);
}

// $101BA: the attract demo's banner, four sprites, blinking.
static void demoBanner(Md* md) {
  movew(md, &D[0], var16(md, -0x607C));
  cmpw(md, lo(D[0]), 0x80);
  if(lt(md)) return;
  bool bit = (D[0] >> 5) & 1;
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~FZ) | (bit ? 0 : FZ));
  if(bit) return;
  height(md, 0xFFD0);
  movew(md, &D[5], 0xD4);
  movew(md, &D[4], 0x81A9);
  if(!take(md, 4)) return;
  sprite(md, 0xD00);
  D[5] = setlo(D[5], addw(md, lo(D[5]), 0x20));
  D[4] = setlo(D[4], addw(md, lo(D[4]), 8));
  sprite(md, 0x100);
  D[5] = setlo(D[5], addw(md, lo(D[5]), 0x10));
  D[4] = setlo(D[4], addw(md, lo(D[4]), 2));
  sprite(md, 0xD00);
  D[5] = setlo(D[5], addw(md, lo(D[5]), 0x20));
  D[4] = setlo(D[4], addw(md, lo(D[4]), 8));
  sprite(md, 0x100);
}

// $1023C: the finish banner, three sprites.
static void finishBanner(Md* md) {
  height(md, 0xFFD0);
  movew(md, &D[5], 0xD0);
  movew(md, &D[4], 0x81A9);
  if(!playerOne(md)) movew(md, &D[4], 0x81BB);
  if(!take(md, 3)) return;
  for(int i = 0; i < 3; i++) {
    if(i) {
      D[5] = setlo(D[5], addw(md, lo(D[5]), 0x20));
      D[4] = setlo(D[4], addw(md, lo(D[4]), 4));
    }
    sprite(md, 0xC00);
  }
}

// $1012A: the marker of a car off the track.
static void offTrack(Md* md) {
  movew(md, &D[5], 0xF0);
  movew(md, &D[6], lo(D[7]));
  D[6] = setlo(D[6], subw(md, lo(D[6]), 0xFFD1));
  if(!take(md, 1)) return;
  movew(md, &D[4], 0x7D);
  if(!playerOne(md)) D[4] = setlo(D[4], addw(md, lo(D[4]), 0x81));
  D[4] = setlo(D[4], lo(D[4]) | 0x8000); nzw(md, lo(D[4]));
  sprite(md, 0xD00);
}

// $FFA6: one player's messages (data at a4, d7 the bottom, d1 the offset, d0 the frame).
static void player(Md* md) {
  uint32_t p = A[4];
  nzw(md, var16(md, -0x6BCE));
  if(!eq(md)) { demoBanner(md); return; }
  nzw(md, var16(md, -0x60D2));
  if(!eq(md)) return;
  D[0] = setlo(D[0], lsrw(md, lo(D[0]), 1));
  if(flag(md, FC)) nitroSign(md);
  D[0] = setb(D[0], rb(md, A3(md, -0x6047))); nzb(md, (uint8_t) D[0]);
  cmpb(md, (uint8_t) D[0], 0x0C);
  if(eq(md)) { finishBanner(md); return; }
  cmpb(md, (uint8_t) D[0], 0x0B);
  if(eq(md)) { finishBanner(md); return; }
  cmpw(md, rw(md, p + 0x1A), 2);
  if(eq(md)) { offTrack(md); return; }
  movew(md, &D[0], 1);
  cmpw(md, rw(md, p + 0x1A), 1);
  if(eq(md)) {
    uint16_t d7 = lo(D[7]);
    post(md);
    movew(md, &D[7], d7);
  }
  // $FFF0: the message showing.
  nzb(md, rb(md, p + 0x2A2));
  if(eq(md)) return;
  if(flag(md, FN)) goto fading;
  nzb(md, rb(md, p + 0x2A3));
  if(!eq(md)) {
    // $1011A
    nzb(md, rb(md, p + 0x29F));
    if(!flag(md, FN)) return;
    goto fading;
  }
  D[0] = setlo(D[0], 0); nzw(md, 0);
  D[0] = setb(D[0], rb(md, p + 0x2B9)); nzb(md, (uint8_t) D[0]);
  if(!eq(md)) {
    bool done = false;
    cmpb(md, (uint8_t) D[0], 2);
    if(eq(md)) {
      movew(md, &D[0], rw(md, p + 0xD2));
      cmpb(md, (uint8_t) D[0], rb(md, p + 0x2B8));
      done = !le(md);
    } else {
      cmpb(md, (uint8_t) D[0], 1);
      if(eq(md)) {
        movew(md, &D[0], rw(md, p + 0xD2));
        cmpb(md, (uint8_t) D[0], rb(md, p + 0x2B8));
        done = !ge(md);
      }
    }
    if(done) { wb(md, p + 0x2A2, 0); nzb(md, 0); return; }
  }
  // $10036: placed by its kind.
  wb(md, p + 0x2B9, 0); nzb(md, 0);
  D[0] = setb(D[0], rb(md, p + 0x2A2)); nzb(md, (uint8_t) D[0]);
  uint16_t kind = lo(D[0]);
  uint16_t base = 0, two = 0;
  cmpw(md, kind, 1);
  if(eq(md)) { base = 0xDC; two = 0xFFC0; }
  else {
    cmpw(md, kind, 4);
    if(eq(md)) { base = 0xE0; two = 0xFFD0; }
    else {
      cmpw(md, kind, 2);
      if(eq(md)) { base = 0xD4; two = 0xFFD0; }
      else {
        cmpw(md, kind, 0x0C);
        if(!ge(md)) D[7] = setlo(D[7], addw(md, lo(D[7]), lo(D[1])));
      }
    }
  }
  D[0] = setlo(D[0], subw(md, lo(D[0]), 1));
  if(base) {
    movew(md, &D[1], 0xFFD8);
    nzw(md, var16(md, -0x6B6A));
    if(!eq(md)) movew(md, &D[1], two);
    movew(md, &D[6], lo(D[7]));
    D[6] = setlo(D[6], subw(md, lo(D[6]), lo(D[1])));
    movew(md, &D[5], base);
  } else {
    movew(md, &D[5], 0x100);
    movew(md, &D[6], lo(D[7]));
    D[6] = setlo(D[6], subw(md, lo(D[6]), 0xFFC1));
  }
  // $100B4: its sprites from the group, onto the list.
  movew(md, &D[4], 0x1A9);
  if(!playerOne(md)) D[4] = setlo(D[4], addw(md, lo(D[4]), 0x12));
  group(md);
  movew(md, &D[3], var16(md, -0x6130));
  cmpw(md, lo(D[3]), lo(D[0]));
  if(lt(md)) return;
  D[3] = setlo(D[3], subw(md, lo(D[3]), lo(D[0])));
  ww(md, A3(md, -0x6130), lo(D[3])); nzw(md, lo(D[3]));
  D[3] = setlo(D[3], lslw(md, lo(D[3]), 3));
  A[0] = rl(md, A3(md, -0x60F2)) + sx(lo(D[3]));
  movew(md, &D[3], rw(md, A[2] + 4));
  D[3] = setlo(D[3], lo(D[3]) & 0x3FF); nzw(md, lo(D[3]));
  D[0] = setlo(D[0], subw(md, lo(D[0]), 1));
  do {
    movew(md, &D[1], rw(md, A[2])); A[2] += 2;
    D[1] = setlo(D[1], addw(md, lo(D[1]), lo(D[6])));
    putWord(md, lo(D[1]));
    movew(md, &D[1], rw(md, A[2])); A[2] += 2;
    D[1] = setlo(D[1], lo(D[1]) & 0xFF00); nzw(md, lo(D[1]));
    putWord(md, lo(D[1]));
    movew(md, &D[1], rw(md, A[2])); A[2] += 2;
    movew(md, &D[2], lo(D[1]));
    D[2] = setlo(D[2], lo(D[2]) & 0xF800); nzw(md, lo(D[2]));
    D[2] = setlo(D[2], lo(D[2]) | 0x8000); nzw(md, lo(D[2]));
    D[1] = setlo(D[1], lo(D[1]) & 0x3FF); nzw(md, lo(D[1]));
    D[1] = setlo(D[1], subw(md, lo(D[1]), lo(D[3])));
    D[1] = setlo(D[1], addw(md, lo(D[1]), lo(D[4])));
    D[1] = setlo(D[1], lo(D[1]) | lo(D[2])); nzw(md, lo(D[1]));
    putWord(md, lo(D[1]));
    movew(md, &D[1], rw(md, A[2])); A[2] += 2;
    D[1] = setlo(D[1], addw(md, lo(D[1]), lo(D[5])));
    putWord(md, lo(D[1]));
    D[0] = setlo(D[0], (uint16_t) (lo(D[0]) - 1));
  } while(lo(D[0]) != 0xFFFF);
  return;
fading:
  // $10122: an old message going.
  nzb(md, rb(md, p + 0x29E));
  if(!eq(md)) offTrack(md);
}

void md_port_raceMessages(Md* md) {
  movew(md, &D[1], 0xFFE0);
  movew(md, &D[7], 0xD0);
  nzw(md, var16(md, -0x6B6A));
  if(!eq(md)) {
    movew(md, &D[7], 0x68);
    movew(md, &D[1], 0xFFE8);
  }
  movew(md, &D[0], var16(md, -0x60D6));
  A[4] = A3(md, -0x6B3E);
  player(md);
  nzw(md, var16(md, -0x6B6A));
  if(eq(md)) return;
  movew(md, &D[0], var16(md, -0x60D6));
  D[0] = setlo(D[0], lsrw(md, lo(D[0]), 1));
  movew(md, &D[7], 0xD0);
  movew(md, &D[1], 0xFFE8);
  A[4] = A3(md, -0x66E6);
  player(md);
}
