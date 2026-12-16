// The Mega Drive Top Gear 2's race logic, translated from its 68000 code (see md_port.h).
// These run once a frame from the game's logic ($DB02); a4 is a player car's block (player 1
// at -$6B3E, player 2 at -$66E6), -$7ECC the opponents' list (twelve bytes each).
//
// - $D446: the revs on the starting grid follow the accelerator ($D492 also sets a burst of
//   start (+$2EA) when they are in the right band, by the difficulty at $FF869F);
// - $DEF6: the car on the grid creeps up to its place (+$8 towards +$0);
// - $DFFA: the race over (-$6B24 laps done, placings -$6A6C/-$6614): the music ($2525C or
//   $2527A, then $2511C);
// - $E068 / $E082: the nitro button (bit 4 of +$30): a burst (+$BA, from the table at $E0B2
//   by +$298) with a message, while +$2D4 nitros are left; else the horn (+$2E6);
// - $E146: the race's clock (-$6BA2, from $100 to $1FF);
// - $E15A: the two counters at -$6A76 and -$661E;
// - $E1DE ($E22C): the finishing order: cars past the line (-$6B96) get their places in the
//   list at -$6D3E (-$6D42 so far, the next from -$6050); 10 finished ends the race;
// - $E1E2 ($E1E6): -$6CD0, how the race ended for the players (1 finished, 2 qualified);
// - $E348: the players' placings (-$6A6C, -$6614: $E3F8 counts those ahead) and, when one
//   changes, a message ($E3A6);
// - $E418: the task list at -$5CD2 (-$5CD4 of them, sixteen bytes each, the routine at +$C).
// The sounds ($250E2, $25114), the music, the random numbers ($445A), the messages ($102DC)
// and the tasks run in the original.
//
// Every register, flag and byte ends as the original leaves it. Tables are read from the
// cartridge as the original reads them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])
#define B(r) ((uint8_t) D[r])
#define C4(o) (A[4] + (uint32_t) (o))

static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void ml(Md* md, int r, uint32_t v) { D[r] = v; nzl(md, v); }
static void mb(Md* md, int r, uint8_t v) { D[r] = setb(D[r], v); nzb(md, v); }
static void swp(Md* md, int r) { D[r] = (D[r] << 16) | (D[r] >> 16); nzl(md, D[r]); }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }
static void tw(Md* md, uint32_t a) { nzw(md, rw(md, a)); }
static void tb(Md* md, uint32_t a) { nzb(md, rb(md, a)); }
static void addr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) adds(md, W(r), v, 2)); }
static void subr_(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], (uint16_t) subs(md, W(r), v, 2)); }
static void addm(Md* md, uint32_t a, uint16_t v) { ww(md, a, (uint16_t) adds(md, rw(md, a), v, 2)); }
static void subm(Md* md, uint32_t a, uint16_t v) { ww(md, a, (uint16_t) subs(md, rw(md, a), v, 2)); }
static void subbm(Md* md, uint32_t a) { wb(md, a, (uint8_t) subs(md, rb(md, a), 1, 1)); }
static void cmpm(Md* md, uint32_t a, uint16_t v) { cmps(md, rw(md, a), v, 2); }
static uint32_t V(Md* md, int32_t off) { return A3(md, off); }

static void call(Md* md, void (*fn)(Md*), uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  fn(md);
  A[7] += 4;
}
// A bra / jmp to the original: its rts takes the return address on the stack (ours).
static void jump(Md* md, uint32_t target) {
  uint32_t ret = rl(md, A[7]);
  A[7] += 4;
  md_port_call(md, target, ret);
  A[7] -= 4;
}

void md_port_gridRevs(Md* md) {   // $D446
  mw(md, 0, rw(md, C4(0x2A)));
  btst(md, rb(md, C4(0x30)), 3);
  if(eq(md)) {
    mw(md, 1, 0xFF38);
  } else {
    mw(md, 1, 0);
    mb(md, 1, rb(md, V(md, 0x294)));
    mw(md, 1, W(1) & 3);
    addr_(md, 1, W(1));
    mw(md, 1, rw(md, 0xD48A + sx(W(1))));
    addr_(md, 1, 0xC8);
  }
  addr_(md, 0, W(1));
  cmps(md, W(0), 0, 2);
  if(mi(md)) {
    mw(md, 0, 0);
  } else {
    cmps(md, W(0), 0x1F3F, 2);
    if(!mi(md)) mw(md, 0, 0x1F3F);
  }
  pw(md, C4(0x2A), W(0));
}

