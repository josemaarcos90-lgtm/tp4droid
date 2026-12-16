// The Mega Drive Top Gear 2's weather, translated from its 68000 code (see md_port.h).
//
// $87EA (player 1) and $87FC (player 2): the rain, on tracks whose flags have bit 5 (-$5FF0).
// Each of the frame's sprites gets a rain streak's position: x from the frame counter
// (-$6054, times 31, low byte) less $100 once the streak has gone through, and a sideways
// drift that grows by -$5FF6 (the wind) each sprite, into the list at -$4B9E (-$4A02).
// $887C: the lightning, on tracks with bit 7 (-$5FF4): when no flash is counting down
// (-$60F6), a random number ($4430) picks, unless it matches the track's mask (-$60F4), how
// long until the next one (15 to 46 frames); the vertical interrupt flashes the palette.
//
// Every register and flag ends as the original leaves them.

#include "flags.h"
#include "port.h"

#define D md->cpu.d
#define A md->cpu.a

static void movew(Md* md, uint32_t* r, uint16_t v) { *r = setlo(*r, v); nzw(md, v); }

static void rain(Md* md) {
  movew(md, &D[0], var16(md, -0x6054));
  movew(md, &D[1], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  movew(md, &D[2], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  movew(md, &D[3], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  movew(md, &D[4], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[2])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[3])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[4])));
  D[0] = setlo(D[0], lo(D[0]) & 0xFF);
  nzw(md, lo(D[0]));
  movew(md, &D[3], var16(md, -0x5FF6));
  D[3] = sx(lo(D[3]));
  nzl(md, D[3]);
  D[3] = lsll(md, D[3], 2);
  D[5] = 0;
  nzl(md, 0);
  movew(md, &D[1], 2);
  movew(md, &D[2], 6);
  movew(md, &D[7], var16(md, -0x6C4C));
  D[7] = setlo(D[7], subw(md, lo(D[7]), 1));
  movew(md, &D[4], 0x180);
  D[4] = setlo(D[4], subw(md, lo(D[4]), lo(D[6])));
  D[4] = setlo(D[4], subw(md, lo(D[4]), lo(D[0])));
  bool through = false;
  do {
    if(!through) {
      D[0] = setlo(D[0], subw(md, lo(D[0]), 1));
      if(flag(md, FN)) {
        through = true;
        D[4] = setlo(D[4], subw(md, lo(D[4]), 0x100));
      }
    }
    ww(md, A[1], lo(D[5]));
    A[1] += 2 + sx(lo(D[1]));
    ww(md, A[0], lo(D[4]));
    A[0] += 2 + sx(lo(D[2]));
    D[5] = swapl(md, D[5]);
    D[5] = addl(md, D[5], D[3]);
    D[5] = swapl(md, D[5]);
    D[7] = setlo(D[7], (uint16_t) (lo(D[7]) - 1));
  } while(lo(D[7]) != 0xFFFF);
}

void md_port_rainP1(Md* md) {
  A[0] = rl(md, A3(md, -0x60EE)) + 0x38;
  A[1] = A3(md, -0x4B9E);
  movew(md, &D[6], 7);
  rain(md);
}

void md_port_rainP2(Md* md) {
  A[0] = rl(md, A3(md, -0x60EE)) + 0x370;
  A[1] = A3(md, -0x4A02);
  movew(md, &D[6], 0x6E);
  rain(md);
}

// $4430 and $445A: the next random number (the seed, -$606A for the weather and -$6068 for
// the race, times 1497, plus $29); d1 and d2 come back sign-extended (movem.w).
static void nextRandom(Md* md, int32_t seed) {
  uint16_t k1 = lo(D[1]), k2 = lo(D[2]);
  movew(md, &D[0], var16(md, seed));
  movew(md, &D[1], lo(D[0]));
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 4));
  movew(md, &D[2], lo(D[0]));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[0])));
  D[2] = setlo(D[2], subw(md, lo(D[2]), lo(D[1])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[2])));
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 3));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
  D[0] = setlo(D[0], lslw(md, lo(D[0]), 2));
  D[0] = setlo(D[0], addw(md, lo(D[0]), lo(D[1])));
  D[0] = setlo(D[0], addw(md, lo(D[0]), 0x29));
  ww(md, A3(md, seed), lo(D[0]));
  nzw(md, lo(D[0]));
  D[1] = sx(k1);
  D[2] = sx(k2);
}
void md_port_random(Md* md) { nextRandom(md, -0x606A); }      // $4430
void md_port_raceRandom(Md* md) { nextRandom(md, -0x6068); }  // $445A

void md_port_lightning(Md* md) {
  nzw(md, var16(md, -0x60F6));
  if(!eq(md)) return;
  md_port_random(md);
  movew(md, &D[1], lo(D[0]));
  D[1] = setlo(D[1], lo(D[1]) & var16(md, -0x60F4));
  nzw(md, lo(D[1]));
  if(!eq(md)) return;
  D[0] = setlo(D[0], lo(D[0]) & 0x1F);
  D[0] = setlo(D[0], addw(md, lo(D[0]), 0xF));
  ww(md, A3(md, -0x60F6), lo(D[0]));
  nzw(md, lo(D[0]));
}
