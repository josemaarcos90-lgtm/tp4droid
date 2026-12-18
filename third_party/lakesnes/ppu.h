
#ifndef PPU_H
#define PPU_H

#include <stdint.h>
#include <stdbool.h>

typedef struct Ppu Ppu;
struct PpuSoloRow;
struct PpuSoloObjs;

#include <stdio.h>

#include "snes.h"
#include "statehandler.h"

typedef struct BgLayer {
  uint16_t hScroll;
  uint16_t vScroll;
  bool tilemapWider;
  bool tilemapHigher;
  uint16_t tilemapAdr;
  uint16_t tileAdr;
  bool bigTiles;
  bool mosaicEnabled;
} BgLayer;

typedef struct Layer {
  bool mainScreenEnabled;
  bool subScreenEnabled;
  bool mainScreenWindowed;
  bool subScreenWindowed;
} Layer;

// Top Gear port: lines can be drawn wider than 256 pixels (widescreen, ppu_full.c), up to
// this many pixels more on each side. The sprite line buffers have room for that: index
// them with PPU_OBJX(x).
#define PPU_WIDE_MAX 96
#define PPU_LINE_BUF (256 + 2 * PPU_WIDE_MAX)
#define PPU_OBJX(x) ((x) + PPU_WIDE_MAX)

// Top Gear port: widescreen has room for more sprites than the SNES's 128 (Top Gear 3000,
// whose race objects come from the DSP-4 chip and fill the 128 on the wider screen). The
// port keeps the pieces past the 128th of each sprite list (PpuObjExtra); when the game sends
// that list to OAM, they follow its 128 entries, from entry 128 on. They are race objects
// only (never the HUD), and only wide lines show them.
#define PPU_EXTRA_OBJS 128
#define PPU_OBJS (128 + PPU_EXTRA_OBJS)
#define PPU_EXTRA_LISTS 4
typedef struct PpuObjExtra {
  uint16_t at;  // the low RAM address of the list's first entry (0: none)
  uint16_t n;
  uint16_t oam[PPU_EXTRA_OBJS * 2];  // as OAM's low table: x | y << 8, then tile and flags
  uint8_t high[PPU_EXTRA_OBJS];      // as OAM's high table: x bit 8 | size << 1
  int16_t ground[PPU_EXTRA_OBJS];
  uint8_t flag[PPU_EXTRA_OBJS];
  uint16_t ident[PPU_EXTRA_OBJS];
  int16_t anchorX[PPU_EXTRA_OBJS], anchorY[PPU_EXTRA_OBJS];
} PpuObjExtra;

typedef struct WindowLayer {
  bool window1enabled;
  bool window2enabled;
  bool window1inversed;
  bool window2inversed;
  uint8_t maskLogic;
} WindowLayer;

