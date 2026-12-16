// Z80 interpreter tests: small hand-assembled programs with hand-computed results.
// Returns nonzero if any check fails.

#include <stdio.h>
#include <string.h>

#include "md/z80.h"

static int failures = 0;
static int checks = 0;

#define CHECK_EQ(got, want) do { \
  long g_ = (long) (got), w_ = (long) (want); checks++; \
  if(g_ != w_) { \
    fprintf(stderr, "%s:%d: %s = 0x%lX, expected 0x%lX\n", __FILE__, __LINE__, #got, g_, w_); \
    failures++; \
  } \
} while(0)

// Test machine: 64 KB of RAM and a port log.
typedef struct {
  uint8_t mem[0x10000];
  uint8_t portIn;
  uint16_t lastOutPort;
  uint8_t lastOutVal;
  int outCount;
} Machine;

static Machine m;
static Z80 cpu;

static uint8_t memRead(void* ctx, uint16_t adr) { return ((Machine*) ctx)->mem[adr]; }
static void memWrite(void* ctx, uint16_t adr, uint8_t v) { ((Machine*) ctx)->mem[adr] = v; }
static uint8_t portRead(void* ctx, uint16_t port) { (void) port; return ((Machine*) ctx)->portIn; }
static void portWrite(void* ctx, uint16_t port, uint8_t v) {
  Machine* mm = ctx;
  mm->lastOutPort = port;
  mm->lastOutVal = v;
  mm->outCount++;
}

// Fresh machine with `code` at address 0.
static void load(const uint8_t* code, size_t len) {
  memset(&m, 0, sizeof m);
  memcpy(m.mem, code, len);
  memset(&cpu, 0, sizeof cpu);
  cpu.ctx = &m;
  cpu.read = memRead;
  cpu.write = memWrite;
  cpu.in = portRead;
  cpu.out = portWrite;
  z80_reset(&cpu);
}

#define LOAD(...) do { static const uint8_t code_[] = { __VA_ARGS__ }; load(code_, sizeof code_); } while(0)

// Steps until PC == target; returns the T-states used.
static int runTo(uint16_t target) {
  int t = 0;
  for(int guard = 0; cpu.pc != target && guard < 100000; guard++) t += z80_step(&cpu);
  return t;
}

static int steps(int n) {
  int t = 0;
  while(n--) t += z80_step(&cpu);
  return t;
}

// ---------------------------------------------------------------------------

static void testReset(void) {
  LOAD(0x00);
  cpu.pc = 0x1234; cpu.iff1 = true; cpu.im = 2;
  z80_reset(&cpu);
  CHECK_EQ(cpu.pc, 0);
  CHECK_EQ(cpu.sp, 0xFFFF);
  CHECK_EQ(cpu.a, 0xFF);
  CHECK_EQ(cpu.f, 0xFF);
  CHECK_EQ(cpu.iff1, 0);
  CHECK_EQ(cpu.im, 0);
}

static void testAdd(void) {
  LOAD(0x3E, 0x7F, 0xC6, 0x01);                 // LD A,7Fh; ADD A,1: signed overflow, half carry
  CHECK_EQ(steps(2), 14);
  CHECK_EQ(cpu.a, 0x80);
  CHECK_EQ(cpu.f, 0x94);                        // S H V

  LOAD(0x3E, 0xFF, 0xC6, 0x01);                 // FFh + 1 = 0 with carry
  steps(2);
  CHECK_EQ(cpu.a, 0x00);
  CHECK_EQ(cpu.f, 0x51);                        // Z H C

  LOAD(0x3E, 0x0F, 0x37, 0xCE, 0x00);           // SCF; ADC A,0: 0Fh + carry
  steps(3);
  CHECK_EQ(cpu.a, 0x10);
  CHECK_EQ(cpu.f, 0x10);                        // H only

  LOAD(0x3E, 0x80, 0x06, 0x80, 0x80);           // ADD A,B: 80h + 80h overflows to 0
  steps(3);
  CHECK_EQ(cpu.a, 0x00);
  CHECK_EQ(cpu.f, 0x45);                        // Z V C
}

