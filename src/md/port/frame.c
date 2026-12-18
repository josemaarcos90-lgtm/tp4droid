// The Mega Drive Top Gear 2's race frame, translated from its 68000 code (see md_port.h).
//
// $67B6 builds one race frame's picture: it resets the sprite list and the frame's flags,
// notes where each car is on the track ($88A2) and keeps the last frame's places ($E170),
// copies the roadside objects' list (-$6CCC to -$7F90), draws the dashboard ($F522), then for
// each player (player 2 first in a two-player race) the road ($7F90), its lines ($8414), its
// scrolls ($8548), its stripes ($79D6), the roadside ($977C) and the weather ($87EA, $887C),
// and last the sprites the dashboard and the messages add ($F37E, $6996, $FF6A, $B85E). Then
// it tells the vertical interrupt the frame is ready (-$5FE4).
// Player 2's roadside ($9FB6) is still the original's, called from here.
//
// Every register and flag ends as the original leaves them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a
#define W(r) lo(D[r])

MdPortView md_port_view;

static uint16_t var(Md* md, int32_t off) { return var16(md, off); }
static void pw(Md* md, uint32_t a, uint16_t v) { ww(md, a, v); nzw(md, v); }
static void pl(Md* md, uint32_t a, uint32_t v) { wl(md, a, v); nzl(md, v); }
static void pb(Md* md, uint32_t a, uint8_t v) { wb(md, a, v); nzb(md, v); }
static void mw(Md* md, int r, uint16_t v) { D[r] = setlo(D[r], v); nzw(md, v); }
static void copyw(Md* md, int32_t from, int32_t to) { pw(md, A3(md, to), var(md, from)); }
static void copyl(Md* md, int32_t from, int32_t to) { pl(md, A3(md, to), rl(md, A3(md, from))); }
static bool dbra(Md* md, int r) { D[r] = setlo(D[r], (uint16_t) (W(r) - 1)); return W(r) != 0xFFFF; }

// jsr / bsr to a translated routine: the return address on the stack while it runs.
static void call(Md* md, MdPortFn* fn, uint32_t ret) {
  A[7] -= 4;
  wl(md, A[7], ret);
  fn(md);
  A[7] += 4;
}

// $88D0 / $8918: a car's track entry by its segment.
static void trackEntry(Md* md, int32_t segment, int32_t to) {
  A[0] = A3(md, -0x1FE6);
  mw(md, 0, var(md, segment));
  A[1] = A3(md, -0x54BE);
  D[0] = setb(D[0], rb(md, A[1] + sx(W(0))));
  nzb(md, (uint8_t) D[0]);
  mw(md, 0, W(0) & 0xFF);
  D[0] = setlo(D[0], lslw(md, W(0), 4));
  A[0] += sx(W(0));
  pl(md, A3(md, to), A[0]);
  pl(md, A3(md, to + 4), A[0]);
}

// A car's place kept unless it is off the track (+$1A: 1, or 2 and up but 2).
static void keepPlace(Md* md, int32_t car) {
  A[2] = A3(md, car);
  nzw(md, var(md, -0x6BA2));
  if(flag(md, FN)) return;
  mw(md, 0, rw(md, A[2] + 0x1A));
  if(!eq(md)) {
    cmpw(md, W(0), 2);
    if(eq(md)) return;
  }
  copyl(md, car, car + 8);
  copyw(md, car + 4, car + 0xC);
}

// $88A2: where the cars are on the track.
void md_port_carPlaces(Md* md) {
  copyw(md, -0x6B30, -0x6AA4);
  copyw(md, -0x66D8, -0x664C);
  keepPlace(md, -0x6B3E);
  trackEntry(md, -0x6B36, -0x6A62);
  nzw(md, var(md, -0x6B6A));
  if(eq(md)) return;
  keepPlace(md, -0x66E6);
  trackEntry(md, -0x66DE, -0x660A);
}

// $E170: the cars' places and the roadside objects' list kept for the next frame.
void md_port_keepFrame(Md* md) {
  copyl(md, -0x6B3E, -0x6AF8);
  copyl(md, -0x6A9A, -0x6AF4);
  copyl(md, -0x6B36, -0x6AF0);
  copyw(md, -0x6B32, -0x6AEC);
  copyw(md, -0x6B1E, -0x6AE6);
  copyw(md, -0x6B2A, -0x6AEA);
  copyw(md, -0x6B28, -0x6AE8);
  copyl(md, -0x66E6, -0x66A0);
  copyl(md, -0x6642, -0x669C);
  copyl(md, -0x66DE, -0x6698);
  copyw(md, -0x66DA, -0x6694);
  copyw(md, -0x66C6, -0x668E);
  copyw(md, -0x66D2, -0x6692);
  copyw(md, -0x66D0, -0x6690);
  A[0] = A3(md, -0x7ECC);
  A[1] = A3(md, -0x6CCC);
  mw(md, 7, var(md, -0x628A));
  do {
    pl(md, A[1], rl(md, A[0])); A[0] += 4; A[1] += 4;
    pw(md, A[1], rw(md, A[0])); A[0] += 2; A[1] += 2;
    A[0] += 6;
  } while(dbra(md, 7));
}

