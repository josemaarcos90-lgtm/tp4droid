#ifndef TG_MD_LOCKSTEP_H
#define TG_MD_LOCKSTEP_H

#include <stdbool.h>
#include <stdio.h>

#include "md.h"

// Runs the Mega Drive Top Gear 2's translated routines (md_port.h) where the 68000 reaches
// them. The same scheme as the SNES games' (src/lockstep.h), for the 68000.
//
// Off: everything is emulated. Native: each translated routine runs instead of the original,
// in no time (but the race loop keeps the original's pace: md_port_pace). Verify: at each call, from the machine as it is there, the original runs on its
// own (interrupts held off, time stopped) until it returns to the caller; then the C version
// from the same machine; and the two results are compared: the 68000's registers, the RAM
// (but the stack below the call, which is scratch), the VDP (registers, VRAM, CRAM, VSRAM,
// its port state), the Z80's RAM, the YM2612, the PSG and the bus state. Then the machine is
// put back as it was at the call and the original runs for real, so verify mode never
// changes what the game does. Holding time still is what makes the two runs comparable: the
// game's horizontal interrupts land in nearly every routine of the race.
//
// A call whose original doesn't return within a bound (one that waits for an interrupt)
// counts as unchecked.

typedef enum { MD_PORT_OFF, MD_PORT_VERIFY, MD_PORT_NATIVE } MdPortMode;

typedef struct MdLockstep MdLockstep;

MdLockstep* md_lockstep_create(MdPortMode mode);
void md_lockstep_destroy(MdLockstep* ls);
MdPortMode md_lockstep_mode(const MdLockstep* ls);
// After a reset or a loaded state: drops the calls in progress.
void md_lockstep_reset(MdLockstep* ls);
// Native mode: video frames since the race loop's last picture, up to md_port_pace (by then it
// no longer matters), to keep with a state and put back once it is loaded: the loop then goes
// on exactly as it would have.
int md_lockstep_since(const MdLockstep* ls, const Md* md);
void md_lockstep_set_since(MdLockstep* ls, const Md* md, int since);
// From the machine's step hook, after every instruction (md->cpu.pc is the next one).
void md_lockstep_step(MdLockstep* ls, Md* md);
// Per-routine counts and the first mismatches; returns the number of mismatches.
int md_lockstep_report(const MdLockstep* ls, FILE* f);
// Instructions the 68000 ran for real since the last call, but those of the wait loops
// (md_port_idle; in native mode the translated routines run none), how many translated
// calls there were, and (verify mode) how many of those instructions belong to calls the C
// versions replace: covered / emulated is the share of the work already in C.
void md_lockstep_take_counts(MdLockstep* ls, unsigned long* emulated, unsigned long* translated,
                             unsigned long* covered);

#endif
