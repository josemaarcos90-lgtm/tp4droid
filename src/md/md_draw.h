#ifndef TG_MD_DRAW_H
#define TG_MD_DRAW_H

#include <stdbool.h>
#include <stdint.h>

#include "md.h"

// The Mega Drive Top Gear 2's race, drawn from the state of the game and not from the picture
// its VDP was given: as wide as asked, on all 224 lines, at any moment.
//
// md_draw_build copies the machine's memory and runs the race frame's C routines
// (src/md/port) on the copy, with limits that go past the original screen. md_draw_render
// then draws what they worked out. The game's machine is only read.

typedef struct MdDraw MdDraw;

typedef struct MdDrawView {
  int margin;    // pixels added on each side, 0 to 96
  bool full;     // all 224 lines; false: the original's 200, black above and below
  bool strict;   // the original's limits too (the VDP's sprites a line and in all, the road
                 // given up when it is far to a side): for comparing with its picture
} MdDrawView;

// The ROM is kept, not copied.
MdDraw* md_draw_create(const uint8_t* rom, size_t size);
void md_draw_free(MdDraw* d);
// The picture of the race as `md` has it now (one player). Only during a race.
void md_draw_build(MdDraw* d, const Md* md, MdDrawView view);
// Pictures between the game's: its logic moves everything 60 times a second, and draws one
// in three. md_draw_keep takes the state after each video frame (the logic and the race
// frame's routines must be whole then: native mode, md_lockstep.h); md_draw_between builds the
// picture at `part` (0 to 1) of the way from the last state but one to the last. Positions
// are in between; what has no middle (texts, shapes, counters) is the first one's until the
// whole way. The road, the rain and the moving objects go by finer steps than the original's,
// so even at 1 the picture isn't its, to the pixel. Of no effect on the game.
void md_draw_keep(MdDraw* d, const Md* md);
// After a loaded state, outside a race, or anything else that isn't the last state's future.
void md_draw_forget(MdDraw* d);
// False, and nothing built, until one state is kept (with one, it is the picture at any part).
bool md_draw_between(MdDraw* d, double part, MdDrawView view);
// The picture built, (256 + 2 * margin) x 224 XRGB pixels.
void md_draw_render(MdDraw* d, uint32_t* pixels);
// For tests: what a line of the picture built shows of the road: where its middle is (on the
// original screen) and the row of its texture. False above the horizon.
bool md_draw_line(const MdDraw* d, int y, int* side, int* row);

#endif
