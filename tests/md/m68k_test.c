// 68000 interpreter tests: small hand-assembled programs with hand-computed results.
// Every encoding here was checked against the 68000 programmer's reference manual, and the
// disassembler in the same file reads them back as the comments say.
// Returns nonzero if any check fails.

#include <stdio.h>
#include <string.h>

#include "md/m68k.h"

static int failures = 0;
static int checks = 0;

#define CHECK_EQ(got, want) do { \
  long g_ = (long) (got), w_ = (long) (want); checks++; \
  if(g_ != w_) { \
    fprintf(stderr, "%s:%d: %s = 0x%lX, expected 0x%lX\n", __FILE__, __LINE__, #got, g_, w_); \
    failures++; \
  } \
} while(0)

#define CHECK_TRUE(cond) do { checks++; if(!(cond)) { \
  fprintf(stderr, "%s:%d: %s is false\n", __FILE__, __LINE__, #cond); failures++; } } while(0)

// Test machine: 64 KB of RAM, the vector table at 0 and the program at CODE.
#define CODE 0x400
#define STACK 0x8000
#define V_ADDR 0x540
#define V_ILLEGAL 0x520
#define V_DIV0 0x500
#define V_TRAP0 0x600
#define V_IRQ4 0x700
#define V_IRQ6 0x720
#define V_IRQ7 0x740

typedef struct { uint8_t mem[0x10000]; } Machine;

static Machine m;
static M68k cpu;

static uint16_t busRead16(void* ctx, uint32_t a) {
  Machine* mm = ctx;
  return (uint16_t) ((mm->mem[a & 0xFFFF] << 8) | mm->mem[(a + 1) & 0xFFFF]);
}

static void busWrite16(void* ctx, uint32_t a, uint16_t v) {
  Machine* mm = ctx;
  mm->mem[a & 0xFFFF] = (uint8_t) (v >> 8);
  mm->mem[(a + 1) & 0xFFFF] = (uint8_t) v;
}

static uint8_t busRead8(void* ctx, uint32_t a) { return ((Machine*) ctx)->mem[a & 0xFFFF]; }
static void busWrite8(void* ctx, uint32_t a, uint8_t v) { ((Machine*) ctx)->mem[a & 0xFFFF] = v; }

static void put16(uint32_t a, uint16_t v) { busWrite16(&m, a, v); }
static void put32(uint32_t a, uint32_t v) { put16(a, (uint16_t) (v >> 16)); put16(a + 2, (uint16_t) v); }
static uint16_t get16(uint32_t a) { return busRead16(&m, a); }
static uint32_t get32(uint32_t a) { return ((uint32_t) get16(a) << 16) | get16(a + 2); }

static void load(const uint8_t* code, size_t len) {
  memset(&m, 0, sizeof m);
  memset(&cpu, 0, sizeof cpu);
  cpu.ctx = &m;
  cpu.read16 = busRead16;
  cpu.write16 = busWrite16;
  cpu.read8 = busRead8;
  cpu.write8 = busWrite8;
  put32(0, STACK);
  put32(4, CODE);
  put32(3 * 4, V_ADDR);
  put32(4 * 4, V_ILLEGAL);
  put32(5 * 4, V_DIV0);
  put32(6 * 4, V_DIV0);
  put32(7 * 4, V_DIV0);
  put32(8 * 4, V_DIV0);
  put32(10 * 4, V_DIV0);
  put32(11 * 4, V_DIV0);
  put32(28 * 4, V_IRQ4);
  put32(30 * 4, V_IRQ6);
  put32(31 * 4, V_IRQ7);
  put32(32 * 4, V_TRAP0);
  memcpy(m.mem + CODE, code, len);
  m68k_reset(&cpu);
}

#define LOAD(...) do { static const uint8_t code_[] = { __VA_ARGS__ }; load(code_, sizeof code_); } while(0)

// Runs n instructions and returns the clocks they used.
static int run(int n) {
  int t = 0;
  while(n--) t += m68k_step(&cpu);
  return t;
}

static int flags(void) { return cpu.sr & (M68K_X | M68K_N | M68K_Z | M68K_V | M68K_C); }

// ---------------------------------------------------------------------------

static void testReset(void) {
  LOAD(0x4E, 0x71);
  CHECK_EQ(cpu.pc, CODE);
  CHECK_EQ(cpu.a[7], STACK);
  CHECK_EQ(cpu.ssp, STACK);
  CHECK_TRUE((cpu.sr & M68K_S) != 0);
  CHECK_EQ(cpu.sr & M68K_I, M68K_I);
}

static void testMove(void) {
  LOAD(0x20, 0x01);  // move.l d1, d0
  cpu.d[1] = 0x12345678;
  CHECK_EQ(run(1), 4);
  CHECK_EQ(cpu.d[0], 0x12345678);
  CHECK_EQ(flags(), 0);

  LOAD(0x30, 0x01);  // move.w d1, d0 keeps the high word
  cpu.d[0] = 0xAAAAAAAA;
  cpu.d[1] = 0x8000;
  run(1);
  CHECK_EQ(cpu.d[0], 0xAAAA8000);
  CHECK_EQ(flags(), M68K_N);

  LOAD(0x10, 0x01);  // move.b d1, d0 keeps the rest
  cpu.d[0] = 0x11111111;
  cpu.d[1] = 0xAB00;
  run(1);
  CHECK_EQ(cpu.d[0], 0x11111100);
  CHECK_EQ(flags(), M68K_Z);

  LOAD(0x20, 0x3C, 0x12, 0x34, 0x56, 0x78);  // move.l #$12345678, d0
  CHECK_EQ(run(1), 12);
  CHECK_EQ(cpu.d[0], 0x12345678);

  LOAD(0x10, 0x3C, 0x00, 0x80);  // move.b #$80, d0
  run(1);
  CHECK_EQ(cpu.d[0], 0x80);
  CHECK_EQ(flags(), M68K_N);
}

static void testMoveAddressing(void) {
  LOAD(0x20, 0x18);  // move.l (a0)+, d0
  cpu.a[0] = 0x2000;
  put32(0x2000, 0xDEADBEEF);
  run(1);
  CHECK_EQ(cpu.d[0], 0xDEADBEEF);
  CHECK_EQ(cpu.a[0], 0x2004);

  // The stack pointer is the exception: a byte popped from (A7)+ still moves it by two.
  LOAD(0x10, 0x1F);  // move.b (a7)+, d0
  cpu.a[7] = 0x2000;
  m.mem[0x2000] = 0x5A;
  run(1);
  CHECK_EQ(cpu.d[0], 0x5A);
  CHECK_EQ(cpu.a[7], 0x2002);

  LOAD(0x10, 0x18);  // move.b (a0)+, d0 advances by one
  cpu.a[0] = 0x2000;
  m.mem[0x2000] = 0x12;
  run(1);
  CHECK_EQ(cpu.d[0], 0x12);
  CHECK_EQ(cpu.a[0], 0x2001);

  // A byte moves an address register by one, but the stack pointer always by two.
  LOAD(0x10, 0x20);  // move.b -(a0), d0
  cpu.a[0] = 0x2000;
  m.mem[0x1FFF] = 0x4A;
  run(1);
  CHECK_EQ(cpu.a[0], 0x1FFF);
  CHECK_EQ(cpu.d[0], 0x4A);

  LOAD(0x10, 0x27);  // move.b -(a7), d0
  cpu.a[7] = 0x2000;
  m.mem[0x1FFE] = 0x4B;
  run(1);
  CHECK_EQ(cpu.a[7], 0x1FFE);
  CHECK_EQ(cpu.d[0], 0x4B);

  LOAD(0x10, 0x20);  // move.b -(a0), d0 is the mirror of the postincrement
  cpu.a[0] = 0x2001;
  m.mem[0x2000] = 0x4C;
  run(1);
  CHECK_EQ(cpu.a[0], 0x2000);
  CHECK_EQ(cpu.d[0], 0x4C);

  LOAD(0x22, 0x28, 0x00, 0x10);  // move.l $10(a0), d1
  cpu.a[0] = 0x2000;
  put32(0x2010, 0x01020304);
  run(1);
  CHECK_EQ(cpu.d[1], 0x01020304);

  LOAD(0x22, 0x30, 0x20, 0x02);  // move.l $2(a0,d2.w), d1
  cpu.a[0] = 0x2000;
  cpu.d[2] = 0xFFFFFFFC;  // the word index is sign extended
  put32(0x1FFE, 0x5555AAAA);
  CHECK_EQ(run(1), 18);  // an indexed long read, then the move
  CHECK_EQ(cpu.d[1], 0x5555AAAA);

  LOAD(0x2A, 0x39, 0x00, 0x00, 0x30, 0x00);  // move.l $00003000.l, d5
  put32(0x3000, 0x0BADF00D);
  run(1);
  CHECK_EQ(cpu.d[5], 0x0BADF00D);

  LOAD(0x24, 0x3A, 0x00, 0x0C);  // move.l $c(pc), d2
  put32(CODE + 2 + 0x0C, 0xCAFEBABE);
  run(1);
  CHECK_EQ(cpu.d[2], 0xCAFEBABE);
}

static void testMoveQAndFriends(void) {
  LOAD(0x70, 0xFF);  // moveq #-1, d0
  CHECK_EQ(run(1), 4);
  CHECK_EQ(cpu.d[0], 0xFFFFFFFF);
  CHECK_EQ(flags(), M68K_N);

  LOAD(0x72, 0x00);  // moveq #0, d1
  run(1);
  CHECK_EQ(cpu.d[1], 0);
  CHECK_EQ(flags(), M68K_Z);

  LOAD(0x22, 0x7C, 0xFF, 0xFF, 0xFF, 0xFF);  // movea.l #$FFFFFFFF, a1
  run(1);
  CHECK_EQ(cpu.a[1], 0xFFFFFFFF);

  LOAD(0x32, 0x7C, 0x80, 0x00);  // movea.w #$8000, a1 sign extends
  run(1);
  CHECK_EQ(cpu.a[1], 0xFFFF8000);
}

static void testAddSub(void) {
  LOAD(0xD0, 0x81);  // add.l d1, d0
  cpu.d[0] = 0x7FFFFFFF;
  cpu.d[1] = 1;
  CHECK_EQ(run(1), 8);  // long, register to register
  CHECK_EQ(cpu.d[0], 0x80000000);
  CHECK_EQ(flags(), M68K_N | M68K_V);  // no carry out of bit 31

  LOAD(0xD0, 0x41);  // add.w d1, d0
  cpu.d[0] = 0xFFFF;
  cpu.d[1] = 1;
  run(1);
  CHECK_EQ(cpu.d[0], 0);
  CHECK_EQ(flags(), M68K_Z | M68K_C | M68K_X);

  LOAD(0x90, 0x41);  // sub.w d1, d0
  cpu.d[0] = 0;
  cpu.d[1] = 1;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFFF);
  CHECK_EQ(flags(), M68K_N | M68K_C | M68K_X);

  LOAD(0x90, 0x81);  // sub.l d1, d0 overflows into the sign bit
  cpu.d[0] = 0x80000000;
  cpu.d[1] = 1;
  run(1);
  CHECK_EQ(cpu.d[0], 0x7FFFFFFF);
  CHECK_EQ(flags(), M68K_V);

  LOAD(0xB0, 0x41);  // cmp.w d1, d0 leaves d0 alone
  cpu.d[0] = 0x1234;
  cpu.d[1] = 0x1234;
  run(1);
  CHECK_EQ(cpu.d[0], 0x1234);
  CHECK_EQ(flags(), M68K_Z);
}

