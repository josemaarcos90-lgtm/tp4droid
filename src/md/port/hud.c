// The Mega Drive Top Gear 2's dashboard, translated from its 68000 code (see md_port.h).
//
// $F522 runs once a race frame, before the picture is sent:
// - $FE8A: the minimap's dots for the cars (and the second player's, mirrored below);
// - the race-state banner's tiles ($A410E, by the players' finishing state) into the list at
//   $FF88AE;
// - for each player ($F5A0, the player's data at a4): the tiles of the rev counter, the speed
//   (three digits from a table of digits), the gear, the position, the damage, the nitro
//   count and the laps, each as a DMA source ($95xx $96xx $97xx) into the list at $FF874E.
//   A bit of d6 marks each entry that changed since the last frame; the bits go to -$607A
//   (-$6076 for player 2) for the vertical interrupt to send only those.
// $FC5E, which redraws the damage tiles when they change, still runs as the original's.
//
// Every register and flag ends as the original leaves them.

#include "../md_port.h"
#include "port.h"

static uint32_t sx(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }
static uint16_t lo(uint32_t v) { return (uint16_t) v; }
static uint32_t setlo(uint32_t r, uint16_t v) { return (r & 0xFFFF0000u) | v; }
static uint32_t swap(uint32_t v) { return (v << 16) | (v >> 16); }

static uint32_t A3(Md* md, int32_t off) { return (md->cpu.a[3] + (uint32_t) off) & 0xFFFFFFu; }
static uint16_t rw(Md* md, uint32_t a) { return md_read16(md, a & 0xFFFFFFu); }
static uint32_t rl(Md* md, uint32_t a) { return md_read32(md, a & 0xFFFFFFu); }
static uint8_t rb(Md* md, uint32_t a) { return md_read8(md, a & 0xFFFFFFu); }
static void ww(Md* md, uint32_t a, uint16_t v) { md_write16(md, a & 0xFFFFFFu, v); }
static void wl(Md* md, uint32_t a, uint32_t v) { md_write32(md, a & 0xFFFFFFu, v); }
static uint16_t var(Md* md, int32_t off) { return rw(md, A3(md, off)); }

// Flags: N and Z of a value, V and C clear (move, tst, or); X kept.
static void nz(Md* md, bool negative, bool zero) {
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x0Fu) | (negative ? 0x08u : 0) | (zero ? 0x04u : 0));
}

// divu.w #n,Dm: quotient in the low word, remainder in the high one; on an overflow the
// register stays as it was.
static uint32_t divu(uint32_t v, uint16_t n) {
  uint32_t q = v / n;
  if(q > 0xFFFF) return v;
  return ((v % n) << 16) | q;
}

// $F79A: one DMA source entry at a0: the address a2 as the VDP's $95/$96/$97 register words.
// A new one sets bit d7 of d6; either way d7 counts on.
static void dmaEntry(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  uint32_t v = a[2] >> 1;
  d[1] = setlo(d[1], (uint16_t) (0x9500 | (v & 0xFF)));
  d[1] = swap(d[1]);
  v >>= 8;
  d[1] = setlo(d[1], (uint16_t) (0x9600 | (v & 0xFF)));
  v >>= 8;
  d[0] = v;
  d[0] = setlo(d[0], (uint16_t) ((lo(d[0]) & 0x7F) | 0x9700));
  if(rl(md, a[0]) == d[1] && rw(md, a[0] + 4) == lo(d[0])) {
    a[0] += 6;
    d[0] = setlo(d[0], 0);
  } else {
    wl(md, a[0], d[1]);
    ww(md, a[0] + 4, lo(d[0]));
    a[0] += 6;
    d[6] |= 1u << (d[7] & 31);
  }
  // addq.w #1,d7: every flag.
  uint16_t n = lo(d[7]), r = (uint16_t) (n + 1);
  d[7] = setlo(d[7], r);
  uint16_t f = (r & 0x8000 ? 0x08 : 0) | (r == 0 ? 0x04 : 0) | (n == 0x7FFF ? 0x02 : 0) | (n == 0xFFFF ? 0x11 : 0);
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | f);
}

