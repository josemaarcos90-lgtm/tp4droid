#ifndef TG_MD_MD_H
#define TG_MD_MD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m68k.h"
#include "psg.h"
#include "ym2612.h"
#include "z80.h"

// A Mega Drive, as far as the 68000 can tell.
//
// Written from the public documentation of the console: the Sega Genesis / Mega Drive
// hardware manual for the memory map, the VDP register and status layouts (checked against
// the notes collected on SpritesMind) and the I/O ports of the control pads. Not derived
// from any emulator source.
//
// The picture is not drawn yet: the VDP keeps its registers, VRAM, CRAM and VSRAM, answers
// the status port and raises the vertical and horizontal interrupts, which is enough to run
// the game's own code and see how far it gets.
//
// NTSC timing: 262 lines of 488 68000 clocks, the vertical interrupt at line 224, the
// horizontal one at the line in register 10.

#define MD_LINES 262
#define MD_CLOCKS_PER_LINE 488   // 3420 master clocks over 7: 488 4/7, the fraction carried in Md.lineFrac
#define MD_VINT_LINE 224
// The part of the line the picture is drawn in, and the blanking that follows it. The
// horizontal interrupt is raised between the two.
#define MD_VISIBLE_CLOCKS 365

// VDP status register (10 bits; see the notes at SpritesMind).
#define MD_ST_FIFO_EMPTY 0x0200
#define MD_ST_FIFO_FULL 0x0100
#define MD_ST_VINT 0x0080
#define MD_ST_SPRITE_OVER 0x0040
#define MD_ST_SPRITE_COLLIDE 0x0020
#define MD_ST_ODD_FRAME 0x0010
#define MD_ST_VBLANK 0x0008
#define MD_ST_HBLANK 0x0004
#define MD_ST_DMA 0x0002
#define MD_ST_PAL 0x0001

typedef struct MdVdp {
  uint8_t reg[24];
  uint8_t vram[0x10000];
  uint8_t cram[0x80];
  uint8_t vsram[0x50];   // 40 words: the two planes interleaved, one column each
  uint16_t adr;      // where the next data port access goes
  uint8_t code;      // the operation the last command word asked for
  uint16_t latch;    // the first half of a command
  bool latchFull;
  int line;          // the line being drawn
  uint32_t lineClock; // 68000 clocks already spent on this line
  int hintCounter;   // counts down the active lines to the next horizontal interrupt
  bool vblank;
  uint8_t readBuffer;
} MdVdp;

// The buttons a pad can report, as md_headless names them.
#define MD_UP 0x01
#define MD_DOWN 0x02
#define MD_LEFT 0x04
#define MD_RIGHT 0x08
#define MD_A 0x10
#define MD_B 0x20
#define MD_C 0x40
#define MD_START 0x80
#define MD_X 0x100
#define MD_Y 0x200
#define MD_Z 0x400
#define MD_MODE 0x800

// The six button pad's TH-driven counter. It moves on each low to high edge and falls
// back to state 0 after a short pause.
typedef struct {
  bool th;            // the level the 68000 last put on TH
  bool ctrlWrite;     // the control port was set to drive TH
  uint8_t counter;    // the six button read state, 0 to 7
  uint64_t lastChange; // 68000 clocks of the last TH change
} MdPad;

enum { MD_EXTRA_VIEW2 = 0x8000, MD_EXTRA_SHOWN = 0x4000 };   // SHOWN: the game's own list has it too

// A race for two with one player's view over the whole picture, and the other's, if asked, for a
// small window over it (256 x 104, without its dashboard). What the game does is the same.
typedef struct MdSolo {
  int player;        // 1 or 2
  bool inset, insetShown;
  struct MdSoloLine { uint16_t hsA, hsB, vsA, vsB; } line[224];   // the scrolls of the game's lines
  uint32_t insetPixels[256 * 104];
} MdSolo;