struct Ppu {
  Snes* snes;
  // vram access
  uint16_t vram[0x8000];
  uint16_t vramPointer;
  bool vramIncrementOnHigh;
  uint16_t vramIncrement;
  uint8_t vramRemapMode;
  uint16_t vramReadBuffer;
  // cgram access
  uint16_t cgram[0x100];
  uint8_t cgramPointer;
  bool cgramSecondWrite;
  uint8_t cgramBuffer;
  // oam access
  uint16_t oam[0x100 + PPU_EXTRA_OBJS * 2];  // Top Gear port: the entries from 128 on are the extra ones
  uint8_t highOam[0x20 + PPU_EXTRA_OBJS / 4];
  uint8_t oamAdr;
  uint8_t oamAdrWritten;
  bool oamInHigh;
  bool oamInHighWritten;
  bool oamSecondWrite;
  uint8_t oamBuffer;
  // object/sprites
  bool objPriority;
  uint16_t objTileAdr1;
  uint16_t objTileAdr2;
  uint8_t objSize;
  int16_t objGround[PPU_OBJS];  // Top Gear port: the line each entry's object stands on, or PPU_NO_GROUND
  uint8_t objFlag[PPU_OBJS];    // Top Gear port: PPU_OBJ_GHOST: drawn see-through; PPU_OBJ_LEFT
  uint8_t objExtras;            // Top Gear port: how many entries from 128 on are in use (widescreen)
  // Top Gear port, high frame rate: which object each entry belongs to (0: none) and that
  // object's position, so in-between frames can move it; and the line's road depth (track
  // units x 8 ahead of the camera, PPU_NO_DEPTH off the road) and camera position.
  uint16_t objIdent[PPU_OBJS];
  int16_t objAnchorX[PPU_OBJS], objAnchorY[PPU_OBJS];
  int16_t lineDepth;
  uint16_t lineCam;
  bool timeOver;
  bool rangeOver;
  bool objInterlace;
  // background layers
  BgLayer bgLayer[4];
  uint8_t scrollPrev;
  uint8_t scrollPrev2;
  uint8_t mosaicSize;
  uint8_t mosaicStartLine;
  // layers
  Layer layer[5];
  // mode 7
  int16_t m7matrix[8]; // a, b, c, d, x, y, h, v
  uint8_t m7prev;
  bool m7largeField;
  bool m7charFill;
  bool m7xFlip;
  bool m7yFlip;
  bool m7extBg;
  // mode 7 internal
  int32_t m7startX;
  int32_t m7startY;
  // windows
  WindowLayer windowLayer[6];
  uint8_t window1left;
  uint8_t window1right;
  uint8_t window2left;
  uint8_t window2right;
  // Top Gear port: the same edges for wide lines, which may lie past the old edges. An
  // edge at the old screen edge carries on to the wider one, unless the game's port said
  // where it really is (winWide, by the work RAM byte HDMA sent it from).
  int16_t window1leftW, window1rightW, window2leftW, window2rightW;
  // color math
  uint8_t clipMode;
  uint8_t preventMathMode;
  bool addSubscreen;
  bool subtractColor;
  bool halfColor;
  bool mathEnabled[6];
  uint8_t fixedColorR;
  uint8_t fixedColorG;
  uint8_t fixedColorB;
  // settings
  bool forcedBlank;
  uint8_t brightness;
  uint8_t mode;
  bool bg3priority;
  bool evenFrame;
  bool pseudoHires;
  bool overscan;
  bool frameOverscan; // if we are overscanning this frame (determined at 0,225)
  bool interlace;
  bool frameInterlace; // if we are interlacing this frame (determined at start vblank)
  bool directColor;
  // latching
  uint16_t hCount;
  uint16_t vCount;
  bool hCountSecond;
  bool vCountSecond;
  bool countersLatched;
  uint8_t ppu1openBus;
  uint8_t ppu2openBus;
  // pixel buffer (xbgr)
  // times 2 for even and odd frame
  uint8_t pixelBuffer[512 * 4 * 239 * 2];
  uint8_t pixelOutputFormat;
  // Top Gear port: race frames redrawn wider (widescreen) or with the 1-player view over the
  // whole screen (ppu_full.c). During a frame the game sets *raceFrame to PPU_RACE_FRAME
  // (and PPU_FULL_VIEW) when the next frame shows a race; the PPU then keeps the state of
  // each line as it is drawn and redraws the screen from them at the start of vblank.
  const int16_t* objGrounds;  // by low RAM address of an OAM entry (ppu_tagObj)
  const uint8_t* objFlags;    // the same for objFlag
  const int16_t* winWide;     // by work RAM address: a window edge's wide position, valid
  const uint16_t* winKey;     // where winKey is $100 | the byte there
  const uint16_t* objIdents;  // the same for objIdent, objAnchorX and objAnchorY
  const int16_t* objAnchorXs;
  const int16_t* objAnchorYs;
  const PpuObjExtra* objExtra;  // PPU_EXTRA_LISTS of them, or NULL
  const int16_t* lineDepths;  // by low RAM address of a line's BG3 scroll entry
  const uint16_t* lineCams;
  bool interp;                // keep the last two race frames for ppu_interpCompose
  bool interpSpans;           // ... the last two pictures, which last several frames (PPU_NEW_PICTURE)
  const bool* twoViews;       // interpSpans: the race shows two players' views (Top Gear 3000)
  uint8_t* raceFrame;
  // viewLow with PPU_SOLO (Top Gear 3000, one player's view of a 2-player race): the rows of
  // the 1-player view above the half, worked out by the game's code (port3/solo_view.c).
  // Fills rows 0 to SCREEN_LINES - 1 of the picture the half shows: the one sent with this
  // OAM, else the one whose rows 116 to 219 have this scroll (BG1 h, v, BG2 h, v each: the
  // half's rows); false when there is none. objs: that view's sprites (its whole list, the
  // objects whole up to the view's top).
  bool (*soloRows)(const uint16_t* half, const uint16_t* oam, int player, struct PpuSoloRow* rows, struct PpuSoloObjs* objs);
  struct PpuFullView* full;
  uint8_t fullArmed;   // this frame's flags, latched at the last vblank
  uint8_t fullShown;   // the flags of the frame on show (0 when it was not redrawn)
  bool fullComposing;
  bool fullSkipDraw;   // the last race frame was redrawn: this one's lines need not be drawn as they come
  int16_t objShift[PPU_OBJS];  // while composing: how far each entry moves down
  bool hudMapTop;              // full view: the map stays at the top left
  bool hudStay;                // full view: the HUD keeps its rows (Top Gear 2 draws it over the view)
  bool hudSpeedBottom;         // full view: the speedometer and timer go to the bottom right
  float roadScale;            // full view: how much taller the road is drawn (0: 1.3, horizon low as in the original)
  int wideMargin;             // widescreen: extra pixels on each side (0: off)
  bool camSmooth;             // hills move the horizon gently (camera smoothing, ppu_full.c)
  // Frames with PPU_HILLS: the row where the road starts on level ground, and the line the
  // player's car stands on, which stays put.
  int16_t tallRow, tallAnchor;
  bool objGroundOrder;        // objGround is the object's place in the game's list (Top Gear 3000), not its line
  uint8_t soloKind;           // soloRows' rows: 0 Top Gear 3000's (scroll, colours, mode), 2 Top Gear 2's (register writes)
  bool soloInset;             // PPU_SOLO: the other view too, into insetBuffer (XRGB, PPU_INSET_W x PPU_INSET_H)
  int16_t insetX0, insetX1, insetY1;  // where it is shown over the picture (game pixels, its bottom row): race messages keep clear
  bool insetShown;            // ... drawn for the frame on show
  uint32_t* insetBuffer;
  uint32_t* wideBuffer;       // the wide picture, XRGB, (256 + 2 * wideMargin) x 224
  // The line being drawn: pixels lineLeft to lineRight - 1, into lineOut when set (else
  // pixelBuffer); hudMargin moves the HUD's sides out by that much.
  int16_t lineLeft, lineRight, hudMargin;
  // Widescreen and full view move the HUD's parts (ppu_full.c). When hudLine is set, BG1's
  // pixel at x on this line is the game's pixel hudLine[PPU_OBJX(x)] (source row << 9 |
  // column; -1: none), scrolled as that row was (hudRowH/V); HUD sprites move objHudDx.
  const int32_t* hudLine;
  uint8_t hudLayer;     // the BG layer the HUD is on (Top Gear 3000: BG3)
  uint8_t winEdge;      // wide lines take the windows from this far inside the old edges
  bool hudMsgScaled;  // full view: race messages keep their place, scaled to the screen
  bool viewLow;  // PPU_SOLO: the half's road is as tall as the full screen's (Top Gear 3000), so the view only moves down, with more sky above
  int16_t hudLeft, hudRight;  // widescreen: HUD parts centred left of hudLeft move left, from hudRight on right
  const uint16_t* hudRowH;
  const uint16_t* hudRowV;
  int16_t objHudDx[128];
  uint32_t* lineOut;
  // Sprite line buffers (kept out of the line state ppu_full.c copies).
  float objAlpha[PPU_LINE_BUF], objR[PPU_LINE_BUF], objG[PPU_LINE_BUF], objB[PPU_LINE_BUF];  // see-through object pixels
  uint8_t objPixelBuffer[PPU_LINE_BUF];
  uint8_t objPriorityBuffer[PPU_LINE_BUF];
  // While ppu_runLine draws a line (its registers and VRAM can't change meanwhile): each
  // window's state across it, worked out once (winValid: a bit per window), and per BG
  // layer the last tile row read, as its 8 pixels (the next pixels are mostly the same tile's).
  bool lineCaching;
  uint8_t winValid;
  uint8_t winState[6][PPU_LINE_BUF];
  struct { bool valid; uint16_t tile; uint8_t ySub, xHalf; uint16_t pix[8]; } tileRow[4];
  // ...and each plain BG layer's whole line, by priority (bgRowReady: a bit per layer).
  uint8_t bgRowReady;
  uint16_t bgRow[4][2][PPU_LINE_BUF];
  bool bgRowAny[4][2];  // whether that row has any pixel
  uint8_t objPriorities;  // ...and a bit per sprite priority the line has pixels of
  // ...and each screen's line (main, sub): the layer seen at each x, and its colour index.
  uint8_t fastLayer[2][PPU_LINE_BUF];
  uint16_t fastPixel[2][PPU_LINE_BUF];
};