// bsr: the return address on the stack while it runs.
static void call(Md* md, void (*fn)(Md*), uint32_t ret) {
  md->cpu.a[7] -= 4;
  wl(md, md->cpu.a[7], ret);
  fn(md);
  md->cpu.a[7] += 4;
}

// $F78E: digit d0's tiles (0 blank, 1..10 the digits 0..9).
static void digit(Md* md) {
  uint32_t* d = md->cpu.d;
  md->cpu.a[2] = 0xA104E;
  d[0] = setlo(d[0], (uint16_t) ((lo(d[0]) << 6) + 8));
  md->cpu.a[2] += sx(lo(d[0]));
  dmaEntry(md);
}

static void entries(Md* md, int n, uint16_t step, uint32_t firstRet) {
  for(int i = 0; i < n; i++) {
    if(i) md->cpu.a[2] += step;
    call(md, dmaEntry, firstRet + (uint32_t) i * 8);
  }
}

// $F5A0: one player's dashboard (data at a4), entries from a0.
static void player(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  uint32_t p = a[4];
  d[6] = 0;
  d[7] = setlo(d[7], 0);
  // The rev counter: six rows.
  d[0] = (uint32_t) rw(md, p + 0x2A) * 0xC7FFu;
  d[0] = swap(d[0]);
  if((int16_t) lo(d[0]) >= 0x1800) d[0] = setlo(d[0], 0x1800);
  d[0] = setlo(d[0], (uint16_t) ((lo(d[0]) & 0x1E00) >> 1));
  d[1] = setlo(d[1], lo(d[0]));
  d[0] = setlo(d[0], (uint16_t) ((lo(d[0]) >> 2) + lo(d[1])));
  a[2] = 0xA15CE + sx(lo(d[0]));
  static const uint32_t revRet[6] = {0xF5D0, 0xF5D8, 0xF5E0, 0xF5E8, 0xF5F0, 0xF5F8};
  static const uint16_t revStep[6] = {0, 0x40, 0x40, 0x40, 0x40, 0x20};
  for(int i = 0; i < 6; i++) { a[2] += revStep[i]; call(md, dmaEntry, revRet[i]); }
  // The speed, in three digits.
  d[0] = setlo(d[0], rw(md, p + 0xE));
  d[1] = setlo(d[1], lo(d[0]));
  d[0] = setlo(d[0], (uint16_t) ((uint16_t) (lo(d[0]) * 2 + lo(d[1])) >> 7));
  d[1] = setlo(d[1], rw(md, p + 0x2FA) != 0 ? 0x6AD : 0x423);
  d[0] = (uint32_t) lo(d[0]) * lo(d[1]);
  d[0] = divu(d[0], 0x3E8);
  d[0] = sx(lo(d[0]));
  d[0] = divu(d[0], 0xA);
  d[0] = swap(d[0]);
  d[2] = setlo(d[2], lo(d[0]));
  d[0] = swap(d[0]);
  d[0] = sx(lo(d[0]));
  d[0] = divu(d[0], 0xA);
  d[0] = swap(d[0]);
  d[3] = setlo(d[3], lo(d[0]));
  d[0] = swap(d[0]);
  if(lo(d[0]) != 0) {
    d[0] = setlo(d[0], (uint16_t) (lo(d[0]) + 1));
    call(md, digit, 0xF63A);
    d[0] = setlo(d[0], (uint16_t) (lo(d[3]) + 1));
    call(md, digit, 0xF642);
    d[0] = setlo(d[0], (uint16_t) (lo(d[2]) + 1));
    call(md, digit, 0xF64A);
  } else {
    call(md, digit, 0xF650);
    d[0] = setlo(d[0], lo(d[3]));
    if(lo(d[0]) != 0) d[0] = setlo(d[0], (uint16_t) (lo(d[0]) + 1));
    call(md, digit, 0xF65C);
    d[0] = setlo(d[0], (uint16_t) (lo(d[2]) + 1));
    call(md, digit, 0xF664);
  }
  // The gear: seven rows.
  a[2] = 0xA260E;
  d[0] = setlo(d[0], (uint16_t) (int16_t) (int8_t) rb(md, p + 0x2D4));
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) << 5));
  d[1] = setlo(d[1], lo(d[0]));
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) * 2));
  d[1] = setlo(d[1], (uint16_t) (lo(d[1]) + lo(d[0])));
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) * 2));
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) + lo(d[1])));
  a[2] += sx(lo(d[0]));
  entries(md, 7, 0x20, 0xF682);
  // The position: six rows, by the car's kind and place.
  d[0] = setlo(d[0], 0);
  d[0] = (d[0] & 0xFFFFFF00u) | rb(md, p + 0x297);
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) * 2));
  d[0] = setlo(d[0], rw(md, 0xF7F2 + sx(lo(d[0]))));
  a[2] = 0xA2ECE + sx(lo(d[0]));
  d[0] = setlo(d[0], (uint16_t) (rw(md, p + 0x26) << 6));
  d[1] = setlo(d[1], lo(d[0]));
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) * 2 + lo(d[1])));
  a[2] += sx(lo(d[0]));
  entries(md, 6, 0x20, 0xF6DE);
  // The damage: its tiles redrawn first when it changed.
  a[2] = p + 0x110;
  d[0] = rl(md, p + 0x108);
  if(d[0] != rl(md, p + 0x10C)) {
    md_port_call(md, 0xFC5E, 0xF718);
    ww(md, a[0], 0);
  }
  call(md, dmaEntry, 0xF71E);
  // The nitro count, up to the car's.
  d[0] = setlo(d[0], rw(md, p + 0xCA));
  if(lo(d[0]) & 0x8000) d[0] = setlo(d[0], 0);
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) + 1));
  d[3] = setlo(d[3], 0);
  a[2] = rl(md, A3(md, -0x5FEC));
  d[3] = (d[3] & 0xFFFFFF00u) | rb(md, a[2] + 7);
  if((int16_t) lo(d[0]) > (int16_t) lo(d[3])) d[0] = setlo(d[0], lo(d[3]));
  d[0] = setlo(d[0], (uint16_t) (lo(d[0]) << 6));
  a[2] = 0xA108E + sx(lo(d[0]));
  call(md, dmaEntry, 0xF746);
  // The laps: two digits, then the word "laps" by how many.
  d[0] = setlo(d[0], rw(md, p + 0xD2));
  d[3] = setlo(d[3], lo(d[0]));
  d[0] = sx(lo(d[0]));
  d[0] = divu(d[0], 0xA);
  d[0] = swap(d[0]);
  d[2] = setlo(d[2], lo(d[0]));
  d[0] = swap(d[0]);
  if(lo(d[0]) != 0) d[0] = setlo(d[0], (uint16_t) (lo(d[0]) + 1));
  call(md, digit, 0xF762);
  d[0] = setlo(d[0], (uint16_t) (lo(d[2]) + 1));
  call(md, digit, 0xF76A);
  if((int16_t) lo(d[3]) >= 4) d[3] = setlo(d[3], 4);
  d[3] = setlo(d[3], (uint16_t) ((uint16_t) (lo(d[3]) - 1) << 3));
  a[2] = rl(md, 0xF7D2 + sx(lo(d[3])));
  call(md, dmaEntry, 0xF780);
  a[2] = rl(md, 0xF7D6 + sx(lo(d[3])));
  call(md, dmaEntry, 0xF788);
  // addq.w #1,-$6D7A(a3): every flag.
  uint16_t n = var(md, -0x6D7A), r = (uint16_t) (n + 1);
  ww(md, A3(md, -0x6D7A), r);
  uint16_t f = (r & 0x8000 ? 0x08 : 0) | (r == 0 ? 0x04 : 0) | (n == 0x7FFF ? 0x02 : 0) | (n == 0xFFFF ? 0x11 : 0);
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | f);
}