static void testSub(void) {
  LOAD(0x3E, 0x80, 0xD6, 0x01);                 // 80h - 1 = 7Fh: overflow, half borrow
  steps(2);
  CHECK_EQ(cpu.a, 0x7F);
  CHECK_EQ(cpu.f, 0x3E);                        // bits 5/3, H V N

  LOAD(0x3E, 0x00, 0x37, 0xDE, 0x00);           // SCF; SBC A,0: 0 - 0 - 1
  steps(3);
  CHECK_EQ(cpu.a, 0xFF);
  CHECK_EQ(cpu.f, 0xBB);                        // S 5 H 3 N C

  LOAD(0x3E, 0x40, 0xFE, 0x48);                 // CP 48h: A kept, bits 3/5 from the operand
  steps(2);
  CHECK_EQ(cpu.a, 0x40);
  CHECK_EQ(cpu.f, 0x9B);                        // S 3 H N C

  LOAD(0x3E, 0x05, 0xFE, 0x05);                 // CP equal
  steps(2);
  CHECK_EQ(cpu.f & 0xD7, 0x42);                 // Z N

  LOAD(0x3E, 0x01, 0xED, 0x44);                 // NEG 1 = FFh
  CHECK_EQ(steps(2), 15);
  CHECK_EQ(cpu.a, 0xFF);
  CHECK_EQ(cpu.f, 0xBB);

  LOAD(0x3E, 0x80, 0xED, 0x4C);                 // undocumented NEG duplicate, NEG 80h = 80h with V
  steps(2);
  CHECK_EQ(cpu.a, 0x80);
  CHECK_EQ(cpu.f, 0x87);                        // S V N C
}

static void testLogic(void) {
  LOAD(0x3E, 0xF0, 0xE6, 0x0F);                 // AND -> 0
  steps(2);
  CHECK_EQ(cpu.a, 0);
  CHECK_EQ(cpu.f, 0x54);                        // Z H P

  LOAD(0x3E, 0x00, 0xF6, 0x81);                 // OR -> 81h, even parity
  steps(2);
  CHECK_EQ(cpu.a, 0x81);
  CHECK_EQ(cpu.f, 0x84);

  LOAD(0x3E, 0xFF, 0xEE, 0x01);                 // XOR -> FEh, odd parity
  steps(2);
  CHECK_EQ(cpu.a, 0xFE);
  CHECK_EQ(cpu.f, 0xA8);
}

static void testIncDec(void) {
  LOAD(0x37, 0x06, 0x7F, 0x04);                 // SCF; LD B,7Fh; INC B: carry kept
  steps(3);
  CHECK_EQ(cpu.bc >> 8, 0x80);
  CHECK_EQ(cpu.f, 0x95);                        // S H V C

  LOAD(0xB7, 0x0E, 0x80, 0x0D);                 // OR A; LD C,80h; DEC C
  steps(3);
  CHECK_EQ(cpu.bc & 0xFF, 0x7F);
  CHECK_EQ(cpu.f, 0x3E);                        // 5 H 3 V N

  LOAD(0x21, 0x00, 0x40, 0x34);                 // INC (HL) at 4000h: 11 T
  m.mem[0x4000] = 0xFF;
  CHECK_EQ(steps(2), 21);
  CHECK_EQ(m.mem[0x4000], 0x00);
  CHECK_EQ(cpu.f & 0x40, 0x40);
}