// A row of the 1-player view (soloRows): BG1 and BG2's scroll, the road's colours (CGRAM
// $21-$24 and $31-$34) and BGMODE, as the game's raster splits set them.
#define PPU_SOLO_WRITES 32
#define PPU_SOLO_NO_WIDE (-32767)
typedef struct PpuSoloRow {
  uint16_t h[2], v[2];
  uint16_t farColour[4], nearColour[4];
  uint8_t mode;
  uint8_t hills;  // bit l: layer l's h is the hills' (the game sets it later in the frame)
  uint8_t have;   // PPU_SOLO_FAR, _NEAR, _MODE: set by a split above (else as the frame starts)
  uint8_t used;   // the row is in the view
  // Top Gear 2 (soloKind 2): the register writes the 1-player frame makes before drawing the
  // row (HDMA and raster splits), in order.
  uint8_t writes;
  uint8_t wAdr[PPU_SOLO_WRITES], wVal[PPU_SOLO_WRITES];
  uint16_t wFrom[PPU_SOLO_WRITES];  // ... the work RAM byte HDMA sends it from (0: none)
  int16_t wWide[PPU_SOLO_WRITES];   // ... a window edge's place on the wider screen, as the
                                    // game marked that byte (PPU_SOLO_NO_WIDE: none)
} PpuSoloRow;
// ... and its sprites, as the PPU's object fields would have them with its list sent to OAM.
typedef struct PpuSoloObjs {
  uint16_t oam[0x100 + PPU_EXTRA_OBJS * 2];
  uint8_t highOam[0x20 + PPU_EXTRA_OBJS / 4];
  int16_t objGround[PPU_OBJS];
  uint8_t objFlag[PPU_OBJS];
  uint16_t objIdent[PPU_OBJS];
  int16_t objAnchorX[PPU_OBJS], objAnchorY[PPU_OBJS];
  uint8_t objExtras;
  // Top Gear 2: the register writes the 1-player frame makes before its first row.
  uint8_t writes;
  uint8_t wAdr[PPU_SOLO_WRITES], wVal[PPU_SOLO_WRITES];
} PpuSoloObjs;
#define PPU_SOLO_FAR 1
#define PPU_SOLO_NEAR 2
#define PPU_SOLO_MODE 4

