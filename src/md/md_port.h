#ifndef TG_MD_PORT_H
#define TG_MD_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "md.h"

// Routines of the Mega Drive Top Gear 2 translated from its 68000 code to C (src/md/port).
//
// While the translation is incomplete, a translated routine runs where the 68000 reaches its
// entry point: instead of the original (native mode) or beside it, to check it (verify mode;
// see md_lockstep.h). It works on the machine as the original does: its registers are the
// 68000's (md->cpu.d, md->cpu.a, the flags in md->cpu.sr) and memory goes through the bus
// (md_read16 / md_write16 ...). It leaves the registers and memory as the original would;
// the lockstep then takes the CPU back to the caller. As the callers are translated too, these
// register-level signatures turn into ordinary C parameters and return values.

typedef void MdPortFn(Md* md);

enum {
  MD_CALL_RTS = 0,   // reached by JSR / BSR, ends with RTS: the return address is on the stack
  MD_CALL_SPAN = 1,  // a stretch of code from the entry to MdPortFunc.exit, the stack as it was
  MD_CALL_RTE = 2,   // an interrupt handler, ends with RTE: the saved SR, then the return address
  MD_CALL_WAIT = 3,  // a stretch of code up to the next wait loop (the start of a range in
                     // md_port_idle) or to MdPortFunc.exit, the stack as it was; the C version
                     // sets md->cpu.pc to the one it comes to
};

// Registers the callers never read after the routine. They aren't compared, and in verify
// mode the game gets junk in them once it is back at the caller, so the recording tests
// prove nothing reads them.
#define MD_DEAD_D(n) (1u << (n))
#define MD_DEAD_A(n) (1u << (8 + (n)))   // a0..a6
#define MD_DEAD_FLAGS (1u << 16)         // X, N, Z, V and C
#define MD_DEAD_D0_D7 0xFFu
#define MD_DEAD_A0_A6 0x7F00u

// The routine runs only in native mode; verify mode runs the original.
#define MD_PORT_NATIVE_ONLY 1u

typedef struct MdPortFunc {
  uint32_t addr;     // entry point
  const char* name;
  MdPortFn* fn;
  uint8_t call;      // MD_CALL_*
  uint32_t exit;     // MD_CALL_SPAN: where the stretch ends; MD_CALL_WAIT: another end, or 0
  uint32_t dead;     // MD_DEAD_*
  uint32_t flags;    // MD_PORT_*
} MdPortFunc;

// The translated routines, in address order (src/md/port/registry.c).
extern const MdPortFunc md_port_funcs[];
extern const int md_port_func_count;
const MdPortFunc* md_port_find(uint32_t addr);
// Wait loops ([from, to) address ranges): instructions there are not counted as work.
extern const uint32_t md_port_idle[][2];
extern const int md_port_idle_count;
// Native mode: the fewest video frames from one stretch after a wait (MD_CALL_WAIT) to the
// next. The C versions take no time, and the game counts on the time its own code took.
extern const int md_port_pace;

// How far past the original screen the race frame's routines go, for a picture of our own
// (md_draw.c): all zero while they run as the game's. And what that picture needs to know
// that the machine's memory doesn't say: how many sprites the list had room left for (it
// fills from the end) before the dashboard's were added, before the messages' and after.
typedef struct MdPortView {
  int margin;      // pixels on each side
  int bottom;      // lines below the last
  int roomWorld, roomDash, roomAll;
  bool smooth;     // places finer than the game's: the road between two of its lines, the
                   // moving objects between two of their steps
} MdPortView;
extern MdPortView md_port_view;

// Modern controls: how far a player's stick and triggers are, 1 to 255 (64 for the pedals),
// 0 for all the way. The car's C routines look at md_port_pad, NULL unless the game is being
// run by them (md_tg2.c); where the 68000 runs the car, md_tg2.c's hooks do the same.
typedef struct MdPortPad {
  int steer, gas, brake;
  int gasPulse, brakePulse;   // the pedals' share of the button so far
} MdPortPad;
extern MdPortPad* md_port_pad;   // two: player 1's and player 2's (the car says which)
// The car's actions (+$30) with the pedals part-way: the buttons for that share of the car's
// updates (the car settles at the speed that gives).
uint8_t md_port_padActions(MdPortPad* pads, uint32_t car, uint8_t actions);
// The car's turn (+$10) with the stick part-way: held within +-32 times the square of its
// share (half way turns a quarter as hard: small moves of the stick steer gently).
int16_t md_port_padTurn(const MdPortPad* pads, uint32_t car, uint8_t actions, int16_t turn);

// Called by a translated routine, before it changes anything, for a case it doesn't handle
// (yet): the call then runs the original.
void md_port_decline(void);
bool md_port_take_declined(void);

// Runs original code from a translated routine: a JSR / BSR to `target` that comes back to
// `ret` (the address after the original's call instruction), with the registers as they are
// in md->cpu. Translated routines reached inside run as the original. Interrupts are held
// off and no time passes meanwhile (the C code around it takes none either).
void md_port_call(Md* md, uint32_t target, uint32_t ret);
// Not the game's: called before every instruction md_port_call runs, and at the entry of the
// C object loop (md_race_objectLoop), as the 68000 would reach $00B5D8. NULL but while
// md_tg2.c builds a picture on a copy of the machine (a race for two, drawn from its state).
extern void (*md_port_watch)(Md* md);

// 68000-style helpers for translated code.
static inline uint16_t md_lo(uint32_t v) { return (uint16_t) v; }
static inline uint32_t md_setLo(uint32_t v, uint16_t w) { return (v & 0xFFFF0000u) | w; }
static inline uint32_t md_setLoB(uint32_t v, uint8_t b) { return (v & 0xFFFFFF00u) | b; }
static inline uint32_t md_read32(Md* md, uint32_t a) {
  return (uint32_t) md_read16(md, a) << 16 | md_read16(md, a + 2);
}
static inline void md_write32(Md* md, uint32_t a, uint32_t v) {
  md_write16(md, a, (uint16_t) (v >> 16));
  md_write16(md, a + 2, (uint16_t) v);
}

#endif