static void testDaa(void) {
  LOAD(0x3E, 0x15, 0xC6, 0x27, 0x27);           // 15 + 27 = 42 (BCD)
  steps(3);
  CHECK_EQ(cpu.a, 0x42);
  CHECK_EQ(cpu.f, 0x14);                        // H P

  LOAD(0x3E, 0x99, 0xC6, 0x01, 0x27);           // 99 + 01 = 00 carry 1
  steps(3);
  CHECK_EQ(cpu.a, 0x00);
  CHECK_EQ(cpu.f, 0x55);                        // Z H P C

  LOAD(0x3E, 0x42, 0xD6, 0x15, 0x27);           // 42 - 15 = 27
  steps(3);
  CHECK_EQ(cpu.a, 0x27);
  CHECK_EQ(cpu.f, 0x26);                        // 5 P N

  LOAD(0x3E, 0x10, 0xD6, 0x20, 0x27);           // 10 - 20 = 90 borrow 1
  steps(3);
  CHECK_EQ(cpu.a, 0x90);
  CHECK_EQ(cpu.f & 0xD7, 0x87);                 // S P N C
}

static void testAlu16(void) {
  LOAD(0x21, 0xFF, 0x7F, 0x01, 0x00, 0x00, 0x37, 0xED, 0x4A);   // ADC HL,BC: 7FFFh + 0 + 1
  CHECK_EQ(steps(4), 39);
  CHECK_EQ(cpu.hl, 0x8000);
  CHECK_EQ(cpu.f, 0x94);                        // S H V

  LOAD(0x21, 0x00, 0x00, 0x11, 0x01, 0x00, 0xB7, 0xED, 0x52);   // SBC HL,DE: 0 - 1
  steps(4);
  CHECK_EQ(cpu.hl, 0xFFFF);
  CHECK_EQ(cpu.f, 0xBB);                        // S 5 H 3 N C

  LOAD(0x21, 0x34, 0x12, 0x11, 0x34, 0x12, 0xB7, 0xED, 0x52);   // SBC HL,DE to zero
  steps(4);
  CHECK_EQ(cpu.hl, 0);
  CHECK_EQ(cpu.f, 0x42);                        // Z N

  LOAD(0x21, 0x00, 0x80, 0x11, 0x01, 0x00, 0xB7, 0xED, 0x52);   // 8000h - 1: overflow
  steps(4);
  CHECK_EQ(cpu.hl, 0x7FFF);
  CHECK_EQ(cpu.f, 0x3E);                        // 5 H 3 V N

  LOAD(0xAF, 0x21, 0x00, 0x8F, 0x01, 0x00, 0x71, 0x09);         // XOR A; ADD HL,BC: S Z P kept
  CHECK_EQ(steps(4), 35);
  CHECK_EQ(cpu.hl, 0x0000);
  CHECK_EQ(cpu.f, 0x55);                        // Z P kept, H C set
}

static void testRotates(void) {
  LOAD(0xAF, 0x3E, 0x81, 0x07);                 // XOR A; LD A,81h; RLCA: S Z P kept
  steps(3);
  CHECK_EQ(cpu.a, 0x03);
  CHECK_EQ(cpu.f, 0x45);

  LOAD(0x3E, 0x01, 0xB7, 0x1F);                 // RRA with carry clear: A=0, C=1
  steps(3);
  CHECK_EQ(cpu.a, 0x00);
  CHECK_EQ(cpu.f & 0x01, 0x01);

  LOAD(0x06, 0x01, 0x37, 0xCB, 0x18);           // SCF; RR B
  CHECK_EQ(steps(3), 19);
  CHECK_EQ(cpu.bc >> 8, 0x80);
  CHECK_EQ(cpu.f, 0x81);                        // S C

  LOAD(0x0E, 0x80, 0xCB, 0x21);                 // SLA C
  steps(2);
  CHECK_EQ(cpu.bc & 0xFF, 0);
  CHECK_EQ(cpu.f, 0x45);

  LOAD(0x16, 0x81, 0xCB, 0x2A);                 // SRA D
  steps(2);
  CHECK_EQ(cpu.de >> 8, 0xC0);
  CHECK_EQ(cpu.f, 0x85);

  LOAD(0x1E, 0x01, 0xCB, 0x3B);                 // SRL E
  steps(2);
  CHECK_EQ(cpu.de & 0xFF, 0);
  CHECK_EQ(cpu.f, 0x45);

  LOAD(0x26, 0x80, 0xCB, 0x34);                 // SLL H (undocumented)
  steps(2);
  CHECK_EQ(cpu.hl >> 8, 0x01);
  CHECK_EQ(cpu.f, 0x01);

  LOAD(0x21, 0x00, 0x40, 0xCB, 0x06);           // RLC (HL): 15 T
  m.mem[0x4000] = 0x80;
  CHECK_EQ(steps(2), 25);
  CHECK_EQ(m.mem[0x4000], 0x01);
}