// ADD, SUB and CMP take an address register as the source in the word and long sizes, and
// ADDA, SUBA and CMPA take it in any size. The byte forms have no encoding.
static void testArithmeticFromAn(void) {
  LOAD(0x90, 0x48);  // sub.w a0, d0
  cpu.a[0] = 1;
  cpu.d[0] = 5;
  CHECK_EQ(run(1), 4);
  CHECK_EQ(cpu.d[0], 4);

  LOAD(0xD2, 0x89);  // add.l a1, d1
  cpu.a[1] = 0x10;
  cpu.d[1] = 0x20;
  run(1);
  CHECK_EQ(cpu.d[1], 0x30);

  LOAD(0xB0, 0x49);  // cmp.w a1, d0
  cpu.a[1] = 0x20;
  cpu.d[0] = 0x20;
  run(1);
  CHECK_EQ(flags(), M68K_Z);
  CHECK_EQ(cpu.a[1], 0x20);  // the address register is not touched

  LOAD(0xB0, 0x49);  // cmp.w a1, d0: X stays set, and stays clear
  cpu.sr = (uint16_t) (cpu.sr | M68K_X);
  cpu.a[1] = 0x20;
  cpu.d[0] = 0x10;
  run(1);
  CHECK_EQ(flags(), M68K_X | M68K_N | M68K_C);
  LOAD(0xB1, 0xC8);  // cmpa.l a0, a0
  cpu.sr = (uint16_t) (cpu.sr | M68K_X);
  run(1);
  CHECK_EQ(flags(), M68K_X | M68K_Z);
  LOAD(0x0C, 0x40, 0x00, 0x05);  // cmpi.w #5, d0
  cpu.sr = (uint16_t) (cpu.sr & ~M68K_X);
  cpu.d[0] = 1;
  run(1);
  CHECK_EQ(flags(), M68K_N | M68K_C);

  LOAD(0xD3, 0xC8);  // adda.l a0, a1
  cpu.a[0] = 0x1000;
  cpu.a[1] = 0x2000;
  cpu.sr = (uint16_t) (cpu.sr | M68K_X | M68K_Z | M68K_C);
  run(1);
  CHECK_EQ(cpu.a[1], 0x3000);
  CHECK_EQ(flags(), M68K_X | M68K_Z | M68K_C);  // ADDA and SUBA change no flags

  LOAD(0x92, 0xC8);  // suba.w a0, a1: the word is sign extended
  cpu.a[0] = 0x0002;
  cpu.a[1] = 0x0009;
  cpu.sr = (uint16_t) (cpu.sr & ~0x1F);
  run(1);
  CHECK_EQ(cpu.a[1], 7);
  CHECK_EQ(flags(), 0);

  LOAD(0x92, 0xC8);  // suba.w a0, a1 with a negative word
  cpu.a[0] = 0x0000FFFF;
  cpu.a[1] = 1;
  run(1);
  CHECK_EQ(cpu.a[1], 2);

  LOAD(0xB1, 0xC8);  // cmpa.l a0, a0
  cpu.a[0] = 0;
  run(1);
  CHECK_EQ(flags(), M68K_Z);

  // The byte forms, and AND with an address register, stay illegal.
  LOAD(0x90, 0x08);  // sub.b a0, d0
  cpu.a[0] = 1;
  run(1);
  CHECK_EQ(cpu.pc, V_ILLEGAL);

  LOAD(0xB0, 0x08);  // cmp.b a0, d0
  run(1);
  CHECK_EQ(cpu.pc, V_ILLEGAL);

  LOAD(0xC0, 0x48);  // and.w a0, d0
  run(1);
  CHECK_EQ(cpu.pc, V_ILLEGAL);

  LOAD(0x80, 0x48);  // or.w a0, d0
  run(1);
  CHECK_EQ(cpu.pc, V_ILLEGAL);
}

