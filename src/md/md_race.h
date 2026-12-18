#ifndef TG_MD_RACE_H
#define TG_MD_RACE_H

#include "md.h"

// The Mega Drive Top Gear 2's race rendering routines, translated to C so the
// widescreen and high frame rate modes can use them.
//
// The CPU must be at the entry of the routine being replaced. On return the CPU
// is at the original routine's exit point with the RAM, VRAM and registers the
// original would have left, except for the instruction cycles the original
// spent (the caller runs the C code instead of the 68000).
void md_race_objectLoop(Md* md, int margin);

// The widescreen as an observer: with the CPU at the same entry ($00B5D8), reads the state
// (nothing is written: the game goes on running the original loop) and lists the sprites
// the loop would add with the screen `margin` pixels wider on each side, `top` lines
// taller above (each view, in a race for two) and `bottom` lines below, but doesn't add on the original screen. Each is four words as in the sprite table (y + 128, size with link
// 0, tile, x + 128 in the original screen's coordinates). Returns how many were stored, at
// most `max`.
// With `ground`, the ones the original screen shows are listed too (MD_EXTRA_SHOWN in the x
// word), and for each the line of the screen its object stands on.
int md_race_extraSprites(const Md* md, int margin, int top, int bottom, uint16_t (*out)[4], int16_t* ground, int max);

#endif