static void testBit(void) {
  LOAD(0x21, 0x00, 0x40, 0x37,
       0xCB, 0x66,                              // BIT 4,(HL)
       0xCB, 0x5E,                              // BIT 3,(HL)
       0xCB, 0x7E,                              // BIT 7,(HL)
       0xCB, 0xDE,                              // SET 3,(HL)
       0xCB, 0xA6);                             // RES 4,(HL)
  m.mem[0x4000] = 0x90;
  steps(2);
  CHECK_EQ(steps(1), 12);
  CHECK_EQ(cpu.f & 0xD7, 0x11);                 // H, C kept, not Z
  steps(1);
  CHECK_EQ(cpu.f & 0xD7, 0x55);                 // Z H P C
  steps(1);
  CHECK_EQ(cpu.f & 0xD7, 0x91);                 // S H C
  CHECK_EQ(steps(2), 30);
  CHECK_EQ(m.mem[0x4000], 0x88);
}

static void testLdir(void) {
  LOAD(0x21, 0x00, 0x40, 0x11, 0x00, 0x50, 0x01, 0x05, 0x00, 0xED, 0xB0, 0x76);
  for(int i = 0; i < 5; i++) m.mem[0x4000 + i] = (uint8_t) (0xA0 + i);
  CHECK_EQ(runTo(0x000B), 130);                 // 3*10 + 4*21 + 16
  CHECK_EQ(cpu.bc, 0);
  CHECK_EQ(cpu.hl, 0x4005);
  CHECK_EQ(cpu.de, 0x5005);
  CHECK_EQ(m.mem[0x5000], 0xA0);
  CHECK_EQ(m.mem[0x5004], 0xA4);
  CHECK_EQ(m.mem[0x5005], 0x00);
  CHECK_EQ(cpu.f & 0x04, 0);                     // P/V clear: BC reached 0
}

static void testCpir(void) {
  // Search for 33h in 11 22 33 44: stops on the match with BC = 2.
  LOAD(0x21, 0x00, 0x40, 0x01, 0x05, 0x00, 0x3E, 0x33, 0xED, 0xB1, 0x76);
  m.mem[0x4000] = 0x11; m.mem[0x4001] = 0x22; m.mem[0x4002] = 0x33; m.mem[0x4003] = 0x44;
  CHECK_EQ(runTo(0x000A), 10 + 10 + 7 + 21 + 21 + 16);
  CHECK_EQ(cpu.hl, 0x4003);
  CHECK_EQ(cpu.bc, 2);
  CHECK_EQ(cpu.f & 0x46, 0x46);                 // Z, P/V (BC != 0), N
}