// The widescreen picture, for the games that know how to draw beyond 256 pixels.
// The game does the extra work when this is set: the renderer draws the world as wide
// as the window, keeps the HUD at its distance from the sides and the car in the centre.
typedef struct {
  bool race;         // false outside a race: the extra picture is black (4:3 fallback)
  int margin;        // extra pixels on each side
  int width;         // 256 + 2 * margin
  int hudTile1;      // sprites with tiles up to this one are the HUD's (they stay on their side)
  int hudLine1;      // ... when they start above this line (the car in the air uses such tiles too)
  // Plane B rows whose cells holding `fillFrom` (a transparent tile the narrow screen never
  // shows) are drawn as `fillTo` (the tile the rest of the row repeats). The VRAM is not
  // changed.
  uint64_t fillRows;
  uint16_t fillFrom[64], fillTo[64];
  // Sprites only the wide screen shows (the game's original screen culls them), in sprite
  // table form with x in the original screen's coordinates. Drawn behind the game's own.
  // (In a race for two, player 2's have MD_EXTRA_VIEW2 in the x word.)
  const uint16_t (*extras)[4];
  int extraCount;
  // Full height: the picture has all 224 lines, without the game's black bands (the window
  // over the top lines, the display turned off at the bottom). The lines with `set` use
  // these scroll values instead of the VDP's (the game's own, worked out for lines it does
  // not show; see md_tg2.c).
  bool full;
  // A race for two: two views, one above the other, each with a dashboard and a car of its own
  // in plane A (player 1's in its left half, scroll 0, player 2's in its right, scroll 256).
  bool two;
  // A race for two at full height: the game's views (95 and 96 lines) are in black bands. They
  // are moved apart to the picture's halves, and the sky goes on above each (md_renderWide).
  bool tall;
  // Not in a saved state (md_tg2_save_state leaves these two out).
  const int16_t* extraGround;   // for `solo`: the line each stands on
  MdSolo* solo;                 // or NULL
  // rowB, when set, is the line's row of plane B: 512 pixels as md_planePixelAt gives them.
  // noA: plane A has nothing on the line.
  struct { bool set, noA; uint16_t hsA, hsB, vsA, vsB; const int16_t* rowB; } line[224];
} MdWide;

typedef struct Md {
  const uint8_t* rom;
  size_t romSize;
  uint8_t ram[0x10000];
  MdVdp vdp;
  M68k cpu;
  Psg psg;

  // Interrupts the VDP is asking for. The part drops them when the 68000 acknowledges.
  bool vintPending;
  bool hintPending;
  bool dmaBusy;
  bool dmaFillPending;   // a fill waits for the value to be written to the data port

  // The Z80's bus, which the 68000 asks for before it touches the sound chip.
  uint16_t padButtons[2];  // the buttons held on each pad, MD_* bits
  MdPad pad[2];
  unsigned long padReads[2]; // how often the game looked at each pad
  unsigned long z80Reads;    // how often the 68000 looked into the Z80's space
  bool z80BusRequested;
  bool z80ResetHeld;      // $A11200 bit 8 written 0: the Z80 and the YM2612 held in reset

  // The sound half: the Z80 with its 8 KB, the YM2612 and the PSG (above), run behind the
  // 68000 and caught up whenever the 68000 touches them and at the end of every line.
  Z80 z80;
  Ym2612 ym;
  uint8_t zram[0x2000];
  uint16_t zbank;          // the Z80's window into the 68000's space, in 32 KB steps
  uint64_t soundClock;     // the 68000 clock the sound half has reached
  int ymPhase;             // 68000 clocks into the YM2612's next sample (144 per sample)
  int z80Owed;             // Z80 cycles owed, in fifteenths (the Z80 runs at 7/15 of the 68000)
  int z80IntLeft;          // Z80 cycles its interrupt line stays up after the vertical blank
  // Sound made and not taken yet: stereo frames at the YM2612's rate (about 53267 Hz).
  int16_t* audio;
  int audioLen, audioCap;

  uint64_t clocks;          // 68000 clocks since reset, for the pad timeouts
  int overshoot;            // clocks the last instruction ran past the end of its slice, owed by the next
  int frame;
  uint32_t* pixels;  // 320 x 224, the picture as it is drawn; NULL to skip drawing
  uint32_t* widePixels; // wide.width x 224, the widescreen picture; NULL to skip it
  MdWide wide;
  unsigned long dataWrites;  // words written through the VDP data port
  unsigned long dmaCommands; // control commands that asked for a DMA transfer
  // The last few DMA commands, as the two control words plus the length registers, so a
  // tool can work out what the game meant by them.
  unsigned long writesTo[8]; // data port writes per destination code
  int dmaSetupFor;
  unsigned long vintCount;   // how many times the vertical interrupt reached the 68000
  unsigned long hintCount;   // and the horizontal one
  // Requests: the ones the VDP raised. A request that arrives while the previous one has not
  // been acknowledged is a loss, so requests = delivered + lost + (pending ? 1 : 0).
  unsigned long vintRequests;
  unsigned long hintRequests;
  unsigned long vintLost;
  unsigned long hintLost;

  // Called after every 68000 instruction, for tools. Optional.
  void (*stepHook)(void* ctx, struct Md* md);
  void* stepCtx;
  // Called for every DMA transfer, before it runs. Optional.
  void (*dmaHook)(void* ctx, struct Md* md, uint32_t src, uint32_t len, uint16_t dest, bool fill);
  void* dmaCtx;
  // Called for every visible line, before it is drawn. Optional.
  void (*lineHook)(void* ctx, struct Md* md, int line);
  void* lineCtx;
  // The 68000 runs `overclock` times its clocks (0 or 1: as the console's); time (the
  // counters, the interrupts, the sound) keeps the real pace. ocCarry: its clocks not yet
  // turned into real ones. Last, so that states saved before they came still load.
  int overclock, ocCarry;
  // Time as the console keeps it, after the overclock (states from before these load with
  // them reset). A line is 3420 master clocks, 488 4/7 of the 68000's: lineFrac carries the
  // sevenths. refreshLeft: quarter clocks to the memory's next refresh (md.c).
  int lineFrac, refreshLeft;
  // The I/O ports' data latches and control registers (pads, then the expansion port).
  uint8_t ioData[3], ioCtrl[3];
  // A DMA's time (md.c, dmaTime): the clocks the 68000 still waits for a transfer from its
  // memory, and those a fill or a copy still keeps the VDP busy.
  int dmaStall, dmaBusyLeft;
  // The VDP's write queue: when each of the last four data port writes is through, in
  // master clocks (md->clocks * 7).
  uint64_t fifoDone[4];
} Md;

