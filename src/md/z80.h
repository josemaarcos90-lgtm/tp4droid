#ifndef TG_MD_Z80_H
#define TG_MD_Z80_H

#include <stdbool.h>
#include <stdint.h>

// Zilog Z80 interpreter, used to run the Mega Drive sound driver.
// Everything lives in the struct: no globals, no allocation. The host fills in ctx and the
// four bus callbacks, calls z80_reset, then z80_step / z80_run. /INT is level-triggered:
// the host sets intLine and clears it when it wants the request gone.
typedef struct Z80 {
  // Main register set. A and F are kept as bytes, the other pairs as 16-bit words.
  uint8_t a, f;
  uint16_t bc, de, hl;
  // Alternate set (EX AF,AF' / EXX).
  uint16_t af2, bc2, de2, hl2;
  uint16_t ix, iy, sp, pc;
  uint8_t i, r;        // interrupt vector base, refresh counter (bit 7 only changes via LD R,A)
  bool iff1, iff2;     // interrupt enable flip-flops
  uint8_t im;          // interrupt mode 0/1/2
  bool halted;         // executing HALT, waiting for an interrupt
  bool eiDelay;        // last instruction was EI: /INT is not sampled before the next one
  bool nmiPending;     // edge latched by z80_nmi
  uint16_t wz;         // internal address latch (MEMPTR), feeds the undocumented flag bits of BIT (HL)

  void* ctx;
  uint8_t (*read)(void* ctx, uint16_t adr);
  void (*write)(void* ctx, uint16_t adr, uint8_t val);
  uint8_t (*in)(void* ctx, uint16_t port);
  void (*out)(void* ctx, uint16_t port, uint8_t val);
  bool intLine;   // level-triggered /INT, set by the host
} Z80;

// Power-on / RESET state. Leaves ctx, the callbacks and intLine untouched.
void z80_reset(Z80* z);
// Runs one instruction (or takes a pending interrupt / a HALT cycle); returns T-states used.
int z80_step(Z80* z);
// Steps until at least `cycles` T-states have run; returns the T-states actually run.
int z80_run(Z80* z, int cycles);
// Requests a non-maskable interrupt; taken before the next instruction.
void z80_nmi(Z80* z);

#endif