// $FF3E: a track segment's minimap cell: the byte at -$54BE, doubled.
static void cell(Md* md) {
  uint32_t* d = md->cpu.d;
  md->cpu.a[2] = A3(md, -0x54BE);
  d[0] = (d[0] & 0xFFFFFF00u) | rb(md, md->cpu.a[2] + sx(lo(d[0])));
  d[0] = setlo(d[0], (uint16_t) ((lo(d[0]) & 0xFF) * 2));
}

// add.b (a1,d0.w),d1 onto a base word: the low byte only.
static uint16_t addByte(uint16_t base, uint8_t b) { return (uint16_t) ((base & 0xFF00) | (uint8_t) (base + b)); }

static void dot(Md* md, uint32_t yAt, uint32_t xAt) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  d[1] = setlo(d[1], addByte(lo(d[7]), rb(md, a[1] + sx(lo(d[0])))));
  ww(md, a[0] + yAt, lo(d[1]));
  d[1] = setlo(d[1], addByte(lo(d[6]), rb(md, a[1] + sx(lo(d[0])) + 1)));
  ww(md, a[0] + xAt, lo(d[1]));
}

// $FE8A: the minimap's sprites at $FF8B76: the car, the leader, and player 2's car.
static void minimap(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  a[0] = 0xFF8B76;
  a[1] = A3(md, -0x5EB4);
  d[6] = setlo(d[6], 0x8A);
  d[7] = setlo(d[7], 0x125);
  d[0] = setlo(d[0], var(md, -0x6ACA));
  call(md, cell, 0xFEA4);
  dot(md, 6, 0);
  // $FF4E: the farthest position in the object list.
  md->cpu.a[7] -= 4;
  wl(md, md->cpu.a[7], 0xFEBA);
  md->cpu.a[7] += 4;
  a[2] = A3(md, -0x7F90);
  d[0] = 0;
  d[2] = setlo(d[2], var(md, -0x628A));
  do {
    d[1] = rl(md, a[2]);
    a[2] += 4;
    if(!((d[1] - d[0]) & 0x80000000u)) d[0] = d[1];
    a[2] += 4;
    d[2] = setlo(d[2], (uint16_t) (lo(d[2]) - 1));
  } while(lo(d[2]) != 0xFFFF);
  d[0] = swap(d[0]);
  call(md, cell, 0xFEBE);
  dot(md, 0xE, 8);
  if(var(md, -0x6B6A) == 0) return;
  d[0] = setlo(d[0], var(md, -0x6672));
  call(md, cell, 0xFEE2);
  dot(md, 0x16, 0x10);
  // The three again, lower down, for player 2's half.
  a[2] = a[0] + 0x18;
  d[7] = setlo(d[7], 0x67);
  for(int i = 0; i < 3; i++) {
    uint32_t from = a[0] + 0x10 - 8 * (uint32_t) i, to = a[2] + 8 * (uint32_t) i;
    d[0] = setlo(d[0], (uint16_t) (rw(md, from) + lo(d[7])));
    ww(md, to, lo(d[0]));
    wl(md, to + 2, rl(md, from + 2));
    ww(md, to + 6, rw(md, from + 6));
  }
}