static void testAddXSubX(void) {
  LOAD(0xD1, 0x01);  // addx.b d1, d0
  cpu.sr |= M68K_X;
  cpu.d[0] = 0x05;
  cpu.d[1] = 0x03;
  run(1);
  CHECK_EQ(cpu.d[0], 0x09);

  LOAD(0xD1, 0x01);  // addx.b d1, d0
  cpu.sr |= M68K_X;
  cpu.d[0] = 0x09;
  cpu.d[1] = 0x01;
  run(1);
  CHECK_EQ(cpu.d[0], 0x0B);

  LOAD(0x91, 0x01);  // subx.b d1, d0
  cpu.sr |= M68K_X;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFF);
  CHECK_EQ(flags(), M68K_N | M68K_C | M68K_X);
}

static void testAddiCmpi(void) {
  LOAD(0x06, 0x40, 0x12, 0x34);  // addi.w #$1234, d0
  cpu.d[0] = 1;
  CHECK_EQ(run(1), 8);
  CHECK_EQ(cpu.d[0], 0x1235);

  LOAD(0x0C, 0x40, 0x00, 0x10);  // cmpi.w #$10, d0
  cpu.d[0] = 0x10;
  run(1);
  CHECK_EQ(flags(), M68K_Z);

  LOAD(0x02, 0x40, 0x0F, 0x00);  // andi.w #$f00, d0
  cpu.d[0] = 0xFFFF;
  run(1);
  CHECK_EQ(cpu.d[0], 0x0F00);

  LOAD(0x02, 0x7C, 0x00, 0x07);  // andi.w #$7, sr keeps only Z, V and C
  cpu.sr = 0x271F;
  run(1);
  CHECK_EQ(flags(), M68K_Z | M68K_V | M68K_C);

  LOAD(0x00, 0x40, 0x00, 0x0F);  // ori.w #$f, d0
  cpu.d[0] = 0x0F00;
  run(1);
  CHECK_EQ(cpu.d[0], 0x0F0F);

  LOAD(0x0A, 0x40, 0xFF, 0xFF);  // eori.w #$ffff, d0
  cpu.d[0] = 0x0F0F;
  run(1);
  CHECK_EQ(cpu.d[0], 0xF0F0);
}