static void testOtir(void) {
  // OTIR: 3 bytes to port C = 7Fh; B counts down.
  LOAD(0x21, 0x00, 0x40, 0x01, 0x7F, 0x03, 0xED, 0xB3, 0x76);
  m.mem[0x4000] = 1; m.mem[0x4001] = 2; m.mem[0x4002] = 3;
  CHECK_EQ(runTo(0x0008), 20 + 21 + 21 + 16);
  CHECK_EQ(m.outCount, 3);
  CHECK_EQ(m.lastOutVal, 3);
  CHECK_EQ(m.lastOutPort, 0x007F);              // B already decremented to 0
  CHECK_EQ(cpu.bc >> 8, 0);
  CHECK_EQ(cpu.f & 0x40, 0x40);

  LOAD(0x21, 0x00, 0x40, 0x01, 0x10, 0x02, 0xED, 0xB2, 0x76);   // INIR, 2 bytes
  m.portIn = 0x5A;
  CHECK_EQ(runTo(0x0008), 20 + 21 + 16);
  CHECK_EQ(m.mem[0x4000], 0x5A);
  CHECK_EQ(m.mem[0x4001], 0x5A);
  CHECK_EQ(cpu.hl, 0x4002);

  LOAD(0x3E, 0x12, 0xD3, 0x40, 0x01, 0x41, 0x00, 0xED, 0x78);   // OUT (40h),A; IN A,(C)
  m.portIn = 0x00;
  CHECK_EQ(steps(4), 7 + 11 + 10 + 12);
  CHECK_EQ(m.lastOutPort, 0x1240);
  CHECK_EQ(m.lastOutVal, 0x12);
  CHECK_EQ(cpu.a, 0);
  CHECK_EQ(cpu.f & 0x44, 0x44);                 // Z P
}

static void testDjnz(void) {
  LOAD(0x06, 0x03, 0x10, 0xFE, 0x76);           // LD B,3; DJNZ $
  CHECK_EQ(runTo(0x0004), 7 + 13 + 13 + 8);
  CHECK_EQ(cpu.bc >> 8, 0);

  LOAD(0xAF, 0x20, 0x02, 0x28, 0x00, 0x00);     // XOR A; JR NZ (not taken 7); JR Z (taken 12)
  CHECK_EQ(steps(3), 4 + 7 + 12);
  CHECK_EQ(cpu.pc, 5);
}

static void testIndex(void) {
  LOAD(0xDD, 0x21, 0x00, 0x40,                  // LD IX,4000h      14
       0xDD, 0x36, 0x05, 0x77,                  // LD (IX+5),77h    19
       0xDD, 0x7E, 0x05,                        // LD A,(IX+5)      19
       0xDD, 0x34, 0x05,                        // INC (IX+5)       23
       0xDD, 0x46, 0xFF,                        // LD B,(IX-1)      19
       0xDD, 0xCB, 0x05, 0xC0,                  // SET 0,(IX+5),B   23 (undocumented copy)
       0xDD, 0x26, 0x12,                        // LD IXH,12h       11
       0xDD, 0x7D,                              // LD A,IXL          8
       0xFD, 0x21, 0x34, 0x12,                  // LD IY,1234h      14
       0xFD, 0xE5,                              // PUSH IY          15
       0xDD, 0xE1,                              // POP IX           14
       0xDD, 0xCB, 0x05, 0x46,                  // BIT 0,(IX+5)     20
       0x76);
  m.mem[0x3FFF] = 0x12;
  cpu.sp = 0x8000;
  int t = runTo(0x0022);
  CHECK_EQ(t, 14 + 19 + 19 + 23 + 19 + 23 + 11 + 8 + 14 + 15 + 14);
  CHECK_EQ(m.mem[0x4005], 0x79);
  CHECK_EQ(cpu.bc >> 8, 0x79);
  CHECK_EQ(cpu.a, 0x00);                        // IXL of 1200h
  CHECK_EQ(cpu.ix, 0x1234);
  CHECK_EQ(cpu.iy, 0x1234);
  CHECK_EQ(cpu.hl, 0xFFFF);                     // HL untouched by IX/IY forms
  cpu.ix = 0x4000;
  CHECK_EQ(steps(1), 20);
  CHECK_EQ(cpu.f & 0x40, 0);                    // bit 0 of 79h is set
  CHECK_EQ(cpu.r & 0x7F, 24);                   // 12 instructions, two M1 cycles each

  LOAD(0xDD, 0x00, 0xFD, 0xDD, 0x3E, 0x05);     // prefixes before NOP / LD A,n act as NOPs
  CHECK_EQ(steps(2), 8 + 15);
  CHECK_EQ(cpu.a, 0x05);
  CHECK_EQ(cpu.pc, 6);
}