void md_port_gridStart(Md* md) {   // $D492
  call(md, md_port_gridRevs, 0xD494);
  cmps(md, W(0), 0x1555, 2);
  if(!mi(md)) return;
  cmps(md, W(0), 0x1000, 2);
  if(mi(md)) return;
  mw(md, 1, 0);
  mb(md, 1, rb(md, V(md, 0x297)));
  mw(md, 1, W(1) & 3);
  addr_(md, 1, W(1));
  mw(md, 1, rw(md, 0xD4BE + sx(W(1))));
  addr_(md, 1, 0x32);
  pw(md, C4(0x2EA), W(1));
}

void md_port_gridCreep(Md* md) {   // $DEF6
  ml(md, 0, rl(md, C4(8)));
  D[0] = adds(md, D[0], 0xFA0, 4);
  cmps(md, D[0], rl(md, C4(0)), 4);
  if(gt(md)) {
    pl(md, C4(8), rl(md, C4(0)));
    D[0] = setb(D[0], 0xFF);
  } else {
    pl(md, C4(8), D[0]);
    D[0] = setb(D[0], 0);
  }
}

// $E02A: the race is over; the music's last part.
static void raceOver(Md* md, uint32_t music, uint32_t ret) {
  A[7] -= 4;
  pl(md, A[7], A[3]);
  md_port_call(md, music, ret);
  A[3] = rl(md, A[7]);
  A[7] += 4;
  wb(md, V(md, -0x6016), 0xFF);
  mw(md, 0, 0);
  jump(md, 0x2511C);
}

void md_port_raceOver(Md* md) {   // $DFFA
  tw(md, V(md, -0x6016));
  if(!eq(md)) return;
  mw(md, 0, var16(md, -0x6B24));
  mw(md, 1, var16(md, -0x6A6C));
  tw(md, V(md, -0x6B6A));
  if(eq(md)) {
    cmps(md, W(0), 2, 2);
    if(!eq(md)) return;
    cmps(md, W(1), 0xA, 2);
    if(!le(md)) return;
    raceOver(md, 0x2525C, 0xE028);
    return;
  }
  mw(md, 2, var16(md, -0x66CC));
  mw(md, 3, var16(md, -0x6614));
  addr_(md, 0, W(2));
  cmps(md, W(0), 2, 2);
  if(!gt(md)) return;
  cmps(md, W(1), 0xA, 2);
  if(!le(md)) {
    cmps(md, W(3), 0xA, 2);
    if(!le(md)) return;
  }
  raceOver(md, 0x2527A, 0xE064);
}

static void nitro(Md* md) {   // $E082
  tw(md, C4(0x1A));
  if(!eq(md)) { pw(md, C4(0xBA), 0); return; }
  mw(md, 0, rw(md, C4(0x2DA)));
  mw(md, 0, W(0) | rw(md, C4(0x2D8)));
  if(!eq(md)) return;
  tw(md, C4(0x2EA));
  if(!eq(md)) { subm(md, C4(0x2EA), 1); return; }
  tw(md, C4(0xBA));
  if(!eq(md)) { subm(md, C4(0xBA), 1); return; }
  btst(md, rb(md, C4(0x30)), 4);
  if(!eq(md)) {
    tb(md, C4(0x2D4));
    if(!eq(md)) {
      // A burst of nitro, and its message (one of the eight at $E104, not the last one).
      subbm(md, C4(0x2D4));
      mw(md, 0, 0);
      mb(md, 0, rb(md, C4(0x298)));
      addr_(md, 0, W(0));
      pw(md, C4(0xBA), rw(md, 0xE0B2 + sx(W(0))));
      mw(md, 0, 4);
      md_port_call(md, 0x25114, 0xE0E4);
      do {
        md_port_call(md, 0x445A, 0xE0EA);
        mw(md, 0, W(0) & 7);
        mb(md, 0, rb(md, 0xE104 + sx(W(0))));
        cmps(md, B(0), rb(md, C4(0x290)), 1);
      } while(eq(md));
      pb(md, C4(0x290), B(0));
      mw(md, 1, 0);
      md_port_call(md, 0x102DC, 0xE102);
      return;
    }
    // None left: the horn.
    tb(md, C4(0x2E6));
    if(!eq(md)) { subbm(md, C4(0x2E6)); return; }
    btst(md, rb(md, C4(0x32)), 4);
    if(!eq(md)) return;
    mb(md, 0, 0xF);
    tw(md, V(md, -0x6B6A));
    if(!eq(md)) addr_(md, 0, W(0));
    pb(md, C4(0x2E6), B(0));
    mw(md, 0, 4);
    md_port_call(md, 0x25114, 0xE134);
  }
  tb(md, C4(0x2E6));
  if(eq(md)) return;
  subbm(md, C4(0x2E6));
}