// Power on with `rom` (kept, not copied).
Md* md_create(const uint8_t* rom, size_t size);
void md_free(Md* md);
void md_reset(Md* md);
// Runs one whole frame: the 68000 for 262 lines, with the interrupts the VDP raises.
void md_runFrame(Md* md);
// Runs the lines until at least `clocks` 68000 clocks have passed.
void md_runClocks(Md* md, int clocks);

uint16_t md_read16(Md* md, uint32_t adr);
void md_write16(Md* md, uint32_t adr, uint16_t val);
uint8_t md_read8(Md* md, uint32_t adr);
void md_write8(Md* md, uint32_t adr, uint8_t val);
uint16_t md_status(const Md* md);

// The YM2612's sample rate, the rate md_takeAudio's sound is at.
#define MD_AUDIO_RATE ((double) YM2612_CLOCK_NTSC / YM2612_CLOCKS_PER_SAMPLE)
// Moves up to `max` stereo frames of the sound made so far into `out` (interleaved int16);
// returns how many. Sound not taken keeps piling up, up to a second's worth.
int md_takeAudio(Md* md, int16_t* out, int max);

// Save states: md_save_state(md, NULL) gives the size.
int md_save_state(const Md* md, uint8_t* data);
bool md_load_state(Md* md, const uint8_t* data, int size);

// Draws one line of the picture with the VDP state as it is now. `width` is 320 or 256.
void md_renderLine(const MdVdp* vdp, int line, uint32_t* pixels, int width);
// The widescreen line: the world with the game's scroll, the HUD and car bands moved to
// their new places, and the first OAM entries moved with the right HUD. The game sets the
// bands in Md.wide.
void md_renderLineWide(const MdVdp* vdp, int line, uint32_t* pixels, int width, const MdWide* wide);
// The same into the whole picture (wide->width x 224), in its place there: with wide->tall, the
// first line of each view gives the sky above it too.
void md_renderWide(const MdVdp* vdp, int line, uint32_t* picture, const MdWide* wide);
// The row of plane B a line shows (from 432 on, Top Gear 2's sky).
int md_rowB(const MdVdp* vdp, int line);
// With `tall`: the lines of sky above each view, and the views' first and last lines.
enum { MD_TALL_SKY1 = 15, MD_TALL_SKY2 = 16, MD_VIEW1_TOP = 8, MD_VIEW1_END = 103, MD_VIEW2_TOP = 111, MD_VIEW2_END = 207 };
// A pixel of plane A (0) or B (1) at a point of the plane (no scroll): the colour index
// (palette * 16 + colour) with bit 8 for the cell's priority, or -1 where it is transparent.
int md_planePixelAt(const MdVdp* vdp, int plane, int x, int y);

#endif