static void testInterrupts(void) {
  // LD SP,8000h; IM 1; EI; NOP; NOP. /INT held low from the start.
  LOAD(0x31, 0x00, 0x80, 0xED, 0x56, 0xFB, 0x00, 0x00);
  m.mem[0x38] = 0xED; m.mem[0x39] = 0x4D;      // RETI
  cpu.intLine = true;
  CHECK_EQ(steps(3), 10 + 8 + 4);               // nothing taken while DI
  CHECK_EQ(cpu.pc, 6);
  CHECK_EQ(z80_step(&cpu), 4);                  // NOP after EI still runs
  CHECK_EQ(cpu.pc, 7);
  CHECK_EQ(z80_step(&cpu), 13);                 // then RST 38h
  CHECK_EQ(cpu.pc, 0x38);
  CHECK_EQ(cpu.sp, 0x7FFE);
  CHECK_EQ(m.mem[0x7FFE], 0x07);
  CHECK_EQ(m.mem[0x7FFF], 0x00);
  CHECK_EQ(cpu.iff1, 0);
  CHECK_EQ(z80_step(&cpu), 14);                 // RETI
  CHECK_EQ(cpu.pc, 7);
  CHECK_EQ(z80_step(&cpu), 4);                  // still disabled: no second interrupt
  CHECK_EQ(cpu.pc, 8);

  // HALT wake-up: LD SP; IM 1; EI; HALT; NOP
  LOAD(0x31, 0x00, 0x80, 0xED, 0x56, 0xFB, 0x76, 0x00);
  steps(4);
  CHECK_EQ(cpu.halted, 1);
  CHECK_EQ(cpu.pc, 7);
  uint8_t r0 = cpu.r;
  CHECK_EQ(z80_run(&cpu, 10), 12);              // three HALT cycles
  CHECK_EQ(cpu.pc, 7);
  CHECK_EQ((cpu.r - r0) & 0x7F, 3);
  cpu.intLine = true;
  CHECK_EQ(z80_step(&cpu), 13);
  CHECK_EQ(cpu.halted, 0);
  CHECK_EQ(cpu.pc, 0x38);
  CHECK_EQ(m.mem[0x7FFE], 0x07);                // returns after the HALT

  // IM 2: vector from I:FFh
  LOAD(0x31, 0x00, 0x80, 0x3E, 0x90, 0xED, 0x47, 0xED, 0x5E, 0xFB, 0x00);
  m.mem[0x90FF] = 0x34; m.mem[0x9100] = 0x12;
  steps(5);
  cpu.intLine = true;
  steps(1);                                     // NOP after EI
  CHECK_EQ(z80_step(&cpu), 19);
  CHECK_EQ(cpu.pc, 0x1234);

  // NMI keeps IFF2, RETN restores IFF1.
  LOAD(0x31, 0x00, 0x80, 0xFB, 0x00, 0x00);
  m.mem[0x66] = 0xED; m.mem[0x67] = 0x45;
  steps(2);
  z80_nmi(&cpu);
  CHECK_EQ(z80_step(&cpu), 11);
  CHECK_EQ(cpu.pc, 0x66);
  CHECK_EQ(cpu.iff1, 0);
  CHECK_EQ(cpu.iff2, 1);
  CHECK_EQ(z80_step(&cpu), 14);
  CHECK_EQ(cpu.pc, 4);
  CHECK_EQ(cpu.iff1, 1);
}