void md_port_nitro(Md* md) {   // $E068
  tw(md, V(md, -0x6BCE));
  if(!eq(md)) return;
  A[4] = V(md, -0x6B3E);
  call(md, nitro, 0xE076);
  tw(md, V(md, -0x6B6A));
  if(eq(md)) return;
  A[4] = V(md, -0x66E6);
  nitro(md);
}

void md_port_raceClock(Md* md) {   // $E146
  addm(md, V(md, -0x6BA2), 1);
  cmpm(md, V(md, -0x6BA2), 0x200);
  if(eq(md)) pw(md, V(md, -0x6BA2), 0x100);
}

void md_port_counters(Md* md) {   // $E15A
  tw(md, V(md, -0x6A76));
  if(!eq(md)) addm(md, V(md, -0x6A76), 1);
  tw(md, V(md, -0x661E));
  if(!eq(md)) addm(md, V(md, -0x661E), 1);
}

// A player past the line: its place, and the "finished" sound.
static void finish(Md* md, uint32_t car, uint32_t ret) {
  tw(md, car + 0x1A);
  if(!eq(md)) {
    nzl(md, rl(md, car + 0xCE));
    if(!eq(md)) return;
    pl(md, car + 0xCE, 1);
  }
  pw(md, car + 0x1A, 2);
  addr_(md, 3, 1);
  pw(md, A[1], var16(md, -0x6050));
  A[1] += 2;
  addm(md, V(md, -0x6050), 1);
  A[7] -= 2;
  pw(md, A[7], W(0));
  mw(md, 0, 0x29);
  md_port_call(md, 0x25114, ret);
  mw(md, 0, rw(md, A[7]));
  A[7] += 2;
  tw(md, car + 0xC8);
  if(!eq(md)) return;
  pw(md, car + 0xC8, 1);
}

void md_port_finishOrder(Md* md) {   // $E1DE (bra.w $E22C)
  A[2] = V(md, -0x6B3E);
  A[4] = V(md, -0x66E6);
  A[1] = V(md, -0x6D3E);
  mw(md, 3, var16(md, -0x6D42));
  mw(md, 2, W(3));
  addr_(md, 2, W(2));
  A[1] += sx(W(2));
  A[0] = V(md, -0x7ECC);
  mw(md, 1, var16(md, -0x6D40));
  mw(md, 2, W(1));
  mw(md, 4, W(2));
  addr_(md, 2, W(4));
  addr_(md, 2, W(4));
  D[2] = setlo(D[2], (uint16_t) shifts(md, W(2), 2, 0, true, 2));
  A[0] += sx(W(2));
  ml(md, 0, rl(md, V(md, -0x6B96)));
  cmpm(md, V(md, -0x6A6C), 0xB);
  if(cs(md)) {
    cmps(md, D[0], rl(md, A[2]), 4);
    if(mi(md)) finish(md, A[2], 0xE29A);
  }
  tw(md, V(md, -0x6B6A));
  if(!eq(md)) {
    cmpm(md, V(md, -0x6614), 0xB);
    if(cs(md)) {
      cmps(md, D[0], rl(md, A[4]), 4);
      if(mi(md)) finish(md, A[4], 0xE2EE);
    }
  }
  // $E2FC: the opponents past the line.
  for(;;) {
    mw(md, 2, var16(md, -0x628A));
    addr_(md, 2, 1);
    cmps(md, W(1), W(2), 2);
    if(eq(md)) break;
    cmps(md, D[0], rl(md, A[0]), 4);
    A[0] += 4;
    if(!mi(md)) break;
    pw(md, A[1], var16(md, -0x6050));
    A[1] += 2;
    addm(md, V(md, -0x6050), 1);
    addr_(md, 1, 1);
    addr_(md, 3, 1);
    A[0] += 8;
  }
  pw(md, V(md, -0x6D40), W(1));
  pw(md, V(md, -0x6D42), W(3));
  cmpm(md, V(md, -0x6D42), 0xA);
  if(cs(md)) return;
  cmpm(md, V(md, -0x6A6C), 0xB);
  if(!cs(md)) pw(md, A[2] + 0x1A, 1);
  cmpm(md, V(md, -0x6614), 0xB);
  if(!cs(md)) pw(md, A[4] + 0x1A, 1);
}