void md_port_dashboard(Md* md) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  call(md, minimap, 0xF526);
  // The banner: by whether the players have finished.
  d[2] = setlo(d[2], 0);
  d[0] = setlo(d[0], (uint16_t) (var(md, -0x6A6C) - 1));
  if(lo(d[0]) == 0) d[2] = setlo(d[2], (uint16_t) (lo(d[2]) + 1));
  if(var(md, -0x6B6A) != 0) {
    d[1] = setlo(d[1], var(md, -0x6614));
    if(lo(d[2]) != 0) {
      d[1] = setlo(d[1], (uint16_t) (lo(d[1]) - 2));
      if(lo(d[1]) == 0) d[2] = setlo(d[2], (uint16_t) (lo(d[2]) + 1));
    } else {
      d[1] = setlo(d[1], (uint16_t) (lo(d[1]) - 1));
      if(lo(d[1]) == 0) {
        d[2] = setlo(d[2], (uint16_t) (lo(d[2]) + 1));
        d[0] = setlo(d[0], (uint16_t) (lo(d[0]) - 1));
        if(lo(d[0]) == 0) d[2] = setlo(d[2], (uint16_t) (lo(d[2]) + 1));
      }
    }
  }
  d[2] = setlo(d[2], (uint16_t) (lo(d[2]) << 7));
  a[2] = rl(md, 0xF55A) + sx(lo(d[2]));
  a[0] = 0xFF88AE;
  d[6] = 0;
  d[7] = setlo(d[7], 0);
  call(md, dmaEntry, 0xF56E);
  ww(md, a[0], lo(d[6]));
  // Each player's gauges.
  a[0] = 0xFF874E;
  a[4] = A3(md, -0x6B3E);
  d[5] = rl(md, A3(md, -0x607A));
  call(md, player, 0xF580);
  d[5] |= d[6];
  wl(md, A3(md, -0x607A), d[5]);
  uint16_t two = var(md, -0x6B6A);
  nz(md, (two & 0x8000) != 0, two == 0);
  if(two == 0) return;
  a[4] = A3(md, -0x66E6);
  d[5] = rl(md, A3(md, -0x6076));
  call(md, player, 0xF598);
  d[5] |= d[6];
  wl(md, A3(md, -0x6076), d[5]);
  nz(md, (d[5] & 0x80000000u) != 0, d[5] == 0);
}