#define PPU_RACE_FRAME 1
#define PPU_FULL_VIEW 2
#define PPU_SIDE_BY_SIDE 4  // 2 players: the two views side by side, each full height
#define PPU_PIT_TOP 8       // the top view shows the pit stop scene (widescreen: nothing past its sides)
#define PPU_PIT_BOTTOM 16   // the same for the bottom view
#define PPU_NEW_PICTURE 32  // with interpSpans: the game's picture changed this frame
#define PPU_SOLO 64         // 2 players, only one's view: the whole screen with PPU_FULL_VIEW, else half of it, in the middle
#define PPU_SOLO_BOTTOM 128 // ... the bottom one's (else the top one's)
#define PPU_HILLS 128       // without PPU_SOLO: a 1-player race frame of Top Gear 2 / 3000 with smoothed hills (tallRow)

#define PPU_INSET_W 256     // soloInset: the other view as the game draws it
#define PPU_INSET_H 104

#define PPU_NO_GROUND (-32768)
#define PPU_NO_DEPTH (-32767)  // a line's scroll entry off the road
#define PPU_NOT_ENTRY (-32768) // not the start of a scroll entry
#define PPU_OBJ_GHOST 1
#define PPU_OBJ_BLANK 4  // an entry the game parks past the right edge to fill a line's sprite limit
#define PPU_OBJ_LEFT 2   // the entry's object is left of centre: x past 255 wraps to the left
#define PPU_OBJ_FLAT 8     // the entry's object lies flat on the road (smoothed hills stretch it with the road)
#define PPU_OBJ_LIFTED 16  // the entry's object floats above the next object in the list, its shadow
#define PPU_GHOST_ALPHA 0.45f