void md_port_raceEnd(Md* md) {   // $E1E2 (bra.w $E1E6)
  bool over = false;
  tw(md, V(md, -0x6B24));
  if(!eq(md)) {
    tw(md, V(md, -0x6B30));
    over = eq(md);
    if(over) {
      tw(md, V(md, -0x6B6A));
      if(!eq(md)) {
        tw(md, V(md, -0x66CC));
        over = !eq(md);
        if(over) { tw(md, V(md, -0x66D8)); over = eq(md); }
      }
    }
  }
  if(over) {
    ml(md, 0, 1);
    cmpm(md, V(md, -0x6A6C), 0xB);
    if(cs(md)) ml(md, 0, 2);
    tw(md, V(md, -0x6B6A));
    if(!eq(md)) {
      cmpm(md, V(md, -0x6614), 0xB);
      if(cs(md)) ml(md, 0, 2);
    }
  } else {
    ml(md, 0, 0);
  }
  pw(md, V(md, -0x6CD0), W(0));
}

static void placing(Md* md) {   // $E3F8: d4 = 1 + the cars ahead of d0 (d1 the other player)
  ml(md, 4, 1);
  A[0] = V(md, -0x7ECC);
  mw(md, 7, var16(md, -0x628A));
  for(;;) {
    cmps(md, D[0], rl(md, A[0]), 4);
    if(cs(md)) addr_(md, 4, 1);
    A[0] += 0xC;
    uint16_t n = (uint16_t) (W(7) - 1);
    D[7] = setlo(D[7], n);
    if(n == 0xFFFF) break;
  }
  cmps(md, D[0], D[1], 4);
  if(cs(md)) addr_(md, 4, 1);
}

static void placeMessage(Md* md) {   // $E3A6
  mw(md, 0, 0x29);
  md_port_call(md, 0x250E2, 0xE3B2);
  nzw(md, W(0));
  if(!mi(md)) {
    for(;;) {
      md_port_call(md, 0x445A, 0xE3BC);
      nzw(md, W(0));
      if(mi(md)) break;
      mw(md, 1, W(0));
      mw(md, 1, W(1) & 0x60);
      if(!eq(md)) break;
      mw(md, 0, W(0) & 3);
      mb(md, 0, rb(md, 0xE3F4 + sx(W(0))));
      cmps(md, B(0), rb(md, C4(0x291)), 1);
      if(eq(md)) continue;
      mw(md, 1, 2);
      md_port_call(md, 0x102DC, 0xE3DE);
      nzw(md, W(0));
      if(eq(md)) return;
      pb(md, C4(0x291), B(0));
      return;
    }
  }
  mw(md, 0, 0xFFFF);
  mw(md, 1, 0);
  jump(md, 0x102DC);
}