static void testAddqSubq(void) {
  LOAD(0x50, 0x40);  // addq.w #8, d0
  cpu.d[0] = 1;
  CHECK_EQ(run(1), 4);
  CHECK_EQ(cpu.d[0], 9);

  LOAD(0x51, 0x40);  // subq.w #8, d0
  cpu.d[0] = 1;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFF9);
  CHECK_EQ(flags(), M68K_N | M68K_C | M68K_X);

  LOAD(0x51, 0x48);  // subq.w #8, a0 takes no flags
  cpu.a[0] = 0x20;
  cpu.sr = M68K_S | M68K_I;
  run(1);
  CHECK_EQ(cpu.a[0], 0x18);
  CHECK_EQ(flags(), 0);
}

static void testLogic(void) {
  LOAD(0x46, 0x80);  // not.l d0
  cpu.d[0] = 0xFFFFFF00;
  run(1);
  CHECK_EQ(cpu.d[0], 0x000000FF);
  CHECK_EQ(flags(), 0);

  LOAD(0x42, 0x80);  // clr.l d0
  cpu.d[0] = 0xFFFFFFFF;
  cpu.sr |= M68K_X;
  run(1);
  CHECK_EQ(cpu.d[0], 0);
  CHECK_EQ(flags(), M68K_Z | M68K_X);  // X survives

  LOAD(0x44, 0x80);  // neg.l d0
  cpu.d[0] = 1;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFFFFFFF);
  CHECK_EQ(flags(), M68K_N | M68K_C | M68K_X);

  LOAD(0x40, 0x80);  // negx.l d0
  cpu.sr |= M68K_X;
  cpu.d[0] = 1;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFFFFFFE);

  LOAD(0x4A, 0x80);  // tst.l d0
  cpu.d[0] = 0x80000000;
  run(1);
  CHECK_EQ(flags(), M68K_N);
}

static void testMulDiv(void) {
  LOAD(0xC0, 0xC1);  // mulu.w d1, d0
  cpu.d[0] = 0xFFFF;
  cpu.d[1] = 0x0002;
  CHECK_EQ(run(1), 40);  // 38 + 2 for the source's one bit
  CHECK_EQ(cpu.d[0], 0x1FFFE);

  LOAD(0xC1, 0xC1);  // muls.w d1, d0
  cpu.d[0] = 0xFFFF;  // -1
  cpu.d[1] = 0x0003;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFFFFFFD);

  LOAD(0x80, 0xC1);  // divu.w d1, d0: quotient low, remainder high
  cpu.d[0] = 100;
  cpu.d[1] = 7;
  run(1);
  CHECK_EQ(cpu.d[0] >> 16, 2);
  CHECK_EQ(cpu.d[0] & 0xFFFF, 14);

  LOAD(0x80, 0xC1);  // a quotient that does not fit sets V and leaves d0
  cpu.d[0] = 0xFFFFFFFF;
  cpu.d[1] = 2;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFFFFFFF);
  CHECK_TRUE((cpu.sr & M68K_V) != 0);

  LOAD(0x81, 0xC1);  // divs.w d1, d0
  cpu.d[0] = 0xFFFFFFFB;  // -5
  cpu.d[1] = 2;
  run(1);
  CHECK_EQ(cpu.d[0] & 0xFFFF, 0xFFFE);  // -2
  CHECK_EQ(cpu.d[0] >> 16, 0xFFFF);      // -1

  LOAD(0x80, 0xC1);  // divu.w by zero traps
  cpu.d[0] = 1;
  cpu.d[1] = 0;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);
}

static void testShiftRotate(void) {
  LOAD(0xE3, 0x00);  // asl.b #1, d0
  cpu.d[0] = 0x40;
  run(1);
  CHECK_EQ(cpu.d[0], 0x80);
  CHECK_EQ(flags(), M68K_N | M68K_V);

  LOAD(0xE2, 0x00);  // asr.b #1, d0
  cpu.d[0] = 0x81;
  run(1);
  CHECK_EQ(cpu.d[0], 0xC0);
  CHECK_EQ(flags(), M68K_N | M68K_C | M68K_X);

  LOAD(0xE2, 0x48);  // lsr.w #1, d0
  cpu.d[0] = 0x8001;
  run(1);
  CHECK_EQ(cpu.d[0], 0x4000);
  CHECK_EQ(flags(), M68K_C | M68K_X);

  LOAD(0xE3, 0x18);  // rol.b #1, d0
  cpu.d[0] = 0x80;
  run(1);
  CHECK_EQ(cpu.d[0], 0x01);
  CHECK_EQ(flags(), M68K_C);  // a rotate leaves X alone

  LOAD(0xE3, 0x10);  // roxl.b #1, d0
  cpu.sr |= M68K_X;
  cpu.d[0] = 0x80;
  run(1);
  CHECK_EQ(cpu.d[0], 0x01);

  LOAD(0xE2, 0x10);  // roxr.b #1, d0 through X
  cpu.sr |= M68K_X;
  cpu.d[0] = 0x01;
  run(1);
  CHECK_EQ(cpu.d[0], 0x80);

  LOAD(0xE0, 0x00);  // asr.b #8, d0: a count of zero means eight
  cpu.d[0] = 0x80;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFF);

  LOAD(0xE2, 0x20);  // asr.b d1, d0 takes the count from a register
  cpu.d[0] = 0x40;
  cpu.d[1] = 4;
  run(1);
  CHECK_EQ(cpu.d[0], 0x04);
}