static void testStackAndExchange(void) {
  LOAD(0x31, 0x00, 0x80, 0x01, 0xD7, 0x34, 0xC5, 0xF1, 0xF5, 0xD1);   // PUSH BC; POP AF; PUSH AF; POP DE
  CHECK_EQ(steps(6), 10 + 10 + 11 + 10 + 11 + 10);
  CHECK_EQ(cpu.a, 0x34);
  CHECK_EQ(cpu.f, 0xD7);
  CHECK_EQ(cpu.de, 0x34D7);
  CHECK_EQ(cpu.sp, 0x8000);

  LOAD(0x3E, 0x11, 0x08, 0x3E, 0x22, 0x08);     // EX AF,AF'
  steps(4);
  CHECK_EQ(cpu.a, 0x11);
  CHECK_EQ(cpu.af2 >> 8, 0x22);

  LOAD(0x01, 0x11, 0x11, 0xD9, 0x01, 0x22, 0x22, 0x21, 0x33, 0x33, 0xD9, 0xEB);   // EXX; EX DE,HL
  CHECK_EQ(steps(6), 10 + 4 + 10 + 10 + 4 + 4);
  CHECK_EQ(cpu.bc, 0x1111);
  CHECK_EQ(cpu.bc2, 0x2222);
  CHECK_EQ(cpu.hl2, 0x3333);
  CHECK_EQ(cpu.de, 0xFFFF);
  CHECK_EQ(cpu.hl, 0xFFFF);

  LOAD(0x31, 0x00, 0x80, 0x21, 0x34, 0x12, 0xE5, 0x21, 0x78, 0x56, 0xE3);   // EX (SP),HL
  CHECK_EQ(steps(5), 10 + 10 + 11 + 10 + 19);
  CHECK_EQ(cpu.hl, 0x1234);
  CHECK_EQ(m.mem[0x7FFE], 0x78);
  CHECK_EQ(m.mem[0x7FFF], 0x56);
}

static void testCalls(void) {
  // LD SP; CALL 10h; HALT ... 10h: XOR A; CALL NZ (not taken); RET NZ (not taken); RET Z
  LOAD(0x31, 0x00, 0x80, 0xCD, 0x10, 0x00, 0x76);
  static const uint8_t sub[] = { 0xAF, 0xC4, 0x00, 0x30, 0xC0, 0xC8 };
  memcpy(m.mem + 0x10, sub, sizeof sub);
  CHECK_EQ(runTo(0x0006), 10 + 17 + 4 + 10 + 5 + 11);
  CHECK_EQ(cpu.sp, 0x8000);

  LOAD(0x31, 0x00, 0x80, 0xCD, 0x08, 0x00, 0x76, 0x00, 0xC9);   // CALL / RET: 17 + 10
  CHECK_EQ(runTo(0x0006), 10 + 17 + 10);

  LOAD(0x31, 0x00, 0x80, 0xEF);                 // RST 28h
  CHECK_EQ(steps(2), 21);
  CHECK_EQ(cpu.pc, 0x28);
  CHECK_EQ(m.mem[0x7FFE], 0x04);

  LOAD(0xC3, 0x10, 0x00);                       // JP nn and JP (HL)
  m.mem[0x10] = 0x21; m.mem[0x11] = 0x00; m.mem[0x12] = 0x20; m.mem[0x13] = 0xE9;
  CHECK_EQ(steps(3), 10 + 10 + 4);
  CHECK_EQ(cpu.pc, 0x2000);
}

static void testRld(void) {
  LOAD(0x21, 0x00, 0x50, 0x3E, 0x12, 0xED, 0x6F);   // RLD
  m.mem[0x5000] = 0x34;
  CHECK_EQ(steps(3), 10 + 7 + 18);
  CHECK_EQ(cpu.a, 0x13);
  CHECK_EQ(m.mem[0x5000], 0x42);
  CHECK_EQ(cpu.f & 0xD6, 0x00);                 // odd parity, H N clear

  LOAD(0x21, 0x00, 0x50, 0x3E, 0x12, 0xED, 0x67);   // RRD
  m.mem[0x5000] = 0x34;
  steps(3);
  CHECK_EQ(cpu.a, 0x14);
  CHECK_EQ(m.mem[0x5000], 0x23);
  CHECK_EQ(cpu.f & 0x04, 0x04);                 // 14h: even parity
}