void md_port_placings(Md* md) {   // $E348
  bool p1 = true;
  nzl(md, rl(md, V(md, -0x6A70)));
  if(!eq(md)) { tw(md, V(md, -0x6B24)); p1 = eq(md); }
  if(p1) {
    ml(md, 0, rl(md, V(md, -0x6B3E)));
    ml(md, 1, rl(md, V(md, -0x66E6)));
    call(md, placing, 0xE360);
    mw(md, 0, var16(md, -0x6A6C));
    pw(md, V(md, -0x6A6C), W(4));
    A[4] = V(md, -0x6B3E);
    subr_(md, 0, W(4));
    if(!eq(md)) call(md, placeMessage, 0xE374);
  }
  tw(md, V(md, -0x6B6A));
  if(eq(md)) return;
  nzl(md, rl(md, V(md, -0x6618)));
  if(!eq(md)) {
    tw(md, V(md, -0x66CC));
    if(!eq(md)) return;
  }
  ml(md, 0, rl(md, V(md, -0x66E6)));
  ml(md, 1, rl(md, V(md, -0x6B3E)));
  call(md, placing, 0xE390);
  mw(md, 0, var16(md, -0x6614));
  pw(md, V(md, -0x6614), W(4));
  A[4] = V(md, -0x66E6);
  subr_(md, 0, W(4));
  if(!eq(md)) call(md, placeMessage, 0xE3A4);
}

void md_port_tasks(Md* md) {   // $E418
  mw(md, 7, var16(md, -0x5CD4));
  if(eq(md)) return;
  subr_(md, 7, 1);
  A[0] = V(md, -0x5CD2);
  for(;;) {
    A[1] = rl(md, A[0] + 0xC);
    md_port_call(md, A[1], 0xE42C);
    A[0] += 0x10;
    uint16_t n = (uint16_t) (W(7) - 1);
    D[7] = setlo(D[7], n);
    if(n == 0xFFFF) break;
  }
}

// ---------------------------------------------------------------------------------------
// $DB02: the race's logic, once a frame from the vertical blank ($4714).
//
// - -$6B9C: 1 at 50 frames a second (the VDP's status); the frame counters -$6D64, -$6BCA
//   (in the demo, -$60D2 ends it after 1000 frames);
// - the pause (-$60D6, bit 0 player 1, bit 1 player 2): Start pressed (bit 7 of -$685F or
//   -$6407, not held the frame before at -$6860 / -$6408) pauses for at least $14 frames
//   (-$60D4) with the music's pause ($25032), pressed again it goes on ($25078); in the
//   demo Start ends it (-$60D0); paused, the cars only keep to the road ($D644);
// - racing: the collisions ($91B0, $93E4); the countdown at the start (-$6BA2 negative:
//   the steps of -$6047 by the jump table at $DD2E, with -$6046 their frames: messages
//   5 to 8, the lights' sounds, the revs on the grid and the start); then the race's clock,
//   the tasks, the opponents and the cars; once the race is over (-$60D0 counts down from
//   $96) only the tasks and the opponents;
// - -$6A9A / -$6642: each player's position on the road for the drawing.
//
// $DC5A to $DCC2 (a second test of the demo's end) is never reached: the code before it
// branches past it. The music ($25032, $25078, $252CC), the sounds ($25114) and the
// messages ($102DC) run in the original.

static void bsetmw(Md* md, uint32_t a, uint16_t bits) { pw(md, a, (uint16_t) (rw(md, a) | bits)); }
static void startHeld(Md* md, int32_t now) { btst(md, rb(md, V(md, now)), 7); }

// The countdown's messages, for each player.
static void message(Md* md, uint16_t n, uint32_t ret1, uint32_t ret2) {
  mw(md, 0, n);
  A[4] = V(md, -0x6B3E);
  mw(md, 1, 0);
  md_port_call(md, 0x102DC, ret1);
  tw(md, V(md, -0x6B6A));
  if(eq(md)) return;
  mw(md, 0, n);
  A[4] = V(md, -0x66E6);
  mw(md, 1, 0);
  md_port_call(md, 0x102DC, ret2);
}

// Each player's car on the grid: $D446 or $D492, then $D644 and $CDEA.
static void grid(Md* md, void (*first)(Md*), uint32_t r1, uint32_t r2, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6) {
  A[4] = V(md, -0x6B3E);
  call(md, first, r1);
  call(md, md_port_carRoad, r2);
  call(md, md_port_carTimers, r3);
  tw(md, V(md, -0x6B6A));
  if(eq(md)) return;
  A[4] = V(md, -0x66E6);
  call(md, first, r4);
  call(md, md_port_carRoad, r5);
  call(md, md_port_carTimers, r6);
}
static void revs(Md* md) { grid(md, md_port_gridRevs, 0xDE8A, 0xDE8E, 0xDE92, 0xDEA2, 0xDEA6, 0xDEAA); }
static void subb(Md* md, int32_t off) { wb(md, V(md, off), (uint8_t) subs(md, rb(md, V(md, off)), 1, 1)); }