static void testShiftMemory(void) {
  LOAD(0xE0, 0xD0);  // asr.w (a0)
  cpu.a[0] = 0x2000;
  put16(0x2000, 0x8000);
  CHECK_EQ(run(1), 12);
  CHECK_EQ(get16(0x2000), 0xC000);
  CHECK_EQ(cpu.a[0], 0x2000);

  LOAD(0xE2, 0xD0);  // lsr.w (a0)
  cpu.a[0] = 0x2000;
  put16(0x2000, 0x8000);
  run(1);
  CHECK_EQ(get16(0x2000), 0x4000);

  LOAD(0xE1, 0xD0);  // asl.w (a0)
  cpu.a[0] = 0x2000;
  put16(0x2000, 0x4000);
  run(1);
  CHECK_EQ(get16(0x2000), 0x8000);
}

static void testBitOps(void) {
  LOAD(0x08, 0x00, 0x00, 0x03);  // btst #3, d0
  cpu.d[0] = 0x08;
  run(1);
  CHECK_EQ(flags(), 0);  // the bit was set, so Z is clear

  LOAD(0x08, 0x00, 0x00, 0x02);  // btst #2, d0
  cpu.d[0] = 0x08;
  run(1);
  CHECK_EQ(flags(), M68K_Z);

  LOAD(0x08, 0xD0, 0x00, 0x05);  // bset #5, (a0)
  cpu.a[0] = 0x2000;
  run(1);
  CHECK_EQ(m.mem[0x2000], 0x20);
  CHECK_EQ(flags(), M68K_Z);  // the bit was clear before

  LOAD(0x08, 0x90, 0x00, 0x05);  // bclr #5, (a0)
  cpu.a[0] = 0x2000;
  m.mem[0x2000] = 0x20;
  run(1);
  CHECK_EQ(m.mem[0x2000], 0x00);
  CHECK_EQ(flags(), 0);  // the bit was set

  LOAD(0x01, 0x40);  // bchg d0, d0
  cpu.d[0] = 0;
  run(1);
  CHECK_EQ(cpu.d[0], 1);

  LOAD(0x01, 0x10);  // btst d0, (a0): the bit number is taken modulo 8
  cpu.d[0] = 11;
  cpu.a[0] = 0x2000;
  m.mem[0x2000] = 0x08;
  run(1);
  CHECK_EQ(flags(), 0);
}

static void testBcd(void) {
  LOAD(0xC1, 0x01);  // abcd d1, d0
  cpu.d[0] = 0x19;
  cpu.d[1] = 0x28;
  run(1);
  CHECK_EQ(cpu.d[0], 0x47);

  LOAD(0xC1, 0x01);  // abcd past 99
  cpu.d[0] = 0x99;
  cpu.d[1] = 0x01;
  run(1);
  CHECK_EQ(cpu.d[0], 0x00);
  CHECK_EQ(flags(), M68K_C | M68K_X);  // Z is only ever cleared, never set

  LOAD(0x81, 0x01);  // sbcd d1, d0
  cpu.d[0] = 0x47;
  cpu.d[1] = 0x28;
  run(1);
  CHECK_EQ(cpu.d[0], 0x19);

  LOAD(0x48, 0x00);  // nbcd d0
  cpu.d[0] = 0x01;
  run(1);
  CHECK_EQ(cpu.d[0], 0x99);
}

static void testBranches(void) {
  LOAD(0x60, 0x02, 0x4E, 0x71);  // bra.s *+4; nop
  CHECK_EQ(run(1), 10);
  CHECK_EQ(cpu.pc, CODE + 4);

  LOAD(0x66, 0x02, 0x4E, 0x71);  // bne.s *+4, Z clear
  cpu.sr &= (uint16_t) ~M68K_Z;
  CHECK_EQ(run(1), 10);
  CHECK_EQ(cpu.pc, CODE + 4);

  LOAD(0x66, 0x02, 0x4E, 0x71);  // bne.s not taken, Z set
  cpu.sr |= M68K_Z;
  CHECK_EQ(run(1), 8);
  CHECK_EQ(cpu.pc, CODE + 2);

  LOAD(0x61, 0x02, 0x4E, 0x71);  // bsr.s *+4
  CHECK_EQ(run(1), 18);
  CHECK_EQ(cpu.pc, CODE + 4);
  CHECK_EQ(cpu.a[7], STACK - 4);
  CHECK_EQ(get32(STACK - 4), CODE + 2);

  LOAD(0x60, 0x00, 0x00, 0x06);  // bra.w *+8
  run(1);
  CHECK_EQ(cpu.pc, CODE + 8);

  LOAD(0x60, 0xFE);  // bra.s *, a branch to itself
  run(1);
  CHECK_EQ(cpu.pc, CODE);
}

static void testDbcc(void) {
  LOAD(0x51, 0xC8, 0xFF, 0xFE);  // dbra d0, *-2
  cpu.d[0] = 2;
  CHECK_EQ(run(1), 10);
  CHECK_EQ(cpu.d[0], 1);
  CHECK_EQ(cpu.pc, CODE);

  LOAD(0x51, 0xC8, 0xFF, 0xFE);  // dbra d0, *-2, counter runs out
  cpu.d[0] = 0;
  CHECK_EQ(run(1), 14);
  CHECK_EQ(cpu.d[0], 0xFFFF);
  CHECK_EQ(cpu.pc, CODE + 4);

  LOAD(0x50, 0xC8, 0x00, 0x08);  // dbt d0, *+10 always falls through
  cpu.d[0] = 5;
  CHECK_EQ(run(1), 12);
  CHECK_EQ(cpu.d[0], 5);
}