enum { ppu_pixelOutputFormatXBGR = 0, ppu_pixelOutputFormatBGRX = 1 };

Ppu* ppu_init(Snes* snes);
void ppu_free(Ppu* ppu);
void ppu_reset(Ppu* ppu);
void ppu_handleState(Ppu* ppu, StateHandler* sh);
bool ppu_checkOverscan(Ppu* ppu);
void ppu_handleVblank(Ppu* ppu);
void ppu_handleFrameStart(Ppu* ppu);
void ppu_runLine(Ppu* ppu, int line);
// Top Gear port: whether the full-screen view's lines are drawn on two cores (ppu_full.c).
extern bool ppu_parallel;
uint8_t ppu_read(Ppu* ppu, uint8_t adr);
void ppu_write(Ppu* ppu, uint8_t adr, uint8_t val);
void ppu_putPixels(Ppu* ppu, uint8_t* pixels);
void ppu_setPixelOutputFormat(Ppu* ppu, int pixelOutputFormat);

void ppu_tagObj(Ppu* ppu, uint8_t bank, uint16_t adr);
void ppu_fullCapture(Ppu* ppu, int line);
void ppu_fullCompose(Ppu* ppu);
void ppu_fullDump(Ppu* ppu, FILE* out);  // debugging: each line of the last race frame
void ppu_tagLine(Ppu* ppu, uint8_t bank, uint16_t adr);
// High frame rate: redraws the last race frame as it would look t (0-1) of a frame after
// the one before it. False when there are not two race frames to go between.
bool ppu_interpCompose(Ppu* ppu, float t);
// hudLine's pixels: column, row << 9, and whether a window hides it on each screen.
enum { PPU_HUD_MAIN_HIDDEN = 1 << 20, PPU_HUD_SUB_HIDDEN = 1 << 21 };
int32_t ppu_hudWindows(Ppu* ppu, int x);
int ppu_fullMapRow(Ppu* ppu, int row);
int ppu_fullViewOff(Ppu* ppu);
int ppu_objSize(Ppu* ppu, int i);
// Top Gear port: the OAM entries in use, the extra ones included.
static inline int ppu_objCount(const Ppu* ppu) { return 128 + ppu->objExtras; }
bool ppu_bgOpaque(Ppu* ppu, int layer, int x, int line);
int ppu_bgPixel(Ppu* ppu, int layer, int x, int line);

#endif