// $DE32: a light's sound on its frame (d1), then the next frame.
static void light(Md* md, uint16_t snd, uint16_t at) {
  A[7] -= 4;
  ww(md, A[7], W(0));
  ww(md, A[7] + 2, W(1));
  mw(md, 0, snd);
  mw(md, 1, at);
  cmps(md, B(1), rb(md, V(md, -0x6046)), 1);
  if(eq(md)) md_port_call(md, 0x25114, 0xDE3E);
  D[0] = sx(rw(md, A[7]));
  D[1] = sx(rw(md, A[7] + 2));
  A[7] += 4;
}

// False when the table sent it elsewhere (then that code has returned to the caller).
static bool countdown(Md* md) {
  mw(md, 0, 0);
  mb(md, 0, rb(md, V(md, -0x6047)));
  D[0] = setlo(D[0], (uint16_t) shifts(md, W(0), 2, 1, true, 2));
  A[0] = rl(md, 0xDD2E + sx(W(0)));
  switch(A[0]) {
  case 0xDD62: message(md, 5, 0xDD72, 0xDD8A); goto wait60;
  case 0xDD8E: message(md, 6, 0xDD9E, 0xDDB4); goto wait60;
  case 0xDDB6: message(md, 7, 0xDDC6, 0xDDDC); goto wait60;
  case 0xDDDE: message(md, 8, 0xDDEE, 0xDE04); wb(md, V(md, -0x6046), 0x1E); nzb(md, 0x1E); goto next;
  case 0xDE0C:
  wait60:
    wb(md, V(md, -0x6046), 0x3C);
    nzb(md, 0x3C);
  next:
    subb(md, -0x6047);
    revs(md);
    return true;
  case 0xDE18: light(md, 0x19, 1); goto tick;
  case 0xDE26: light(md, 0x18, 0x14); goto tick;
  case 0xDE42:
  tick:
    subb(md, -0x6046);
    if(eq(md)) subb(md, -0x6047);
    revs(md);
    return true;
  case 0xDE4E:
    // The start.
    subb(md, -0x6047);
    pw(md, V(md, -0x6BA2), 0);
    grid(md, md_port_gridStart, 0xDE5E, 0xDE62, 0xDE66, 0xDE76, 0xDE7A, 0xDE7E);
    return true;
  case 0xDEAE: {
    // Each car creeps up to its place; the next step once both are there.
    A[4] = V(md, -0x6B3E);
    call(md, md_port_gridCreep, 0xDEB6);
    A[7] -= 2;
    ww(md, A[7], W(0));
    nzw(md, W(0));
    call(md, md_port_carRoad, 0xDEBC);
    call(md, md_port_carTimers, 0xDEC0);
    mw(md, 0, rw(md, A[7]));
    A[7] += 2;
    tw(md, V(md, -0x6B6A));
    if(!eq(md)) {
      A[4] = V(md, -0x66E6);
      A[7] -= 2;
      ww(md, A[7], W(0));
      nzw(md, W(0));
      call(md, md_port_gridCreep, 0xDED2);
      A[7] -= 2;
      ww(md, A[7], W(0));
      nzw(md, W(0));
      call(md, md_port_carRoad, 0xDED8);
      call(md, md_port_carTimers, 0xDEDC);
      mw(md, 1, rw(md, A[7]));
      mw(md, 0, rw(md, A[7] + 2));
      A[7] += 4;
      mw(md, 0, W(0) & W(1));
    }
    nzb(md, B(0));
    if(eq(md)) return true;
    subb(md, -0x6047);
    wb(md, V(md, -0x6046), 0x32);
    nzb(md, 0x32);
    return true;
  }
  default:
    jump(md, A[0]);
    return false;
  }
}