static void testMisc(void) {
  LOAD(0x00, 0x00, 0x00);
  steps(3);
  CHECK_EQ(cpu.r, 3);

  LOAD(0x3E, 0x85, 0xED, 0x4F, 0x00, 0xED, 0x5F);   // LD R,A keeps bit 7; LD A,R
  steps(4);
  CHECK_EQ(cpu.a, 0x88);                        // 85h + NOP + ED + 5F
  CHECK_EQ(cpu.f & 0x80, 0x80);

  LOAD(0xED, 0x77, 0xED, 0x00);                 // undefined ED opcodes: 8 T NOPs
  CHECK_EQ(steps(2), 16);
  CHECK_EQ(cpu.pc, 4);

  LOAD(0x3E, 0x0F, 0x2F, 0x37, 0x3F);           // CPL; SCF; CCF
  steps(2);
  CHECK_EQ(cpu.a, 0xF0);
  CHECK_EQ(cpu.f & 0x12, 0x12);
  steps(2);
  CHECK_EQ(cpu.f & 0x13, 0x10);                 // H = old carry, C clear

  LOAD(0xED, 0x43, 0x00, 0x60, 0xED, 0x5B, 0x00, 0x60, 0x22, 0x10, 0x60, 0x3A, 0x11, 0x60);
  cpu.bc = 0xBEEF; cpu.hl = 0x1234;
  CHECK_EQ(steps(4), 20 + 20 + 16 + 13);
  CHECK_EQ(cpu.de, 0xBEEF);
  CHECK_EQ(cpu.a, 0x12);
}

// Sum 1..10 with DJNZ, store, HALT.
static void testProgram(void) {
  LOAD(0x3E, 0x00,                              // 0: LD A,0
       0x06, 0x0A,                              // 2: LD B,10
       0x80,                                    // 4: ADD A,B
       0x10, 0xFD,                              // 5: DJNZ 4
       0x32, 0x00, 0x50,                        // 7: LD (5000h),A
       0x76);                                   // A: HALT
  int t = 0;
  while(!cpu.halted) t += z80_step(&cpu);
  CHECK_EQ(m.mem[0x5000], 55);
  CHECK_EQ(t, 7 + 7 + 10 * 4 + 9 * 13 + 8 + 13 + 4);

  // 16-bit multiply by repeated addition: HL = 300 * 7 with DEC C / JR NZ.
  LOAD(0x21, 0x00, 0x00,                        // 0: LD HL,0
       0x11, 0x2C, 0x01,                        // 3: LD DE,300
       0x0E, 0x07,                              // 6: LD C,7
       0x19,                                    // 8: ADD HL,DE
       0x0D,                                    // 9: DEC C
       0x20, 0xFC,                              // A: JR NZ,8
       0x22, 0x00, 0x50,                        // C: LD (5000h),HL
       0x76);
  t = 0;
  while(!cpu.halted) t += z80_step(&cpu);
  CHECK_EQ(cpu.hl, 2100);
  CHECK_EQ(m.mem[0x5000] | (m.mem[0x5001] << 8), 2100);
  CHECK_EQ(t, 10 + 10 + 7 + 7 * (11 + 4) + 6 * 12 + 7 + 16 + 4);
}

int main(void) {
  testReset();
  testAdd();
  testSub();
  testLogic();
  testIncDec();
  testDaa();
  testAlu16();
  testRotates();
  testBit();
  testLdir();
  testCpir();
  testOtir();
  testDjnz();
  testIndex();
  testInterrupts();
  testStackAndExchange();
  testCalls();
  testRld();
  testMisc();
  testProgram();
  if(failures) {
    fprintf(stderr, "z80_test: %d of %d checks failed\n", failures, checks);
    return 1;
  }
  printf("z80_test: all %d checks passed\n", checks);
  return 0;
}