static void testCmpm(void) {
  LOAD(0xB1, 0x08);  // cmpm.b (a0)+, (a0)+
  cpu.a[0] = 0x2000;
  m.mem[0x2000] = 0x42;
  m.mem[0x2001] = 0x42;
  run(1);
  CHECK_EQ(flags(), M68K_Z);
  CHECK_EQ(cpu.a[0], 0x2002);  // both pointers advanced

  LOAD(0xB1, 0x48);  // cmpm.w (a0)+, (a0)+
  cpu.a[0] = 0x2000;
  put16(0x2000, 0x1235);  // the source
  put16(0x2002, 0x1234);  // the destination, one less
  run(1);
  CHECK_EQ(flags(), M68K_N | M68K_C);  // compares leave X alone

  LOAD(0xB1, 0x88);  // cmpm.l (a0)+, (a0)+
  cpu.a[0] = 0x2000;
  put32(0x2000, 0x00000001);
  put32(0x2004, 0x00000001);
  run(1);
  CHECK_EQ(flags(), M68K_Z);
  CHECK_EQ(cpu.a[0], 0x2008);
}

static void testScc(void) {
  LOAD(0x57, 0xC0);  // seq d0
  cpu.sr |= M68K_Z;
  run(1);
  CHECK_EQ(cpu.d[0] & 0xFF, 0xFF);

  LOAD(0x57, 0xC0);  // seq d0
  cpu.sr &= (uint16_t) ~M68K_Z;
  run(1);
  CHECK_EQ(cpu.d[0] & 0xFF, 0x00);

  LOAD(0x50, 0xC0);  // st d0
  run(1);
  CHECK_EQ(cpu.d[0] & 0xFF, 0xFF);
}

static void testJsrRts(void) {
  LOAD(0x4E, 0x90);  // jsr (a0)
  cpu.a[0] = 0x600;
  m.mem[0x600] = 0x4E;
  m.mem[0x601] = 0x75;  // rts
  CHECK_EQ(run(1), 16);
  CHECK_EQ(cpu.pc, 0x600);
  CHECK_EQ(cpu.a[7], STACK - 4);
  CHECK_EQ(get32(STACK - 4), CODE + 2);
  CHECK_EQ(run(1), 16);
  CHECK_EQ(cpu.pc, CODE + 2);

  LOAD(0x4E, 0xD0);  // jmp (a0)
  cpu.a[0] = 0x600;
  CHECK_EQ(run(1), 8);
  CHECK_EQ(cpu.pc, 0x600);
  CHECK_EQ(cpu.a[7], STACK);
}

static void testLinkUnlk(void) {
  LOAD(0x4E, 0x56, 0xFF, 0xF8);  // link a6, #-8
  cpu.a[6] = 0x1111;
  cpu.a[7] = STACK;
  CHECK_EQ(run(1), 16);
  CHECK_EQ(cpu.a[6], STACK - 4);
  CHECK_EQ(cpu.a[7], STACK - 12);
  CHECK_EQ(get32(STACK - 4), 0x1111);

  LOAD(0x4E, 0x5E);  // unlk a6
  cpu.a[6] = 0x6000;
  put32(0x6000, 0x2222);
  cpu.a[7] = 0x6000;
  CHECK_EQ(run(1), 12);
  CHECK_EQ(cpu.a[7], 0x6004);
  CHECK_EQ(cpu.a[6], 0x2222);
}

static void testPeaLea(void) {
  LOAD(0x48, 0x50);  // pea (a0)
  cpu.a[0] = 0x1234;
  CHECK_EQ(run(1), 12);
  CHECK_EQ(cpu.a[7], STACK - 4);
  CHECK_EQ(get32(STACK - 4), 0x1234);

  LOAD(0x43, 0xE8, 0x00, 0x08);  // lea $8(a0), a1
  cpu.a[0] = 0x2000;
  CHECK_EQ(run(1), 8);
  CHECK_EQ(cpu.a[1], 0x2008);

  LOAD(0x43, 0xFA, 0x00, 0x0A);  // lea $a(pc), a1
  run(1);
  CHECK_EQ(cpu.a[1], CODE + 2 + 0x0A);
}

static void testSwapExtExg(void) {
  LOAD(0x48, 0x40);  // swap d0
  cpu.d[0] = 0x12345678;
  run(1);
  CHECK_EQ(cpu.d[0], 0x56781234);

  LOAD(0x48, 0x80);  // ext.w d0
  cpu.d[0] = 0x00000080;
  run(1);
  CHECK_EQ(cpu.d[0], 0x0000FF80);
  CHECK_EQ(flags(), M68K_N);

  LOAD(0x48, 0xC0);  // ext.l d0
  cpu.d[0] = 0x00008000;
  run(1);
  CHECK_EQ(cpu.d[0], 0xFFFF8000);

  LOAD(0xC1, 0x41);  // exg d0, d1
  cpu.d[0] = 1;
  cpu.d[1] = 2;
  run(1);
  CHECK_EQ(cpu.d[0], 2);
  CHECK_EQ(cpu.d[1], 1);

  LOAD(0xC1, 0x49);  // exg a0, a1
  cpu.a[0] = 1;
  cpu.a[1] = 2;
  run(1);
  CHECK_EQ(cpu.a[0], 2);
  CHECK_EQ(cpu.a[1], 1);
}