// The pause.
static void pause(Md* md) {
  tw(md, V(md, -0x60D0));
  if(!mi(md)) return;
  tw(md, V(md, -0x60D2));
  if(!eq(md)) return;
  tw(md, V(md, -0x6BCE));
  if(!eq(md)) {
    // The demo: Start ends it.
    startHeld(md, -0x6860);
    if(eq(md)) {
      startHeld(md, -0x6408);
      if(eq(md)) return;
    }
    pw(md, V(md, -0x60D0), 1);
    return;
  }
  cmps(md, var16(md, -0x6BA2), 0x64, 2);
  if(lt(md)) return;
  tw(md, V(md, -0x60D4));
  if(!eq(md)) { ww(md, V(md, -0x60D4), (uint16_t) subs(md, var16(md, -0x60D4), 1, 2)); return; }
  mw(md, 0, var16(md, -0x60D6));
  if(eq(md)) {
    // Not paused: Start pauses.
    startHeld(md, -0x685F);
    if(!eq(md)) {
      startHeld(md, -0x6860);
      if(!eq(md)) return;
      tw(md, V(md, -0x6B24));
      if(!eq(md)) return;
      mw(md, 0, W(0) | 1);
      pb(md, V(md, -0x689C), 0);
      pb(md, V(md, -0x689B), 0);
    } else {
      tw(md, V(md, -0x6B6A));
      if(eq(md)) return;
      startHeld(md, -0x6407);
      if(eq(md)) return;
      startHeld(md, -0x6408);
      if(!eq(md)) return;
      tw(md, V(md, -0x66CC));
      if(!eq(md)) return;
      mw(md, 0, W(0) | 2);
      pb(md, V(md, -0x6444), 0);
      pb(md, V(md, -0x6443), 0);
    }
    pw(md, V(md, -0x60D6), W(0));
    pw(md, V(md, -0x60D4), 0x14);
    md_port_call(md, 0x25032, 0xDBCC);
    pw(md, V(md, -0x60D8), 0);
    return;
  }
  // Paused: Start goes on.
  btst(md, D[0], 0);
  if(!eq(md)) {
    startHeld(md, -0x685F);
    if(!eq(md)) {
      startHeld(md, -0x6860);
      if(!eq(md)) return;
      btst(md, D[0], 0);
      D[0] &= ~1u;
      pw(md, V(md, -0x60D6), W(0));
      md_port_call(md, 0x25078, 0xDBF8);
    } else {
      mb(md, 7, rb(md, V(md, -0x6A4A)));
      mb(md, 7, (uint8_t) ~B(7));
      mw(md, 7, W(7) & 0x70);
    }
  }
  tw(md, V(md, -0x6B6A));
  if(eq(md)) return;
  btst(md, D[0], 1);
  if(eq(md)) return;
  startHeld(md, -0x6407);
  if(!eq(md)) {
    startHeld(md, -0x6408);
    if(!eq(md)) return;
    btst(md, D[0], 1);
    D[0] &= ~2u;
    pw(md, V(md, -0x60D6), W(0));
    md_port_call(md, 0x25078, 0xDC2E);
  } else {
    mb(md, 7, rb(md, V(md, -0x65F2)));
    mb(md, 7, (uint8_t) ~B(7));
    mw(md, 7, W(7) & 0x70);
  }
}

// $DF8C: the end of the race, and each player's position for the drawing.
static void finishFrame(Md* md) {
  call(md, md_port_raceOver, 0xDF90);
  tw(md, V(md, -0x60D0));
  if(mi(md)) {
    mw(md, 0, var16(md, -0x6CD0));
    mw(md, 0, W(0) & 1);
    if(!eq(md)) pw(md, V(md, -0x60D0), 0x96);
  } else if(eq(md)) {
    bsetmw(md, V(md, -0x60D2), 1);
    return;
  } else {
    ww(md, V(md, -0x60D0), (uint16_t) subs(md, var16(md, -0x60D0), 1, 2));
  }
  mw(md, 0, var16(md, -0x6B3A));
  swp(md, 0);
  mw(md, 0, var16(md, -0x6B2E));
  mw(md, 2, var16(md, -0x6B0A));
  mw(md, 0, W(0) & 0xFC);
  mw(md, 2, W(2) & 0xFF00);
  mw(md, 0, W(0) | W(2));
  mw(md, 0, W(0) | var16(md, -0x6C32));
  pl(md, V(md, -0x6A9A), D[0]);
  mw(md, 1, var16(md, -0x66E2));
  swp(md, 1);
  mw(md, 1, var16(md, -0x66D6));
  mw(md, 2, var16(md, -0x66B2));
  mw(md, 1, W(1) & 0xFC);
  mw(md, 2, W(2) & 0xFF00);
  mw(md, 1, W(1) | W(2));
  mw(md, 1, W(1) | var16(md, -0x6C30));
  pl(md, V(md, -0x6642), D[1]);
}

