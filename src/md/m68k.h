#ifndef TG_MD_M68K_H
#define TG_MD_M68K_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Motorola 68000 interpreter, the Mega Drive's main CPU.
//
// Written from the public documentation of the part: the M68000 Programmer's Reference
// Manual (instruction encodings, effective addresses, the exception frames and the user /
// supervisor state) and the M68000 User's Manual's instruction timing table. Not derived
// from any emulator source.
//
// Everything lives in the struct: no globals, no allocation. The host fills in ctx, the
// four bus callbacks and optionally iack, calls m68k_reset, then m68k_step / m68k_run.
// Word and long accesses are big-endian. An access to an odd address raises the address
// error exception, as the part does.
//
// Interrupts are level-triggered: the host sets irqLine to the level it is asserting (1-7,
// 0 for none) and the CPU takes it at the next instruction boundary if the level is above
// the mask in SR. Level 7 is not maskable. Without an iack callback the vector is the
// autovector of the level (25-31), which is what the Mega Drive's VDP asks for.

typedef struct M68k {
  uint32_t d[8];   // data registers
  uint32_t a[8];   // address registers; a[7] is the active stack pointer
  uint32_t pc;     // program counter
  uint16_t sr;     // status register (see the M68K_* flag bits)
  uint32_t usp;    // the stack pointer the other mode is not using
  uint32_t ssp;
  bool stopped;    // STOP was executed and no interrupt has come yet
  uint8_t irqLine; // level the host is asserting, 0 for none

  void* ctx;
  uint16_t (*read16)(void* ctx, uint32_t adr);
  void (*write16)(void* ctx, uint32_t adr, uint16_t val);
  uint8_t (*read8)(void* ctx, uint32_t adr);
  void (*write8)(void* ctx, uint32_t adr, uint8_t val);
  // Interrupt acknowledge: returns the vector number for `level`, or 0 to use the
  // autovector. Optional.
  int (*iack)(void* ctx, int level);
} M68k;

// Status register bits.
#define M68K_T 0x8000
#define M68K_S 0x2000
#define M68K_I 0x0700
#define M68K_X 0x0010
#define M68K_N 0x0008
#define M68K_Z 0x0004
#define M68K_V 0x0002
#define M68K_C 0x0001

// Power-on / RESET state: supervisor mode, interrupts masked, then the stack pointer and
// the program counter from the vector table at 0. Leaves ctx, the callbacks and irqLine
// untouched.
void m68k_reset(M68k* m);
// Runs one instruction, or takes a pending interrupt; returns the clocks it used (a
// multiple of 4).
int m68k_step(M68k* m);
// After m68k_step: the clocks at the end of that instruction in which a refresh of the
// console's memory would hold it up (md.c): all of them but the inner work of a few
// instructions. `clocks` is what the step returned.
int m68k_refresh_window(int clocks);
// Steps until at least `clocks` have been used; returns the clocks actually used.
int m68k_run(M68k* m, int clocks);

// Reads the next instruction at `addr` out of a flat image (a ROM, or a test program) and
// writes "mnemonic operands" into out. Returns its length in bytes, or 0 when the words at
// `addr` are not a 68000 instruction. `size` bounds the reads.
int m68k_disassemble(const uint8_t* code, size_t size, uint32_t addr, char* out, size_t outSize);

#endif