// $F4EC: d0's word into 88 places at a0, each 2 + d6 bytes apart.
static void fill(Md* md, uint32_t at, uint16_t v, uint16_t gap) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  a[0] = at;
  d[0] = setlo(d[0], v);
  d[6] = setlo(d[6], gap);
  for(int i = 0; i < 88; i++) {
    ww(md, a[0], v);
    a[0] += 2 + sx(gap);
  }
  d[7] = setlo(d[7], 0xFFFF);
}

// Sprites from a1 (n of them, 8 bytes each, read backwards) onto the end of the sprite list
// at -$60F2, below its count -$6130 (never under n); the count drops by n unless that goes
// under -$612A. Flags: the cmp.w's, or the move's when the count is stored.
static void sprites(Md* md, uint32_t from, uint16_t n) {
  uint32_t* d = md->cpu.d;
  uint32_t* a = md->cpu.a;
  a[1] = from;
  a[2] = rl(md, A3(md, -0x60F2));
  d[3] = setlo(d[3], var(md, -0x6130));
  if((int16_t) lo(d[3]) <= (int16_t) n) d[3] = setlo(d[3], n);
  d[0] = setlo(d[0], (uint16_t) (lo(d[3]) << 3));
  a[2] += sx(lo(d[0]));
  for(int i = 0; i < n * 2; i++) {
    a[1] -= 4;
    a[2] -= 4;
    wl(md, a[2], rl(md, a[1]));
  }
  uint16_t v = lo(d[3]), r = (uint16_t) (v - n);
  d[3] = setlo(d[3], r);
  bool x = v < n;                                   // subq / subi: X is the borrow
  uint16_t m = var(md, -0x612A), c = (uint16_t) (r - m);
  bool neg = (c & 0x8000) != 0;
  bool ov = (((r ^ m) & (r ^ c)) & 0x8000) != 0;
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | (x ? 0x10 : 0) | (neg ? 0x08 : 0) | (c == 0 ? 0x04 : 0) | (ov ? 0x02 : 0) | (r < m ? 0x01 : 0));
  if(neg == ov) {                                   // bge: the move sets N and Z again
    ww(md, A3(md, -0x6130), r);
    nz(md, (r & 0x8000) != 0, r == 0);
  }
}

// $F37E: the dashboard's sprites (the minimap's, $FE8A's) into the sprite list, or, while
// they're hidden (-$686C clear), the tile columns that blank them; the same for player 2,
// and in one player's race the leader's marker.
void md_port_dashboardSprites(Md* md) {
  uint32_t* a = md->cpu.a;
  if(var(md, -0x686C) == 0) {
    fill(md, A3(md, -0x4B86), 0, 2);
    fill(md, rl(md, A3(md, -0x60EE)) + 0x68, 0xFFF2, 6);
  } else {
    a[4] = A3(md, -0x6B3E);
    sprites(md, 0xFF8B26, 10);
  }
  if(var(md, -0x6B6A) != 0) {
    if(var(md, -0x6414) == 0) {
      fill(md, A3(md, -0x49EA), 0x100, 2);
      fill(md, rl(md, A3(md, -0x60EE)) + 0x3A0, 0xFF8B, 6);
    } else {
      a[4] = A3(md, -0x66E6);
      sprites(md, 0xFF8B76, 10);
    }
    sprites(md, 0xFF8BA6, 6);
  } else {
    if(var(md, -0x60BE) != 0) {
      fill(md, A3(md, -0x49E6), 0x100, 2);
      fill(md, rl(md, A3(md, -0x60EE)) + 0x3A8, 0xFF8A, 6);
    }
    sprites(md, 0xFF8B86, 2);
  }
}