static void tasksAndOpponents(Md* md, uint32_t r1, uint32_t r2) {
  call(md, md_port_tasks, r1);
  call(md, md_port_opponents, r2);
}

void md_port_raceLogic(Md* md) {   // $DB02
  mw(md, 0, rw(md, A[6] + 4));
  mw(md, 0, W(0) & 1);
  pw(md, V(md, -0x6B9C), W(0));
  ww(md, V(md, -0x6D64), (uint16_t) adds(md, var16(md, -0x6D64), 1, 2));
  ww(md, V(md, -0x6BCA), (uint16_t) adds(md, var16(md, -0x6BCA), 1, 2));
  tw(md, V(md, -0x6BCE));
  if(!eq(md)) {
    cmps(md, var16(md, -0x6BCA), 0x3E8, 2);
    if(!mi(md)) pw(md, V(md, -0x60D2), 1);
  }
  call(md, md_port_counters, 0xDB2E);
  call(md, md_port_pads, 0xDB32);
  pause(md);
  // $DCC4
  mw(md, 0, var16(md, -0x5FFC));
  if(!eq(md)) {
    subr_(md, 0, 1);
    pw(md, V(md, -0x5FFC), W(0));
  }
  tw(md, V(md, -0x60D6));
  if(!eq(md)) {
    // Paused.
    A[4] = V(md, -0x6B3E);
    call(md, md_port_carRoad, 0xDCDE);
    tw(md, V(md, -0x6B6A));
    if(!eq(md)) {
      A[4] = V(md, -0x66E6);
      call(md, md_port_carRoad, 0xDCEE);
    }
    finishFrame(md);
    return;
  }
  tw(md, V(md, -0x6CD0));
  if(eq(md)) md_port_call(md, 0x252CC, 0xDCFE);
  call(md, md_port_collideP1, 0xDD02);
  call(md, md_port_collideP2, 0xDD06);
  tw(md, V(md, -0x60D0));
  if(!mi(md)) {
    tasksAndOpponents(md, 0xDF30, 0xDF34);
  } else {
    cmps(md, var16(md, -0x6CD0), 2, 2);
    if(eq(md)) {
      call(md, md_port_raceClock, 0xDF1C);
      bsetmw(md, V(md, -0x6CD0), 1);
      tasksAndOpponents(md, 0xDF26, 0xDF2A);
    } else {
      tw(md, V(md, -0x6BA2));
      if(mi(md)) {
        if(!countdown(md)) return;
      } else {
        call(md, md_port_raceClock, 0xDF3A);
        tw(md, V(md, -0x6B9C));
        if(eq(md)) wl(md, V(md, -0x6050), adds(md, rl(md, V(md, -0x6050)), 0xD555, 4));
        else ww(md, V(md, -0x6050), (uint16_t) adds(md, var16(md, -0x6050), 1, 2));
        ml(md, 0, rl(md, V(md, -0x6D16)));
        addr_(md, 0, 1);
        cmps(md, W(0), 5, 2);
        if(eq(md)) {
          mw(md, 0, 0);
          swp(md, 0);
          addr_(md, 0, 1);
          swp(md, 0);
        }
        pl(md, V(md, -0x6D16), D[0]);
        tasksAndOpponents(md, 0xDF6A, 0xDF6E);
        tw(md, V(md, -0x6CD0));
        if(eq(md)) {
          call(md, md_port_carLogicP1, 0xDF78);
          call(md, md_port_carLogicP2, 0xDF7C);
          call(md, md_port_finishOrder, 0xDF80);
          call(md, md_port_raceEnd, 0xDF84);
          call(md, md_port_placings, 0xDF88);
          call(md, md_port_nitro, 0xDF8C);
        }
      }
    }
  }
  finishFrame(md);
}