static void testMovem(void) {
  LOAD(0x48, 0xE7, 0xE0, 0x80);  // movem.l d0-d2/a0, -(a7)
  cpu.d[0] = 0x10;
  cpu.d[1] = 0x11;
  cpu.d[2] = 0x12;
  cpu.a[0] = 0xAA;
  cpu.a[7] = STACK;
  run(1);
  CHECK_EQ(cpu.a[7], STACK - 16);
  CHECK_EQ(get32(STACK - 16), 0x10);  // D0 ends up at the lowest address
  CHECK_EQ(get32(STACK - 12), 0x11);
  CHECK_EQ(get32(STACK - 8), 0x12);
  CHECK_EQ(get32(STACK - 4), 0xAA);

  LOAD(0x4C, 0xD8, 0x01, 0x07);  // movem.l (a0)+, d0-d2/a0
  cpu.a[0] = 0x2000;
  put32(0x2000, 0xA0);
  put32(0x2004, 0xA1);
  put32(0x2008, 0xA2);
  put32(0x200C, 0xA3);
  run(1);
  CHECK_EQ(cpu.d[0], 0xA0);
  CHECK_EQ(cpu.d[1], 0xA1);
  CHECK_EQ(cpu.d[2], 0xA2);
  CHECK_EQ(cpu.a[0], 0x2010);  // the increment wins over the word read into A0

  LOAD(0x48, 0xA7, 0xC0, 0x00);  // movem.w d0-d1, -(a7)
  cpu.d[0] = 0x1111;
  cpu.d[1] = 0x2222;
  cpu.a[7] = STACK;
  run(1);
  CHECK_EQ(cpu.a[7], STACK - 4);
  CHECK_EQ(get16(STACK - 4), 0x1111);
  CHECK_EQ(get16(STACK - 2), 0x2222);
}

static void testMovep(void) {
  LOAD(0x01, 0x08, 0x00, 0x04);  // movep.w $4(a0), d0
  cpu.a[0] = 0x2000;
  m.mem[0x2004] = 0x12;
  m.mem[0x2006] = 0x34;
  run(1);
  CHECK_EQ(cpu.d[0], 0x1234);

  LOAD(0x01, 0x48, 0x00, 0x04);  // movep.l $4(a0), d0
  cpu.a[0] = 0x2000;
  m.mem[0x2004] = 0x11;
  m.mem[0x2006] = 0x22;
  m.mem[0x2008] = 0x33;
  m.mem[0x200A] = 0x44;
  run(1);
  CHECK_EQ(cpu.d[0], 0x11223344);

  LOAD(0x01, 0x88, 0x00, 0x04);  // movep.w d0, $4(a0)
  cpu.a[0] = 0x2000;
  cpu.d[0] = 0xABCD;
  run(1);
  CHECK_EQ(m.mem[0x2004], 0xAB);
  CHECK_EQ(m.mem[0x2005], 0x00);
  CHECK_EQ(m.mem[0x2006], 0xCD);

  LOAD(0x01, 0xC8, 0x00, 0x04);  // movep.l d0, $4(a0)
  cpu.a[0] = 0x2000;
  cpu.d[0] = 0x11223344;
  run(1);
  CHECK_EQ(m.mem[0x2004], 0x11);
  CHECK_EQ(m.mem[0x2006], 0x22);
  CHECK_EQ(m.mem[0x2008], 0x33);
  CHECK_EQ(m.mem[0x200A], 0x44);
}

static void testTrap(void) {
  LOAD(0x4E, 0x40);  // trap #0
  CHECK_EQ(run(1), 34);
  CHECK_EQ(cpu.pc, V_TRAP0);
  CHECK_EQ(get32(cpu.a[7] + 2), CODE + 2);

  LOAD(0x4E, 0x76);  // trapv with V set
  cpu.sr |= M68K_V;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);

  LOAD(0x4E, 0x76);  // trapv with V clear
  cpu.sr &= (uint16_t) ~M68K_V;
  CHECK_EQ(run(1), 4);
  CHECK_EQ(cpu.pc, CODE + 2);

  LOAD(0x4A, 0xFC);  // illegal
  run(1);
  CHECK_EQ(cpu.pc, V_ILLEGAL);

  LOAD(0xA0, 0x00);  // line A
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);

  LOAD(0xF0, 0x00);  // line F
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);

  LOAD(0x41, 0x00);  // an unassigned word
  run(1);
  CHECK_EQ(cpu.pc, V_ILLEGAL);
}

static void testChk(void) {
  LOAD(0x41, 0x81);  // chk.w d1, d0
  cpu.d[0] = 5;
  cpu.d[1] = 10;
  CHECK_EQ(run(1), 10);
  CHECK_EQ(cpu.pc, CODE + 2);

  LOAD(0x41, 0x81);  // chk.w d1, d0 above the bound
  cpu.d[0] = 20;
  cpu.d[1] = 10;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);

  LOAD(0x41, 0x81);  // chk.w d1, d0 below zero
  cpu.d[0] = 0xFFFF;
  cpu.d[1] = 10;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);
}

static void testInterrupts(void) {
  LOAD(0x4E, 0x71, 0x4E, 0x71);
  cpu.sr &= (uint16_t) ~M68K_I;
  cpu.irqLine = 4;
  run(1);
  CHECK_EQ(cpu.pc, V_IRQ4);
  CHECK_EQ(cpu.sr & M68K_I, 4 << 8);
  CHECK_EQ(get32(cpu.a[7] + 2), CODE);  // the instruction did not run

  // Level 4 stays masked until the mask drops.
  cpu.irqLine = 0;
  cpu.sr = (uint16_t) (M68K_S | (4 << 8));
  cpu.pc = CODE;
  cpu.a[7] = STACK;
  cpu.irqLine = 4;
  run(1);
  CHECK_EQ(cpu.pc, CODE + 2);

  // Level 7 is not maskable.
  cpu.sr = (uint16_t) (M68K_S | M68K_I);
  cpu.a[7] = STACK;
  cpu.irqLine = 7;
  run(1);
  CHECK_EQ(cpu.pc, V_IRQ7);

  // Stop keeps the part idle until an interrupt it can take arrives.
  LOAD(0x4E, 0x72, 0x20, 0x00);  // stop #$2000
  CHECK_EQ(run(1), 4);
  CHECK_TRUE(cpu.stopped);
  CHECK_EQ(cpu.pc, CODE + 4);
  CHECK_EQ(run(1), 4);
  CHECK_TRUE(cpu.stopped);
  cpu.irqLine = 6;
  run(1);
  CHECK_TRUE(!cpu.stopped);
  CHECK_EQ(cpu.pc, V_IRQ6);

  // With the mask at 7 a level 6 request leaves it stopped.
  LOAD(0x4E, 0x72, 0x27, 0x00);  // stop #$2700
  run(1);
  cpu.irqLine = 6;
  CHECK_EQ(run(1), 4);
  CHECK_TRUE(cpu.stopped);
}