// The car's last places, for the dashboard and the roadside.
static void lastPlaces(Md* md, int32_t car) {
  A[4] = A3(md, car);
  pl(md, A[4] + 0x7C, rl(md, A[4] + 8));
  pw(md, A[4] + 0x80, rw(md, A[4] + 0x52));
  pl(md, A[4] + 0x74, rl(md, A[4]));
  pl(md, A[4] + 0x78, rl(md, A[4] + 0x4A));
  pw(md, A[4] + 0x70, rw(md, A[4] + 0x20));
  pw(md, A[4] + 0x86, rw(md, A[4] + 0x14));
  pw(md, A[4] + 0x84, rw(md, A[4] + 0x16));
}

// Player 1's view: $692E..$696A (or $68EA..$692C), the returns as the original's.
static void viewP1(Md* md, uint32_t base) {
  A[4] = A3(md, -0x6B3E);
  pl(md, A3(md, -0x602E), A[4]);
  pw(md, A3(md, -0x602A), 0);
  call(md, md_port_roadP1, base + 0x12);
  if(md_port_view.smooth) md_port_roadBetween(md);
  call(md, md_port_linesP1, base + 0x18);
  call(md, md_port_scrollsP1, base + 0x1E);
  call(md, md_port_stripesP1, base + 0x24);
  call(md, md_port_roadsideP1, base + 0x28);
  nzb(md, rb(md, A3(md, -0x5FF0)));
  if(!eq(md)) call(md, md_port_rainP1, base + 0x32);
  nzb(md, rb(md, A3(md, -0x5FF4)));
  if(!eq(md)) call(md, md_port_lightning, base + 0x3C);
}

// $67B6: one race frame.
void md_port_raceFrame(Md* md) {
  wb(md, A3(md, -0x6045), 0);
  wb(md, A3(md, -0x6044), 0);
  pw(md, A3(md, -0x6062), 0);
  pw(md, A3(md, -0x605C), 0);
  pw(md, A3(md, -0x683E), 0);
  pw(md, A3(md, -0x63E6), 0);
  pb(md, A3(md, -0x686B), rb(md, A3(md, -0x686C)));
  pb(md, A3(md, -0x6413), rb(md, A3(md, -0x6414)));
  pb(md, A3(md, -0x686C), 0);
  pb(md, A3(md, -0x6414), 0);
  pw(md, A3(md, -0x60BE), 0);
  pw(md, A3(md, -0x60BC), 0);
  pw(md, A3(md, -0x60BA), 0);
  pw(md, A3(md, -0x6130), 0x7F);
  A[0] = A3(md, -0x476E);
  pl(md, A3(md, -0x60F2), A[0]);
  pb(md, A3(md, -0x60C0), 0);
  pb(md, A3(md, -0x60BF), 0);
  call(md, md_port_carPlaces, 0x680A);
  call(md, md_port_keepFrame, 0x6810);
  ww(md, A3(md, -0x6BD0), addw(md, var(md, -0x6BD0), 1));
  copyw(md, -0x612E, -0x6ACC);
  ww(md, A3(md, -0x6BD0), addw(md, var(md, -0x6BD0), 1));
  lastPlaces(md, -0x6B3E);
  lastPlaces(md, -0x66E6);
  A[0] = A3(md, -0x6CCC);
  A[1] = A3(md, -0x7F90);
  mw(md, 7, var(md, -0x628A));
  do {
    pl(md, A[1], rl(md, A[0])); A[0] += 4; A[1] += 4;
    pw(md, A[1], rw(md, A[0])); A[0] += 2; A[1] += 2;
    A[1] += 2;
  } while(dbra(md, 7));
  call(md, md_port_dashboard, 0x6896);
  nzw(md, var(md, -0x6B6A));
  if(!eq(md)) {
    A[4] = A3(md, -0x66E6);
    pl(md, A3(md, -0x602E), A[4]);
    pw(md, A3(md, -0x602A), 1);
    call(md, md_port_roadP2, 0x68B2);
    if(md_port_view.smooth) md_port_roadBetweenP2(md);
    call(md, md_port_linesP2, 0x68B8);
    call(md, md_port_scrollsP2, 0x68BE);
    call(md, md_port_stripesP2, 0x68C4);
    md_port_call(md, 0x9FB6, 0x68C8);
    nzb(md, rb(md, A3(md, -0x5FF0)));
    if(!eq(md)) call(md, md_port_rainP2, 0x68D2);
    nzb(md, rb(md, A3(md, -0x5FF4)));
    if(!eq(md)) call(md, md_port_lightning, 0x68DC);
    copyw(md, -0x6130, -0x600C);
    wb(md, A3(md, -0x6044), 0xFF);
    pw(md, A3(md, -0x60BA), 0);
    viewP1(md, 0x68EA);
    copyw(md, -0x6130, -0x600E);
  } else {
    viewP1(md, 0x692E);
  }
  wb(md, A3(md, -0x6045), 0xFF);
  md_port_view.roomWorld = var(md, -0x6130);
  call(md, md_port_dashboardSprites, 0x6974);
  call(md, md_port_spriteEnd, 0x6978);
  md_port_view.roomDash = var(md, -0x6130);
  call(md, md_port_raceMessages, 0x697E);
  md_port_view.roomAll = var(md, -0x6130);
  call(md, md_port_spriteLinks, 0x6982);
  pb(md, A3(md, -0x5FE4), 1);
  nzw(md, var(md, -0x60D6));
  if(!eq(md)) return;
  ww(md, A3(md, -0x6054), addw(md, var(md, -0x6054), 1));
}
