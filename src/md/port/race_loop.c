// The Mega Drive Top Gear 2's race loop, translated from its 68000 code (see md_port.h).
//
// From $65EE on, once the race is set up, the game builds a frame ($67B6), waits until the
// vertical interrupt has sent it (-$5FE4 back to 0), and goes round again until the race is
// over (-$60D2). Then the picture fades to black: one more frame, the 128 bytes of colours
// at $FF8BFE (the fade's target) cleared, and frames until the vertical interrupt's fade
// ($665A: -$5FEE = 2, its step -$610C, its state -$610E) says it is done (-$610E negative).
// After each wait, -$6BC6 goes to -$5FB8 and starts from 0 again.
//
// The waits take time, and only an interrupt ends them, so they stay with the machine: each
// function here is the stretch from one wait to the next (MD_CALL_WAIT), and leaves the
// 68000's pc at the wait it comes to ($65F2, $661C, $6640), or at the loop's rts ($6656).
//
// Every register and flag ends as the original leaves them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a

static void pw(Md* md, int32_t off, uint16_t v) { ww(md, A3(md, off), v); nzw(md, v); }

// bsr $67B6, then on to the wait (or the code) after it.
static void frame(Md* md, uint32_t next) {
  A[7] -= 4;
  wl(md, A[7], next);
  md_port_raceFrame(md);
  A[7] += 4;
  md->cpu.pc = next;
}

// After a wait, the picture sent: what -$6BC6 counted meanwhile is kept in -$5FB8.
static void sent(Md* md) {
  pw(md, -0x5FB8, var16(md, -0x6BC6));
  pw(md, -0x6BC6, 0);
}

void md_port_raceLoop(Md* md) {   // $65EE
  frame(md, 0x65F2);
}

void md_port_raceNext(Md* md) {   // $65F8
  sent(md);
  nzw(md, var16(md, -0x60D2));
  if(eq(md)) { frame(md, 0x65F2); return; }
  // The race is over.
  frame(md, 0x660C);
  A[0] = 0xFF8BFE;
  for(int k = 0; k < 32; k++) {
    wl(md, A[0], 0);
    A[0] += 4;
  }
  nzl(md, 0);
  D[7] = setlo(D[7], 0xFFFF);
  md->cpu.pc = 0x661C;
}

void md_port_fadeStart(Md* md) {   // $6622
  sent(md);
  pw(md, -0x610C, 0);
  pw(md, -0x610E, 1);
  pw(md, -0x5FEE, 2);
  frame(md, 0x6640);
}

void md_port_fadeNext(Md* md) {   // $6646
  sent(md);
  nzw(md, var16(md, -0x610E));
  if(mi(md)) { md->cpu.pc = 0x6656; return; }
  frame(md, 0x6640);
}