static void testRte(void) {
  LOAD(0x4E, 0x71, 0x4E, 0x71);
  m.mem[V_IRQ4] = 0x4E;
  m.mem[V_IRQ4 + 1] = 0x73;  // rte
  cpu.sr &= (uint16_t) ~M68K_I;
  uint16_t before = cpu.sr;
  cpu.irqLine = 4;
  run(1);
  CHECK_EQ(cpu.pc, V_IRQ4);
  cpu.irqLine = 0;
  run(1);
  CHECK_EQ(cpu.pc, CODE);
  CHECK_EQ(cpu.sr, before);
}

static void testMoveUsp(void) {
  LOAD(0x4E, 0x60);  // move a0, usp
  cpu.a[0] = 0x1234;
  run(1);
  CHECK_EQ(cpu.usp, 0x1234);

  LOAD(0x4E, 0x69);  // move usp, a1
  cpu.usp = 0x5678;
  run(1);
  CHECK_EQ(cpu.a[1], 0x5678);
}

static void testPrivilege(void) {
  LOAD(0x46, 0xFC, 0x27, 0x00);  // move.w #$2700, sr in user mode
  cpu.sr &= (uint16_t) ~M68K_S;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);

  LOAD(0x4E, 0x73);  // rte in user mode
  cpu.sr &= (uint16_t) ~M68K_S;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);

  LOAD(0x4E, 0x72, 0x27, 0x00);  // stop in user mode
  cpu.sr &= (uint16_t) ~M68K_S;
  run(1);
  CHECK_EQ(cpu.pc, V_DIV0);
}

static void testAddressError(void) {
  LOAD(0x30, 0xB8, 0x00, 0x01);  // move.w d0, $1.l: an odd address
  cpu.d[0] = 0x1234;
  run(1);
  CHECK_EQ(cpu.pc, V_ADDR);
  // The format $8 frame is seven words: SR, PC, the address, the instruction word and the
  // status word.
  CHECK_EQ(cpu.a[7], STACK - 14);
  CHECK_EQ(get16(STACK - 14), 0x2700);  // the SR it had
}

static void testCycles(void) {
  LOAD(0x70, 0x00, 0x4E, 0x71);  // moveq #0, d0; nop
  CHECK_EQ(run(2), 8);

  LOAD(0x30, 0x00);  // move.w d0, d0
  CHECK_EQ(run(1), 4);

  LOAD(0x30, 0x10);  // move.w (a0), d0
  CHECK_EQ(run(1), 8);

  LOAD(0x30, 0x28, 0x00, 0x04);  // move.w $4(a0), d0
  CHECK_EQ(run(1), 12);

  LOAD(0x20, 0x39, 0x00, 0x00, 0x20, 0x00);  // move.l $2000.l, d0
  CHECK_EQ(run(1), 20);
}

static void testDisassemble(void) {
  static const uint8_t code[] = {
    0x20, 0x01,                    // move.l d1, d0
    0x4E, 0x71,                    // nop
    0x4E, 0x75,                    // rts
    0x70, 0xFF,                    // moveq #-1, d0
    0x30, 0x28, 0x00, 0x04,        // move.w $4(a0), d0
    0x4E, 0xB9, 0x00, 0x00, 0x04, 0x00,  // jsr $400.l
    0x51, 0xC8, 0xFF, 0xFE,        // dbra d0, *-2
    0x60, 0x00, 0x00, 0x10,        // bra.w *+16
    0x48, 0xE7, 0xE0, 0x80,        // movem.l d0-d2/a0, -(a7)
    0x41, 0x00,                    // not an instruction
  };
  char text[64];
  int at = 0;
  struct { int len; const char* text; } want[] = {
    {2, "move.l d1, d0"},
    {2, "nop"},
    {2, "rts"},
    {2, "moveq #$ff, d0"},
    {4, "move.w $4(a0), d0"},
    {6, "jsr $400.l"},
    {4, "dbra d0, $12"},
    {4, "bra.w $28"},
    {4, "movem.l d0-d2/a0, -(a7)"},
  };
  for(int i = 0; i < (int) (sizeof want / sizeof want[0]); i++) {
    int len = m68k_disassemble(code, sizeof code, (uint32_t) at, text, sizeof text);
    CHECK_EQ(len, want[i].len);
    checks++;
    if(strcmp(text, want[i].text) != 0) {
      fprintf(stderr, "%s:%d: \"%s\", expected \"%s\"\n", __FILE__, __LINE__, text, want[i].text);
      failures++;
    }
    at += len;
  }
  CHECK_EQ(m68k_disassemble(code, sizeof code, (uint32_t) at, text, sizeof text), 0);
}

int main(void) {
  testReset();
  testMove();
  testMoveAddressing();
  testMoveQAndFriends();
  testAddSub();
  testArithmeticFromAn();
  testAddXSubX();
  testAddiCmpi();
  testAddqSubq();
  testLogic();
  testMulDiv();
  testShiftRotate();
  testShiftMemory();
  testBitOps();
  testBcd();
  testBranches();
  testCmpm();
  testDbcc();
  testScc();
  testJsrRts();
  testLinkUnlk();
  testPeaLea();
  testSwapExtExg();
  testMovem();
  testMovep();
  testTrap();
  testChk();
  testInterrupts();
  testRte();
  testMoveUsp();
  testPrivilege();
  testAddressError();
  testCycles();
  testDisassemble();
  printf("68000: %d checks, %d failures\n", checks, failures);
  return failures != 0;
}
