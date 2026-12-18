
// Top Gear port enhancements (not part of LakeSnes): race frames redrawn wider than the
// SNES screen (widescreen), or with the 1-player view over the whole screen instead of the
// top half, the computer's view below it hidden.
//
// The game draws the frame as usual. While it does, the PPU's state for each line is kept,
// and at the start of vblank the screen is drawn again from those lines.
//
// Widescreen: each line is drawn wider, from left - margin to 256 + margin. The road and
// scenery are scrolled backgrounds and carry on past the old edges; the game's sprite
// builder keeps objects up to the new edges (sprites.c). The HUD's left and right parts
// move out to the new edges. Other screens are drawn in the middle with black borders.
//
// Full-screen view, from the top view's lines (1-108):
// - The road is stretched from 76 lines to 152 below a fixed line, as if seen from a
//   higher camera. Each output line gets the road row and curve offset between the two
//   lines it falls between, so the road gets new detail rather than doubled lines.
// - The sky and scenery above the horizon keep their size and move down with it; above
//   the original top of the view, the sky's colour carries on.
// - The HUD's top rows stay at the top and the rest moves to the bottom of the screen.
// - Sprites move down with the ground line their object stands on (the game's sprite
//   builder records it), so they keep their size and stay on the road.
//
// Camera smoothing (ppu->camSmooth; from Top Gear PC 2.3.0): on hills the game moves the
// horizon up and down in steps of a few rows. With it, the horizon goes on the screen part way
// between its level place and where the game puts it (CAM_KEEP), and eases there over a few
// frames (CAM_EASE). The player's car stays put: the road between it and the horizon is drawn a
// little shorter or taller to fit, and the sky and scenery move with the horizon. Top Gear: in
// the full view. Top Gear 2 and 3000: in 1-player races (PPU_HILLS, composeHills).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

#include "ppu.h"
#include "snes.h"

#ifndef _WIN32
#include <pthread.h>
#define PPU_HELPER 1
#endif

#define SCREEN_LINES 224
#define VIEW_LINES 108   // lines 1-108 (pixel rows 0-107) are the top view
#define VIEW_TOP 4       // its first row; the rows above are a black border
#define VIEW_STEP 112    // the bottom view is this many rows lower
// viewLow with PPU_SOLO: after the screen's rows, the 1-player view's rows above the half
// (soloRows), by screen row: row SCREEN_LINES + y is screen row y.
#define SOLO_ROWS (VIEW_STEP + VIEW_TOP)
#define SOLO2_ROWS (SOLO_ROWS + VIEW_TOP)  // Top Gear 2's 1-player view: the half's rows 4-107 are its rows 120-223
#define LINE_ROWS (SCREEN_LINES + SOLO2_ROWS)
#define ROAD_ROW 31      // the road below this row is drawn f->scale times taller, ending at
                         // the bottom of the screen: 1.3 keeps the horizon low and the road
                         // flat as in the original; 2 (tall road) fills the screen with road
#define HILL_ROWS 24     // the gap above the view closes as the horizon climbs this far
#define SKY_ROWS 40      // the most rows of scenery carried on above the view
#define CAM_KEEP 0.5f    // camera smoothing: how much of the horizon's climb and fall is kept ...
#define CAM_EASE 0.15f   // ... and how much of the way there it moves each frame
#define SKY_ART 773       // Top Gear's road layer shows this row of its art as the sky, on every course
#define TALL_CAM_JUMP 40  // smoothed hills: a sky edge this far from the last isn't followed ...
#define TALL_CAM_GAP 16   // ... the sky is moved down at most this far ...
#define TALL_CAM_LEVEL 0.01f  // ... and the edge's level-ground place follows its average this fast
#define TALL_SKY_FIRST 8  // the sky edge is looked for from this row down
#define HUD_SPLIT 47     // full view: parts of the HUD centred below this row ...
#define HUD_MOVE 116     // ... move down this far, and so do the race messages
#define HUD_LEFT ppu->hudLeft    // widescreen: parts of the HUD centred left of this move left ...
#define HUD_RIGHT ppu->hudRight  // ... and from this one on, right (64 and 160; Top Gear 3000 100, 152)
#define HUD_GAP 6        // HUD pixels this close together are one part (a word, the map)
#define HUD_NEAR 8       // a part this close over or under a side part, within its width, goes with it
#define HUD_PARTS 4096

typedef struct PpuFullView {
  bool got[SCREEN_LINES];
  int horizon;     // the first row of road, this frame
  int outHorizon;  // where it is on the screen
  int off;         // the view's first row: 0 for the top view, VIEW_STEP for the bottom one
  float scale;     // how much taller the road is drawn
  float outRoad;   // where ROAD_ROW is on the screen
  int skyRows;     // how many rows of scenery carry on above the top of the view
  bool skyFill;    // above those, the view's plain sky, which is part of its scenery
  bool haveSkyColour[2];
  bool haveGap[2];  // Top Gear 2: hillGap is this race's
  uint16_t skyColour[2];
  // Each view's top row from the last frame that had sky there, for when a hill brings
  // the road up to the top of the view (the full view shows more above it).
  uint8_t* skyState[2];
  int skyBg3Row[2];
  bool skySeen[2];  // camera smoothing: there has been sky in this race to keep
  int blackTop[2];  // the view's top rows where the scenery shows only in black (composeLine)
  bool keptSky[2];  // the view's top isn't sky, so what is above it is the kept one
  float hillGap[2];  // how open the gap above each view is (0-1), last frame
  bool skyGround[2];  // Top Gear: the view shows the sky, and what was kept as the sky is ground
  float horAt[2][2];  // Top Gear: where the horizon went on the screen, this frame and the last
  bool haveHorAt[2];
  // Camera smoothing: where each view's horizon (and the smoothed hills') is on the screen, now
  // and a frame ago.
  float cam[2][2], tallCam[2];
  bool haveCam[2], haveTallCam;
  int tallCamH;      // the sky edge the smoothed hills last followed ...
  float tallCamS;    // ... how much taller the near road was drawn ...
  float tallCamLevel;  // ... and where the edge goes on average
  int tallEdge[2], tallRoad[2];  // the sky edge and the first road row, in this race frame and the last
  int camIdle;       // frames since the last race frame
  bool interpolating;
  float between;     // interpolating: how far from the last frame to this one
  // Smoothed hills: this frame's horizon (the first road row), where it goes on the screen, the
  // rows of road drawn taller or shorter (from the car up) and by how much.
  bool tall;
  int tallH, tallOutH;
  float tallA, tallD0, tallS;
  // The HUD's parts, moved: for each screen pixel, the game's pixel (ppu.h hudLine), each
  // row's BG1 scroll, and how far each HUD sprite moves (by view).
  int32_t hudSrc[SCREEN_LINES * PPU_LINE_BUF];
  uint16_t hudH[SCREEN_LINES], hudV[SCREEN_LINES];
  int16_t objDx[2][128], objDy[2][128];
  uint8_t* lines;  // LINE_ROWS copies of the line state
  bool solo;       // lines has the 1-player view's rows above the half (fillSolo)
  int soloShift;   // ... Top Gear 2's: where a row of the half is in the 1-player view (less the half's top)
  bool soloCur, soloPrev, soloLive[2];  // ... cur, prev and liveLines have them
  uint8_t* live;
  // VRAM as the top view was drawn: the bottom view's car art goes into the same place
  // afterwards. Swapped in while the top view is redrawn (vramLive keeps the rest).
  uint16_t vramTop[0x8000];
  uint16_t vramLive[0x8000];
  bool haveVramTop, vramIsTop;
  // High frame rate: the line states of the last two race frames, and the in-between ones.
  uint8_t* cur;
  uint8_t* prev;
  uint8_t* blend;
  bool haveCur, havePrev;
  uint8_t curFlags;  // how the last race frame was composed
  int curMargin;
  int phase, span;  // interpSpans: frames since the picture changed, and how long the last one lasted
  // interpSpans: VRAM (the top view's and the end of the frame's) as the last two pictures
  // were last shown, [0] this one and [1] the one before. The game rewrites part of its art
  // for each picture.
  uint16_t* picVram[3][2];  // [2]: room to keep this frame's while one before is drawn
  bool havePicVram[2];
  // interpSpans: the line states of the last two frames, and the rows whose backgrounds the
  // game moves every frame (the scenery as the road bends), not with each picture.
  uint8_t* liveLines[2];
  bool haveLive[2];
  uint8_t liveFlags[2];
  bool paced[LINE_ROWS];
  // The last picture showed two views: their objects are moved as in the other games (each
  // view's rows also have some of the other's sprites, with the same identities), and the
  // picture before isn't drawn with its own VRAM.
  bool twoViews;
} PpuFullView;

// The part of the PPU that decides how a line looks, apart from VRAM.
static size_t stateStart(void) { return offsetof(Ppu, cgram); }
static size_t stateSize(void) { return offsetof(Ppu, hCount) - offsetof(Ppu, cgram); }

// The frame's parity stays: a state kept from an earlier frame (the sky's) would otherwise
// send the lines after it to the other half of the picture buffer.
static void loadState(Ppu* ppu, const uint8_t* src) {
  bool even = ppu->evenFrame;
  memcpy((uint8_t*) ppu + stateStart(), src, stateSize());
  ppu->evenFrame = even;
}

static const uint8_t* lineState(PpuFullView* f, int row) {
  if(row < 0) row = 0;
  if(row >= SCREEN_LINES) row = SCREEN_LINES - 1;
  return f->lines + (size_t) row * stateSize();
}

// Another line's sprites, onto a line that keeps its own layers and colours.
static void copySprites(Ppu* to, const Ppu* from) {
  memcpy(to->oam, from->oam, sizeof(to->oam));
  memcpy(to->highOam, from->highOam, sizeof(to->highOam));
  memcpy(to->objGround, from->objGround, sizeof(to->objGround));
  memcpy(to->objFlag, from->objFlag, sizeof(to->objFlag));
  memcpy(to->objIdent, from->objIdent, sizeof(to->objIdent));
  to->objSize = from->objSize;
  to->objTileAdr1 = from->objTileAdr1;
  to->objTileAdr2 = from->objTileAdr2;
}

static const Ppu* asPpu(const uint8_t* state) { return (const Ppu*) (state - stateStart()); }

void ppu_fullCapture(Ppu* ppu, int line) {
  int row = line - 1;
  if(row < 0 || row >= SCREEN_LINES) return;
  PpuFullView* f = ppu->full;
  if(f == NULL) {
    f = calloc(1, sizeof(PpuFullView));
    if(f == NULL) return;
    f->lines = malloc(LINE_ROWS * stateSize());
    f->live = malloc(stateSize());
    if(f->lines == NULL || f->live == NULL) {
      free(f->lines);
      free(f->live);
      free(f);
      return;
    }
    ppu->full = f;
  }
  memcpy(f->lines + (size_t) row * stateSize(), (uint8_t*) ppu + stateStart(), stateSize());
  f->got[row] = true;
  if(row == VIEW_LINES - 1) {
    memcpy(f->vramTop, ppu->vram, sizeof(f->vramTop));
    f->haveVramTop = true;
  }
}

static int bg3Row(PpuFullView* f, int row) {
  return (asPpu(lineState(f, row))->bgLayer[2].vScroll + row + 1) & 0x3ff;
}

static int wrap10(int d) { return ((d + 512) & 0x3ff) - 512; }

// Top Gear 2 and 3000's smoothed hills (composeHills): where row src goes on the screen, and the
// other way round.
// The player's car's line (f->tallA) stays where it is; the road below it goes off the
// bottom of the screen.
static float tallMap(PpuFullView* f, float src) {
  float a = f->tallA;
  if(src < f->tallH) return src + (f->tallOutH - f->tallH);
  float d = a - src;
  return a - (d <= f->tallD0 ? d * f->tallS : f->tallD0 * f->tallS + (d - f->tallD0));
}

static float tallUnmap(PpuFullView* f, int y) {
  float a = f->tallA;
  if(y < f->tallOutH) return (float) (y - (f->tallOutH - f->tallH));
  float e = a - y;
  return a - (e <= f->tallD0 * f->tallS ? e / f->tallS : f->tallD0 + (e - f->tallD0 * f->tallS));
}

// Where a row of the top view goes on the screen.
static float mapRow(PpuFullView* f, float row) {
  if(f->soloShift) return row + f->soloShift;
  if(f->tall) return tallMap(f, row);
  if(row >= f->horizon) return f->outRoad + (row - ROAD_ROW) * f->scale;
  return row + (f->outHorizon - f->horizon);
}

// Where a row of the screen as the game drew it goes (in the view being composed).
int ppu_fullMapRow(Ppu* ppu, int row) {
  if(ppu->viewLow) return row - ppu->full->off + VIEW_STEP;
  return (int) floorf(mapRow(ppu->full, (float) (row - ppu->full->off)) + 0.5f);
}

int ppu_fullViewOff(Ppu* ppu) { return ppu->full ? ppu->full->off : 0; }

// The HUD's parts. BG1 pixels close together (HUD_GAP) are one part, and so is a HUD
// sprite with what it touches, so a word, the map with its dots, or the pit-stop car stays
// whole. Widescreen moves each part out to the side its middle is on; the full view moves
// the parts centred low in the view (and the race messages in the middle) to the bottom
// of the screen, and the map to just above the gear.
typedef struct HudBox { int16_t x0, x1, y0, y1; } HudBox;

static int hudRoot(int* p, int i) {
  while(p[i] != i) i = p[i] = p[p[i]];
  return i;
}

static void hudJoin(int* p, int a, int b) {
  a = hudRoot(p, a);
  b = hudRoot(p, b);
  if(a != b) p[a] = b;
}

// Joins a sprite to a part (or two sprites), unless that would put two parts with HUD art
// into one: a sprite between two of them (a car bumping into the speedometer's corner, say)
// must not tie the speedometer to the player's car in the middle, or it would stay there.
static void hudJoinApart(int* p, bool* bg, int a, int b) {
  a = hudRoot(p, a);
  b = hudRoot(p, b);
  if(a == b || (bg[a] && bg[b])) return;
  p[a] = b;
  bg[b] = bg[b] || bg[a];
}

static bool boxesNear(const HudBox* a, const HudBox* b, int gx, int gy) {
  return a->x0 <= b->x1 + gx && b->x0 <= a->x1 + gx && a->y0 <= b->y1 + gy && b->y0 <= a->y1 + gy;
}

// A sprite's 9-bit x from 256 up is either off the left edge or, on a wide line, on the
// right. The race's objects say which (PPU_OBJ_LEFT); for others (the car in the pits),
// a sprite goes on the side nearer the sprites next to it in OAM, else on the left as on
// the SNES. Marks the left ones in the line states of rows first..last (ppu: the loaded
// middle row).
static void leftOrRight(Ppu* ppu, PpuFullView* f, int first, int last) {
  for(int i = 0; i < 128; i++) {
    if(ppu->objGround[i] != PPU_NO_GROUND || (ppu->objFlag[i] & PPU_OBJ_LEFT)) continue;
    if(!((ppu->highOam[i >> 2] >> ((i & 3) * 2)) & 1)) continue;
    int low = ppu->oam[i * 2] & 0xff, oy = ppu->oam[i * 2] >> 8;
    bool left = true;
    for(int d = 1; d <= 2; d++) {
      int k = -1;
      for(int s = -1; s <= 1 && k < 0; s += 2) {
        int j = i + s * d;
        if(j < 0 || j >= 128 || ((ppu->highOam[j >> 2] >> ((j & 3) * 2)) & 1)) continue;
        int jy = ppu->oam[j * 2] >> 8;
        if(jy >= 224 || (jy - oy > 64 || oy - jy > 64)) continue;
        k = j;
      }
      if(k < 0) continue;
      int nx = ppu->oam[k * 2] & 0xff;
      left = abs((low - 256) - nx) <= abs((low + 256) - nx);
      break;
    }
    if(!left) continue;
    ppu->objFlag[i] |= PPU_OBJ_LEFT;
    for(int r = first; r <= last; r++) ((Ppu*) (f->lines + (size_t) r * stateSize() - stateStart()))->objFlag[i] |= PPU_OBJ_LEFT;
  }
}

// Lays out the HUD of the rows first..last (one view): fills f->hudSrc for the screen rows
// they go to, f->hudH/V for them, and the view's sprite moves. m: how far the sides move
// out; full: the full view (the rows go to the whole screen).
static void layoutHud(Ppu* ppu, PpuFullView* f, int first, int last, int m, bool full, int view) {
  static HudBox box[HUD_PARTS + 128];
  static int parent[HUD_PARTS + 128];
  static bool bgSet[HUD_PARTS + 128];
  static int rowStart[SCREEN_LINES + 1];
  static uint8_t opaque[SCREEN_LINES][256];
  static int32_t hidden[SCREEN_LINES][256];  // by a window (ppu_hudWindows)
  static int16_t dx[HUD_PARTS + 128], dy[HUD_PARTS + 128];
  int n = 0, rows = last - first + 1;
  int outFirst = full ? 0 : first, outLast = full ? SCREEN_LINES - 1 : last;
  for(int y = outFirst; y <= outLast; y++) {
    int32_t* out = f->hudSrc + (size_t) y * PPU_LINE_BUF;
    for(int x = 0; x < PPU_LINE_BUF; x++) out[x] = -1;
  }
  for(int k = 0; k < rows; k++) {
    int r = first + k;
    rowStart[k] = n;
    loadState(ppu, lineState(f, r));
    int hl = ppu->hudLayer;
    f->hudH[r] = ppu->bgLayer[hl].hScroll;
    f->hudV[r] = ppu->bgLayer[hl].vScroll;
    bool on = ppu->layer[hl].mainScreenEnabled || ppu->layer[hl].subScreenEnabled, all = on;
    for(int x = 0; x < 256; x++) {
      opaque[k][x] = on && ppu_bgOpaque(ppu, hl, x, r + 1);
      if(opaque[k][x]) hidden[k][x] = ppu_hudWindows(ppu, x);
      all = all && opaque[k][x];
    }
    if(all && m != 0 && !full) {
      // Solid all the way across (a border): carried on to the edges.
      int32_t* out = f->hudSrc + (size_t) r * PPU_LINE_BUF;
      for(int x = -m; x < 256 + m; x++) out[PPU_OBJX(x)] = r << 9 | (x < 0 ? 0 : x > 255 ? 255 : x) | ppu_hudWindows(ppu, x);
      memset(opaque[k], 0, 256);
      continue;
    }
    if(full && ppu->viewLow) {
      // The frame around the view isn't part of the HUD: its sides go, and its solid rows
      // are drawn black (composeLowLine).
      if(all) memset(opaque[k], 0, 256);
    }
    if(full && (ppu->viewLow || ppu->hudStay || HUD_LEFT > 64)) opaque[k][0] = opaque[k][255] = 0;  // Top Gear 2 and 3000 have its sides too
    for(int x = 0; x < 256;) {
      if(!opaque[k][x]) { x++; continue; }
      int x0 = x, x1 = x;
      while(x < 256 && (opaque[k][x] || x - x1 <= HUD_GAP)) {
        if(opaque[k][x]) x1 = x;
        x++;
      }
      if(n == HUD_PARTS) break;
      box[n] = (HudBox) {(int16_t) x0, (int16_t) x1, (int16_t) r, (int16_t) r};
      parent[n] = n;
      for(int j = k >= 2 ? rowStart[k - 2] : 0; j < rowStart[k]; j++) if(boxesNear(&box[j], &box[n], HUD_GAP, 2)) hudJoin(parent, j, n);
      n++;
    }
  }
  rowStart[rows] = n;
  for(int i = 0; i < n; i++) bgSet[i] = true;
  // HUD sprites, as the view's middle row has them.
  loadState(ppu, lineState(f, (first + last) / 2));
  if(m != 0) leftOrRight(ppu, f, first, last);
  // A big picture made of sprites (the car in the pits) is kept apart from the HUD it
  // passes over, or the map and speedometer would move with it and it with them.
  int sprite[128];
  static HudBox sbox[128];
  int sp[128];
  bool sOn[128];
  for(int i = 0; i < 128; i++) {
    sp[i] = i;
    sOn[i] = false;
    if(ppu->objGround[i] != PPU_NO_GROUND) continue;
    int size = ppu_objSize(ppu, i);
    int oy = ppu->oam[i * 2] >> 8;
    if(oy >= 224) oy -= 256;
    int x = ppu->oam[i * 2] & 0xff;
    if((ppu->highOam[i >> 2] >> ((i & 3) * 2)) & 1) x -= 256;
    sbox[i] = (HudBox) {(int16_t) x, (int16_t) (x + size - 1), (int16_t) (oy - 1), (int16_t) (oy + size - 2)};
    if(sbox[i].y1 < first || sbox[i].y0 > last || sbox[i].x1 < -64 || sbox[i].x0 > 255) continue;
    sOn[i] = true;
    for(int j = 0; j < i; j++) if(sOn[j] && boxesNear(&sbox[j], &sbox[i], 1, 1)) hudJoin(sp, j, i);
  }
  bool bigSprite[128];
  {
    HudBox ext[128];
    bool got[128] = {false};
    for(int i = 0; i < 128; i++) {
      if(!sOn[i]) continue;
      int r = hudRoot(sp, i);
      if(!got[r]) { ext[r] = sbox[i]; got[r] = true; continue; }
      if(sbox[i].x0 < ext[r].x0) ext[r].x0 = sbox[i].x0;
      if(sbox[i].x1 > ext[r].x1) ext[r].x1 = sbox[i].x1;
      if(sbox[i].y0 < ext[r].y0) ext[r].y0 = sbox[i].y0;
      if(sbox[i].y1 > ext[r].y1) ext[r].y1 = sbox[i].y1;
    }
    for(int i = 0; i < 128; i++) {
      bigSprite[i] = false;
      if(!sOn[i]) continue;
      const HudBox* e = &ext[hudRoot(sp, i)];
      bigSprite[i] = e->x1 - e->x0 >= 32 && e->y1 - e->y0 >= 32;
    }
  }
  for(int i = 0; i < 128; i++) {
    sprite[i] = -1;
    if(ppu->objGround[i] != PPU_NO_GROUND) continue;
    int size = ppu_objSize(ppu, i);
    int oy = ppu->oam[i * 2] >> 8;
    if(oy >= 224) oy -= 256;
    int x = ppu->oam[i * 2] & 0xff;
    if((ppu->highOam[i >> 2] >> ((i & 3) * 2)) & 1) x -= 256;
    HudBox b = {(int16_t) x, (int16_t) (x + size - 1), (int16_t) (oy - 1), (int16_t) (oy + size - 2)};
    if(b.y1 < first || b.y0 > last || b.x1 < 0 || b.x0 > 255) continue;
    int id = n + i;
    box[id] = b;
    parent[id] = id;
    bgSet[id] = false;
    sprite[i] = id;
    if(!bigSprite[i]) for(int j = 0; j < n; j++) if(boxesNear(&box[j], &b, 1, 1)) hudJoinApart(parent, bgSet, j, id);
    for(int j = 0; j < i; j++) if(sprite[j] >= 0 && bigSprite[j] == bigSprite[i] && boxesNear(&box[sprite[j]], &b, 1, 1)) hudJoinApart(parent, bgSet, sprite[j], id);
  }
  // Each part's extent, at its root.
  static HudBox part[HUD_PARTS + 128];
  static bool isRoot[HUD_PARTS + 128], hasBg[HUD_PARTS + 128];
  static HudBox bgPart[HUD_PARTS + 128];  // the extent of its HUD art alone
  int total = n + 128;
  for(int i = 0; i < total; i++) isRoot[i] = hasBg[i] = false;
  for(int i = 0; i < total; i++) {
    if(i >= n && sprite[i - n] < 0) continue;
    int p = hudRoot(parent, i);
    if(i < n) {
      if(!hasBg[p]) bgPart[p] = box[i];
      else {
        if(box[i].x0 < bgPart[p].x0) bgPart[p].x0 = box[i].x0;
        if(box[i].x1 > bgPart[p].x1) bgPart[p].x1 = box[i].x1;
      }
      hasBg[p] = true;
    }
    if(!isRoot[p]) { part[p] = box[i]; isRoot[p] = true; continue; }
    HudBox* q = &part[p];
    if(box[i].x0 < q->x0) q->x0 = box[i].x0;
    if(box[i].x1 > q->x1) q->x1 = box[i].x1;
    if(box[i].y0 < q->y0) q->y0 = box[i].y0;
    if(box[i].y1 > q->y1) q->y1 = box[i].y1;
  }
  int map = -1, lowLeft = SCREEN_LINES;
  for(int p = 0; p < total; p++) {
    if(!isRoot[p]) continue;
    const HudBox* q = &part[p];
    // Which side a part goes to is decided by its HUD art, not by sprites beside it.
    int cx = hasBg[p] ? (bgPart[p].x0 + bgPart[p].x1) / 2 : (q->x0 + q->x1) / 2;
    int cy = (q->y0 + q->y1) / 2 - f->off, h = q->y1 - q->y0 + 1;
    dx[p] = (int16_t) (cx < HUD_LEFT ? -m : cx >= HUD_RIGHT ? m : 0);
    dy[p] = 0;
    if(full && ppu->viewLow) {
      // Where the original has them with 1 player; the car's shadow goes with the car.
      if(!hasBg[p]) dx[p] = 0;
      if(cy >= HUD_SPLIT + 12) dy[p] = VIEW_STEP;
      continue;
    }
    // Sprites with no HUD art under them (race messages, the car in the pits) stay in the
    // middle; big ones are a picture and don't move at all.
    if(!hasBg[p]) {
      dx[p] = 0;
      if(q->x1 - q->x0 >= 40 || h >= 40) continue;
    }
    if(f->tall) {
      // Smoothed hills: the HUD stays, but Top Gear 2's car (in the HUD layer) moves with the
      // road row under it.
      if(ppu->hudStay && hasBg[p] && cx >= HUD_LEFT && cx < HUD_RIGHT && q->x1 - q->x0 >= 32 && h >= 16 && h <= 60) {
        int bottom = q->y1;
        dy[p] = (int16_t) ((int) floorf(tallMap(f, (float) bottom) + 0.5f) - bottom);
      }
      continue;
    }
    if(!full || h > 60) continue;  // a picture (the pits), not part of the HUD
    if(q->x1 - q->x0 >= 200 && h <= 8) { dy[p] = 2 * SCREEN_LINES; continue; }  // the view's border: not shown
    if(ppu->hudStay) {
      // Top Gear 2 draws the player's car in the HUD layer, in the middle: it moves down
      // with the road row under it; the rest of the HUD stays where it is.
      if(hasBg[p] && cx >= HUD_LEFT && cx < HUD_RIGHT && q->x1 - q->x0 >= 32 && h >= 16) {
        int bottom = q->y1 - f->off;
        dy[p] = (int16_t) ((int) floorf(mapRow(f, (float) bottom) + 0.5f) - bottom);
      } else if(ppu->insetShown && q->x0 + dx[p] <= ppu->insetX1 && q->x1 + dx[p] >= ppu->insetX0 &&
                q->y0 - f->off <= ppu->insetY1 && cx >= HUD_LEFT && cx < 192) {
        dy[p] = (int16_t) (ppu->insetY1 + 4 - (q->y0 - f->off));  // a message, behind the other view's window
      }
      continue;
    }
    // Race messages (the middle): Top Gear keeps them over the same part of the road as
    // in the half-height view, above the car; the others move them down.
    if(cx >= HUD_LEFT && cx < HUD_RIGHT)
      dy[p] = ppu->hudMsgScaled ? (int16_t) ((int) floorf(mapRow(f, (float) cy) + 0.5f) - cy) : HUD_MOVE;
    else if(cy >= HUD_SPLIT) dy[p] = HUD_MOVE;
    if(cx < HUD_LEFT && dy[p] == 0 && h >= 16 && (map < 0 || h > part[map].y1 - part[map].y0 + 1)) map = p;
    if(cx < HUD_LEFT && dy[p] == HUD_MOVE && q->y0 - f->off < lowLeft) lowLeft = q->y0 - f->off;
  }
  if(full && HUD_LEFT > 64) {
    // Top Gear 3000's course map changes colour where the car has been: the HUD layer has a gap
    // there, and the map's lower part went down with the HUD's bottom. A part under another,
    // within its width and close (or overlapping it), goes
    // with it.
    for(int p = 0; p < total; p++) {
      if(!isRoot[p] || !hasBg[p]) continue;
      for(int o = 0; o < total; o++) {
        if(o == p || !isRoot[o] || !hasBg[o] || (dx[o] == dx[p] && dy[o] == dy[p])) continue;
        if(bgPart[p].x0 < bgPart[o].x0 - 2 || bgPart[p].x1 > bgPart[o].x1 + 2) continue;
        if(part[p].y0 <= part[o].y0 || part[p].y1 <= part[o].y1 || part[p].y0 > part[o].y1 + 24) continue;
        dx[p] = dx[o];
        dy[p] = dy[o];
        break;
      }
    }
  }
  if(map >= 0 && lowLeft < SCREEN_LINES && !ppu->hudMapTop) dy[map] = (int16_t) (lowLeft + HUD_MOVE - 6 - (part[map].y1 - f->off));
  if(m != 0 && HUD_LEFT > 64) {
    // Top Gear 3000's middle starts inside its longest message ("L+R TO QUIT"): a word that
    // close to one in the middle, on the same rows, stays with it.
    for(int p = 0; p < total; p++) {
      if(!isRoot[p] || !hasBg[p] || dx[p] == 0) continue;
      for(int o = 0; o < total; o++) {
        if(!isRoot[o] || !hasBg[o] || dx[o] != 0 || part[o].y0 != part[p].y0 || part[o].y1 != part[p].y1) continue;
        if(bgPart[p].x0 > bgPart[o].x1 + 12 || bgPart[o].x0 > bgPart[p].x1 + 12) continue;
        dx[p] = 0;
        dy[p] = dy[o];
        break;
      }
    }
  }
  if(m != 0) {
    // A part that lies just over or under one that went to a side, within its width, goes with
    // it: Top Gear 2's speed and "MPH" join the speedometer only through the nitro bar, and
    // with no nitro left they stayed in the middle. (From Top Gear PC 2.3.0.)
    for(int p = 0; p < total; p++) {
      if(!isRoot[p] || !hasBg[p] || dx[p] != 0) continue;
      for(int o = 0; o < total; o++) {
        if(!isRoot[o] || !hasBg[o] || dx[o] == 0) continue;
        if(bgPart[p].x0 < bgPart[o].x0 || bgPart[p].x1 > bgPart[o].x1) continue;
        if(part[p].y0 > part[o].y1 + HUD_NEAR || part[o].y0 > part[p].y1 + HUD_NEAR) continue;
        dx[p] = dx[o];
        dy[p] = dy[o];
        break;
      }
    }
  }
  if(full && ppu->hudSpeedBottom) {
    // The speedometer and timer (the right's top parts) go to the bottom right; the
    // position and fuel gauge move up to make room for them.
    int t0 = SCREEN_LINES, t1 = -1, b1 = -1;
    for(int p = 0; p < total; p++) {
      if(!isRoot[p] || dx[p] <= 0 && (part[p].x0 + part[p].x1) / 2 < HUD_RIGHT) continue;
      if(part[p].y1 - part[p].y0 + 1 > 60 || dy[p] > SCREEN_LINES) continue;
      int y0 = part[p].y0 - f->off, y1 = part[p].y1 - f->off;
      if(dy[p] == 0) { if(y0 < t0) t0 = y0; if(y1 > t1) t1 = y1; }
      else if(y1 + dy[p] > b1) b1 = y1 + dy[p];
    }
    if(t1 >= 0 && b1 >= 0) {
      int h = t1 - t0 + 1;
      for(int p = 0; p < total; p++) {
        if(!isRoot[p] || dx[p] <= 0 && (part[p].x0 + part[p].x1) / 2 < HUD_RIGHT) continue;
        if(part[p].y1 - part[p].y0 + 1 > 60 || dy[p] > SCREEN_LINES) continue;
        if(dy[p] == 0) dy[p] = (int16_t) (b1 - t1);
        else dy[p] = (int16_t) (dy[p] - h - 2);
      }
    }
  }
  // The pixels to their new places.
  for(int k = 0; k < rows; k++) {
    int r = first + k;
    for(int j = rowStart[k]; j < rowStart[k + 1]; j++) {
      int p = hudRoot(parent, j);
      int y = (full ? r - f->off : r) + dy[p];
      if(y < 0 || y >= SCREEN_LINES) continue;
      int32_t* out = f->hudSrc + (size_t) y * PPU_LINE_BUF;
      for(int x = box[j].x0; x <= box[j].x1; x++) {
        int ox = x + dx[p];
        if(opaque[k][x] && ox >= -PPU_WIDE_MAX && ox < 256 + PPU_WIDE_MAX) out[PPU_OBJX(ox)] = r << 9 | x | hidden[k][x];
      }
    }
  }
  for(int i = 0; i < 128; i++) {
    int p = sprite[i] >= 0 ? hudRoot(parent, sprite[i]) : -1;
    f->objDx[view][i] = p >= 0 ? dx[p] : 0;
    f->objDy[view][i] = p >= 0 ? dy[p] : 0;
  }
}

// The HUD for screen row y, of view 0 (top) or 1.
static void setHudLine(Ppu* ppu, PpuFullView* f, int y, int view) {
  ppu->hudLine = f->hudSrc + (size_t) y * PPU_LINE_BUF;
  ppu->hudRowH = f->hudH;
  ppu->hudRowV = f->hudV;
  memcpy(ppu->objHudDx, f->objDx[view], sizeof(ppu->objHudDx));
}

// Top Gear 3000's sky: rows 192 to 255 of the road layers' picture (the first is empty).
#define LOW_SKY 192
static int lowRow(PpuFullView* f, int row) {
  return (asPpu(lineState(f, row))->bgLayer[0].vScroll + row + 1) & 0x3ff;
}
static bool lowSky(PpuFullView* f, int row) { return lowRow(f, row) >= LOW_SKY && lowRow(f, row) < 256; }

// viewLow: the view at the bottom of the screen at its own size, with its sky carried on
// above it: what the game itself draws with 1 player.
static void composeLowLine(Ppu* ppu, PpuFullView* f, int y) {
  int o = f->off, view = o != 0;
  if(y < VIEW_TOP || y >= SCREEN_LINES - VIEW_TOP) {  // the frame's top and bottom
    if(ppu->lineOut) memset(ppu->lineOut, 0, (size_t) (ppu->lineRight - ppu->lineLeft) * 4);
    else memset(ppu->pixelBuffer + (size_t) (y + (ppu->evenFrame ? 0 : 239)) * 2048, 0, 2048);
    return;
  }
  bool above = y >= VIEW_TOP && y < VIEW_STEP + VIEW_TOP;
  int row = o + (above ? VIEW_TOP : y - VIEW_STEP);
  loadState(ppu, lineState(f, row));
  if(above && f->solo) {
    // The 1-player view's row, as that view has it.
    loadState(ppu, f->lines + (size_t) (SCREEN_LINES + y) * stateSize());
  } else if(above) {
    int src = lowRow(f, row);
    if(!lowSky(f, row) && f->skyState[view]) {
      // A hill up to the top of the view: the sky as it last was, with this frame's sprites.
      const Ppu* cur = asPpu(lineState(f, row));
      loadState(ppu, f->skyState[view]);
      copySprites(ppu, cur);
      src = f->skyBg3Row[view];
    }
    src -= VIEW_STEP + VIEW_TOP - y;
    if(src < LOW_SKY) src = LOW_SKY;
    ppu->bgLayer[0].vScroll = ppu->bgLayer[1].vScroll = (uint16_t) ((src - (y + 1)) & 0x3ff);
  } else {
    for(int l = 0; l < 2; l++) ppu->bgLayer[l].vScroll = (uint16_t) ((ppu->bgLayer[l].vScroll + row - y) & 0x3ff);
  }
  setHudLine(ppu, f, y, view);
  for(int i = 0; i < ppu_objCount(ppu); i++) {
    int oy = ppu->oam[i * 2] >> 8;
    int shift = 0;
    if(ppu->objGround[i] != PPU_NO_GROUND) {
      shift = f->solo ? 0 : VIEW_STEP - o;  // the 1-player view's objects are where it has them
      if(oy >= 224) oy -= 256;
    } else if(oy < 224 && i < 128) {
      shift = f->objDy[view][i] - o;
    }
    ppu->objShift[i] = (int16_t) shift;
    if(shift) {
      int ny = oy + shift;
      ppu->oam[i * 2] = (uint16_t) ((ppu->oam[i * 2] & 0xff) | ((ny < 224 ? ny & 0xff : 0xf0) << 8));
    }
  }
  // Windows that cut only the last column, where the frame's side covered it: none (the colour
  // behind the road showed there).
  if(ppu->window1left == 255 && ppu->window1right == 255) ppu->window1right = 0;
  if(ppu->window2left == 255 && ppu->window2right == 255) ppu->window2right = 0;
  ppu_runLine(ppu, y + 1);
  ppu->hudLine = NULL;
}

// Top Gear 2, PPU_SOLO: where the 1-player view's row y is kept (fillSolo2).
static uint8_t* solo2Row(PpuFullView* f, int o, int y) {
  return f->lines + (size_t) (y < SOLO2_ROWS ? SCREEN_LINES + y : o + y - SOLO_ROWS) * stateSize();
}

// Top Gear 2, PPU_SOLO: the 1-player view (fillSolo2). Its rows above the half are kept after
// the screen's rows; the half's rows are its rows 120-223, drawn where that view has them.
static void composeSolo2Line(Ppu* ppu, PpuFullView* f, int y) {
  int o = f->off, view = o != 0;
  loadState(ppu, solo2Row(f, o, y));
  setHudLine(ppu, f, y, view);
  // The sprites are the view's own list, the HUD's already moved to its rows (soloRows).
  for(int i = 0; i < ppu_objCount(ppu); i++) ppu->objShift[i] = 0;
  ppu_runLine(ppu, y + 1);
  ppu->hudLine = NULL;
}

// Whether the scenery shows on this line only in black (colours the game hasn't set there).
static bool sceneryBlack(Ppu* ppu, int line) {
  if(!ppu->layer[1].mainScreenEnabled) return false;
  bool any = false;
  for(int x = 0; x < 256; x++) {
    int c = ppu_bgPixel(ppu, 1, x, line);
    if(c == 0) continue;
    if(ppu->cgram[c] != 0) return false;
    any = true;
  }
  return any;
}

// The rest of a line: the HUD, the sprites where their ground went, and the drawing.
static void finishLine(Ppu* ppu, PpuFullView* f, int y) {
  int o = f->off;
  setHudLine(ppu, f, y, o != 0);
  // Sprites move with the ground under their object; the HUD's with the HUD.
  for(int i = 0; i < ppu_objCount(ppu); i++) {
    int oy = ppu->oam[i * 2] >> 8;
    int g = ppu->objGround[i];
    int shift = 0;
    if(g != PPU_NO_GROUND) {
      shift = ppu_fullMapRow(ppu, g) - g;
      if(oy >= 224) oy -= 256;  // the part above the top of the view
    } else if(oy < 224 && i < 128) {
      shift = f->objDy[o != 0][i] - o;
    }
    ppu->objShift[i] = (int16_t) shift;
    if(shift) {
      int ny = oy + shift;
      ppu->oam[i * 2] = (uint16_t) ((ppu->oam[i * 2] & 0xff) | ((ny < 224 ? ny & 0xff : 0xf0) << 8));
    }
  }
  ppu_runLine(ppu, y + 1);
  ppu->hudLine = NULL;
}

// Whether a line came out black across most of the picture's middle.
static bool lineBlack(Ppu* ppu, int line) {
  int black = 0;
  for(int x = 8; x < 248; x++) {
    if(ppu->lineOut) {
      black += (ppu->lineOut[x - ppu->lineLeft] & 0xffffff) == 0;
    } else {
      const uint8_t* px = &ppu->pixelBuffer[((line - 1) + (ppu->evenFrame ? 0 : 239)) * 2048 + x * 8 + 4];
      black += px[0] == 0 && px[1] == 0 && px[2] == 0;
    }
  }
  return black >= 120;
}

// ... where it did, the line above's colours instead (the line above was drawn just before).
static void repeatAbove(Ppu* ppu, PpuFullView* f, int line) {
  if(ppu->lineOut) {
    uint32_t* out = ppu->lineOut;
    const uint32_t* up = out - (256 + 2 * f->curMargin);
    for(int i = 0; i < ppu->lineRight - ppu->lineLeft; i++) {
      if((out[i] & 0xffffff) == 0) out[i] = up[i];
    }
  } else {
    uint8_t* out = &ppu->pixelBuffer[((line - 1) + (ppu->evenFrame ? 0 : 239)) * 2048];
    for(int x = ppu->lineLeft; x < ppu->lineRight; x++) {
      uint8_t* px = out + x * 8;
      if(px[4] == 0 && px[5] == 0 && px[6] == 0) memcpy(px, px - 2048, 8);
    }
  }
}

static void composeLine(Ppu* ppu, PpuFullView* f, int y) {
  if(ppu->viewLow) {
    composeLowLine(ppu, f, y);
    return;
  }
  if(f->solo && ppu->soloKind == 2) {
    composeSolo2Line(ppu, f, y);
    return;
  }
  float src;
  bool road = y >= f->outHorizon;
  if(road) src = ROAD_ROW + (y - f->outRoad) / f->scale;
  else src = (float) (y - (f->outHorizon - f->horizon));
  int a = (int) floorf(src);
  float t = src - a;
  if(a >= VIEW_LINES - 1) {
    a = VIEW_LINES - 1;
    t = 0;
  }
  int sky = a;  // the row the sky above the view repeats
  if(a < VIEW_TOP) a = VIEW_TOP;
  int use = road && t >= 0.5f ? a + 1 : a;
  // Rows of the view from here on.
  int o = f->off;
  a += o;
  sky += o;
  use += o;
  loadState(ppu, lineState(f, use));
  // The road: its row of art and its curve, between the two rows.
  BgLayer* bg3 = &ppu->bgLayer[2];
  int view = o != 0;
  bool crest = !ppu->hudStay && !road && sky < o + VIEW_TOP && f->skyState[view] && !f->skyGround[view] && (!ppu->camSmooth || f->skySeen[view]) && (bg3Row(f, o + VIEW_TOP) != f->skyBg3Row[view] || f->keptSky[view]);
  if(crest) {
    // A hill: the road reaches the top of the view, so above it is sky. The sky row as it
    // last was, with this frame's sprites.
    const Ppu* cur = asPpu(lineState(f, use));
    loadState(ppu, f->skyState[view]);
    copySprites(ppu, cur);
    ppu->brightness = cur->brightness;  // the sky may have been kept while the race faded in
    bg3->vScroll = (uint16_t) ((f->skyBg3Row[view] - (y + 1)) & 0x3ff);
    if(ppu->camSmooth && o + VIEW_TOP - sky <= f->skyRows) {
      // Scenery that the top of the view cut off.
      ppu->bgLayer[1] = cur->bgLayer[1];
      ppu->bgLayer[1].vScroll = (uint16_t) ((cur->bgLayer[1].vScroll + sky - y) & 0x3ff);
    } else {
      ppu->layer[1].mainScreenEnabled = false;
      ppu->layer[1].subScreenEnabled = false;
    }
  } else if(road && t > 0) {
    const Ppu* pa = asPpu(lineState(f, a));
    const Ppu* pb = asPpu(lineState(f, a + 1));
    int ra = bg3Row(f, a), rb = bg3Row(f, a + 1);
    int d = wrap10(rb - ra);
    if(d >= -16 && d <= 16) {
      int row = ra + (int) floorf(d * t + 0.5f);
      int ha = pa->bgLayer[2].hScroll, hb = pb->bgLayer[2].hScroll;
      bg3->hScroll = (uint16_t) ((ha + (int) floorf(wrap10(hb - ha) * t + 0.5f)) & 0x3ff);
      bg3->vScroll = (uint16_t) ((row - (y + 1)) & 0x3ff);
    } else {
      bg3->vScroll = (uint16_t) ((bg3Row(f, use) - (y + 1)) & 0x3ff);
    }
  } else {
    bg3->vScroll = (uint16_t) ((bg3Row(f, use) - (y + 1)) & 0x3ff);
  }
  // The scenery: the source row, or above the view the rows above it.
  BgLayer* bg2 = &ppu->bgLayer[1];
  int row2 = road ? use : sky;
  if(!crest) bg2->vScroll = (uint16_t) ((asPpu(lineState(f, use))->bgLayer[1].vScroll + row2 - y) & 0x3ff);
  if(!crest && !road && sky < o + VIEW_TOP && o + VIEW_TOP - sky > f->skyRows) {
    ppu->layer[1].mainScreenEnabled = false;
    ppu->layer[1].subScreenEnabled = false;
    if(f->skyFill) {
      // Not the road layer's colour, behind the scenery.
      ppu->layer[2].mainScreenEnabled = false;
      ppu->layer[2].subScreenEnabled = false;
      ppu->cgram[0] = f->skyColour[view];
    }
  }
  int fill = o + VIEW_TOP + f->blackTop[view];
  bool dark = !ppu->hudStay && sceneryBlack(ppu, y + 1);
  bool fillable = dark && !road && sky >= o && sky < fill;
  finishLine(ppu, f, y);
  // (Only where the line did come out black: a colour the game adds over the scenery, as
  // over the grass of the flight before the start, makes it no gap.)
  if(fillable && lineBlack(ppu, y + 1)) {
    // Over a hill, the scenery's lowest rows reach the game's border above the view, or its
    // top rows: they only get their colours where they meet the road, so here they would be
    // a black band between the scenery and the hill. The first row below them goes on up.
    const Ppu* cur = asPpu(lineState(f, use));
    const Ppu* from = asPpu(lineState(f, fill));
    loadState(ppu, lineState(f, fill));
    copySprites(ppu, cur);
    for(int l = 0; l < 3; l++) {
      if(l == ppu->hudLayer) continue;
      ppu->bgLayer[l].vScroll = (uint16_t) ((from->bgLayer[l].vScroll + fill - y) & 0x3ff);
    }
    finishLine(ppu, f, y);
  }
  // Top Gear: the scenery's last row, where the game gives it no colours either (the
  // horizon, or between a hill and the grass), repeats the line above. (Not the first line
  // of the helper's half, whose line above isn't drawn yet.)
  if(dark && y > 0 && y != SCREEN_LINES / 2 && y <= f->outHorizon + 4 && lineBlack(ppu, y + 1)) repeatAbove(ppu, f, y + 1);
}

// The view composed from here on, and its horizon: the first row where the road's rows
// start to change.
// Camera smoothing: where the horizon goes on the screen this frame, given its place on
// level ground and where the game's picture has it (raw). The pictures in
// between, of the high frame rate, have it on its way from the last frame's.
static float smoothCam(PpuFullView* f, float cam[2], bool* have, float level, float raw) {
  float target = level + (raw - level) * CAM_KEEP;
  if(!*have) {
    cam[0] = cam[1] = target;
    *have = true;
  }
  if(f->interpolating) return cam[1] + (cam[0] - cam[1]) * f->between;
  cam[1] = cam[0];
  cam[0] += (target - cam[0]) * CAM_EASE;
  return cam[0];
}

static void setView(Ppu* ppu, PpuFullView* f, int off) {
  f->off = off;
  if(ppu->viewLow) {
    int view = off != 0, row = off + VIEW_TOP;
    if(!lowSky(f, row)) return;
    if(f->skyState[view] == NULL) f->skyState[view] = malloc(stateSize());
    if(f->skyState[view] == NULL) return;
    memcpy(f->skyState[view], lineState(f, row), stateSize());
    f->skyBg3Row[view] = lowRow(f, row);
    return;
  }
  f->scale = ppu->roadScale > 0 ? ppu->roadScale : 1.3f;
  f->outRoad = SCREEN_LINES - 1 - (VIEW_LINES - 1 - ROAD_ROW) * f->scale;
  float level = f->outRoad;  // the horizon's place on level ground
  f->horizon = VIEW_LINES - 1;
  for(int row = VIEW_TOP + 2; row < VIEW_LINES; row++) {
    if(bg3Row(f, off + row) != bg3Row(f, off + row - 1)) {
      f->horizon = row;
      break;
    }
  }
  int view = off != 0;
  // Sky: a long run of the same road-layer row above the road.
  // (Not the dark row that joins the scenery to the road, as it gets there. And camera smoothing
  // shows more above the view, so there the even green of a hill, or what is behind a city that
  // fills the view's top, can't pass for sky either.)
  bool notSky = bg3Row(f, off + VIEW_TOP) == SKY_ART ? bg3Row(f, off + VIEW_TOP + 8) != SKY_ART : ppu->camSmooth;
  f->keptSky[view] = notSky;
  if(f->horizon >= VIEW_TOP + 20 && !notSky) {
    if(f->skyState[view] == NULL) f->skyState[view] = malloc(stateSize());
    if(f->skyState[view]) {
      memcpy(f->skyState[view], lineState(f, off + VIEW_TOP), stateSize());
      f->skyBg3Row[view] = bg3Row(f, off + VIEW_TOP);
      f->skySeen[view] = true;
    }
  }
  // Top Gear: what was kept can be the ground the camera looked down on (the flight before the
  // start, the top of a hill), whose sky is the ground's. Then the view's top showing the sky
  // (its row of art, the scenery in colour) is the sky, not a hill's road.
  f->skyGround[view] = false;
  if(!ppu->hudStay && f->skyState[view] && f->skyBg3Row[view] != SKY_ART && bg3Row(f, off + VIEW_TOP) == SKY_ART) {
    loadState(ppu, lineState(f, off + VIEW_TOP));
    f->skyGround[view] = !sceneryBlack(ppu, off + VIEW_TOP + 1);
  }
  // Over a hill the road can reach the top of the view: those top rows are road too.
  if(f->skyState[view] && bg3Row(f, off + VIEW_TOP) != f->skyBg3Row[view] && !(notSky && f->horizon >= VIEW_TOP + 20) && !f->skyGround[view]) f->horizon = VIEW_TOP;
  // Above the horizon the sky and scenery keep their size. On level ground that leaves a gap
  // above the view's top row, filled with more sky and scenery; as the horizon climbs (up
  // or down a hill) the gap closes and the road is drawn taller, so nothing has to be made
  // up: by HILL_ROWS above its level place, the top of the view is the top of the screen.
  // The gap opens again slowly, so a bump in the road doesn't flash the sky.
  if(ppu->hudStay) {
    // Top Gear 2's road is in the scenery's layer, so all the road layer tells is whether the
    // city is behind it: then the view is drawn as tall as the screen, and without it (the
    // start, the tunnels) at its own size with sky above. It goes gently from one to the other.
    level = SCREEN_LINES - 1 - (VIEW_LINES - 1 - VIEW_TOP);
    float to = f->horizon == VIEW_LINES - 1 ? 1 : 0, at = f->hillGap[view];
    if(!f->haveGap[view]) at = to;
    else if(!f->interpolating) at = to > at ? fminf(at + 0.04f, to) : fmaxf(at - 0.04f, to);
    f->hillGap[view] = at;
    f->haveGap[view] = true;
    f->horizon = VIEW_TOP;
    f->scale = (SCREEN_LINES - 1 - level * at) / (VIEW_LINES - 1 - VIEW_TOP);
    f->outRoad = SCREEN_LINES - 1 - (VIEW_LINES - 1 - ROAD_ROW) * f->scale;
  }
  float t = ppu->hudStay ? 1 : (float) (f->horizon - (ROAD_ROW - HILL_ROWS)) / HILL_ROWS;
  if(t < 0) t = 0;
  if(t > 1) t = 1;
  if(!ppu->hudStay) {
    if(t > f->hillGap[view] + 0.04f) t = f->hillGap[view] + 0.04f;
    if(!f->interpolating) f->hillGap[view] = t;
  }
  if(t < 1) {
    float gap = f->outRoad - (ROAD_ROW - VIEW_TOP);  // on level ground
    float top = gap * t + (f->horizon - VIEW_TOP);
    f->scale = (SCREEN_LINES - 1 - top) / (VIEW_LINES - 1 - f->horizon);
    f->outRoad = SCREEN_LINES - 1 - (VIEW_LINES - 1 - ROAD_ROW) * f->scale;
  }
  if(ppu->camSmooth && f->horizon < VIEW_LINES - 1) {
    // The road from the horizon to the bottom of the view fills the rows below where the
    // smoothed horizon goes (drawn between half and four times as tall as the game drew it).
    int rows = VIEW_LINES - 1 - f->horizon, last = SCREEN_LINES - 1;
    float raw = f->outRoad + (f->horizon - ROAD_ROW) * f->scale, c = raw;
    if(f->skySeen[view]) {
      c = smoothCam(f, f->cam[view], &f->haveCam[view], level, raw);
    } else {
      // A race that starts on a hill: with no sky yet to put above it, the picture is the
      // game's, and the camera starts from there.
      if(!f->interpolating) f->cam[view][1] = f->haveCam[view] ? f->cam[view][0] : raw;
      if(!f->interpolating) f->cam[view][0] = raw;
      f->haveCam[view] = true;
    }
    if(c < last - rows * 4.0f) c = last - rows * 4.0f;
    if(c > last - rows * 0.5f) c = last - rows * 0.5f;
    f->scale = (last - c) / rows;
    f->outRoad = last - (VIEW_LINES - 1 - ROAD_ROW) * f->scale;
  }
  if(!ppu->hudStay && !ppu->camSmooth) {
    // Top Gear: a picture in between has the horizon, and the scenery over it, on its way
    // between the two frames' places (from its own, the gap above would open a step further,
    // ahead of the next frame, and the scenery's place over the road wouldn't be the road's).
    float raw = f->outRoad + (f->horizon - ROAD_ROW) * f->scale;
    if(!f->interpolating) {
      f->horAt[view][1] = f->haveHorAt[view] ? f->horAt[view][0] : raw;
      f->horAt[view][0] = raw;
      f->haveHorAt[view] = true;
    } else if(f->haveHorAt[view] && f->horizon < VIEW_LINES - 1 && fabsf(f->horAt[view][0] - f->horAt[view][1]) < HILL_ROWS) {
      int rows = VIEW_LINES - 1 - f->horizon, last = SCREEN_LINES - 1;
      float c = f->horAt[view][1] + (f->horAt[view][0] - f->horAt[view][1]) * f->between;
      if(c < last - rows * 4.0f) c = last - rows * 4.0f;
      if(c > last - rows * 0.5f) c = last - rows * 0.5f;
      f->scale = (last - c) / rows;
      f->outRoad = last - (VIEW_LINES - 1 - ROAD_ROW) * f->scale;
    }
  }
  f->outHorizon = (int) floorf(f->outRoad + (f->horizon - ROAD_ROW) * f->scale + 0.5f);
  // Top Gear: the view's top rows, above the horizon, where the scenery shows only in black.
  f->blackTop[view] = 0;
  // (Not in Top Gear 2, whose road is in the scenery's layer.)
  while(!ppu->hudStay && VIEW_TOP + f->blackTop[view] < f->horizon) {
    int row = off + VIEW_TOP + f->blackTop[view];
    loadState(ppu, lineState(f, row));
    if(!sceneryBlack(ppu, row + 1)) break;
    f->blackTop[view]++;
  }
  // The scenery (mountains, buildings) that the top of the view cut off carries on above
  // it, up to its first empty row.
  f->skyRows = 0;
  loadState(ppu, lineState(f, off + VIEW_TOP));
  bool plain = false, empty = false;
  for(int d = 1; d <= SKY_ROWS && !plain && !empty; d++) {
    // Scenery has sky between its shapes: stop at an empty row, or at one of a single colour,
    // which is plain sky (Top Gear 2's two-player views draw their sky with the scenery, with
    // no empty row): that colour goes on from there up.
    int line = off + VIEW_TOP + 1 - d, count = 0, first = ppu_bgPixel(ppu, 1, 0, line);
    plain = first != 0 && ppu->hudStay;
    for(int x = 0; x < 256; x++) {
      int c = ppu_bgPixel(ppu, 1, x, line);
      count += c != 0;
      plain = plain && c != 0 && ppu->cgram[c] == ppu->cgram[first];
    }
    empty = count == 0;
    if(plain) f->skyColour[view] = ppu->cgram[first];
    else if(!empty) f->skyRows = d;
  }
  if(plain || empty) f->haveSkyColour[view] = plain;
  // With neither in reach, in a view whose sky is plain, something near (the start's banner)
  // reaches the top of the view, and the art over it isn't meant to be seen.
  else if(f->haveSkyColour[view]) f->skyRows = 0;
  f->skyFill = f->haveSkyColour[view] && !empty;
}

// Another screen in widescreen: the picture in the middle, black at the sides.
static void pillarbox(Ppu* ppu) {
  int m = ppu->wideMargin, w = 256 + 2 * m;
  for(int y = 0; y < SCREEN_LINES; y++) {
    uint32_t* out = ppu->wideBuffer + (size_t) y * w;
    const uint8_t* row = &ppu->pixelBuffer[(y + (ppu->evenFrame ? 0 : 239)) * 2048];
    for(int x = 0; x < m; x++) out[x] = out[w - 1 - x] = 0;
    for(int x = 0; x < 256; x++) {
      const uint8_t* p = row + x * 8 + 4 + ppu->pixelOutputFormat;
      out[m + x] = (uint32_t) p[2] << 16 | (uint32_t) p[1] << 8 | p[0];
    }
  }
}

static void composeFrame(Ppu* ppu, PpuFullView* f, uint8_t flags, int m);
static bool layerJumps(const BgLayer* p, const BgLayer* c);
static uint16_t lerpScenery(const BgLayer* p, const BgLayer* c, float t);

// interpSpans: keeps this frame's line states and the last one's. A row whose backgrounds
// moved in a frame without a new picture is moved by the frame from then on.
static void keepLive(PpuFullView* f, uint8_t flags, bool fresh) {
  size_t size = LINE_ROWS * stateSize();
  if(f->liveLines[0] == NULL) {
    f->liveLines[0] = malloc(size);
    f->liveLines[1] = malloc(size);
    if(f->liveLines[0] == NULL || f->liveLines[1] == NULL) {
      free(f->liveLines[0]);
      free(f->liveLines[1]);
      f->liveLines[0] = f->liveLines[1] = NULL;
      return;
    }
    memset(f->paced, 0, sizeof(f->paced));
  }
  uint8_t* t = f->liveLines[0];
  f->liveLines[0] = f->liveLines[1];
  f->liveLines[1] = t;
  memcpy(f->liveLines[1], f->lines, size);
  f->soloLive[0] = f->soloLive[1];
  f->soloLive[1] = f->solo;
  f->haveLive[0] = f->haveLive[1] && f->liveFlags[1] == flags;
  f->haveLive[1] = true;
  f->liveFlags[1] = flags;
  if(!f->haveLive[0]) memset(f->paced, 0, sizeof(f->paced));  // a new race, or another view
  if(!f->haveLive[0] || fresh) return;
  for(int y = 0; y < (f->soloLive[0] && f->soloLive[1] ? LINE_ROWS : SCREEN_LINES); y++) {
    const Ppu* a = asPpu(f->liveLines[0] + (size_t) y * stateSize());
    const Ppu* b = asPpu(f->liveLines[1] + (size_t) y * stateSize());
    bool moved = false;
    for(int l = 0; l < 2; l++) moved = moved || a->bgLayer[l].hScroll != b->bgLayer[l].hScroll || a->bgLayer[l].vScroll != b->bgLayer[l].vScroll;
    if(moved) f->paced[y] = true;
  }
}

// The rows the game moves every frame go between the last two frames' (t of a frame), not
// the pictures'. A row that jumps (the far road at a crest, the next stretch's art) is the
// frame of the picture being drawn (fromPrev: the one before), as a whole: the other frame's
// row drawn with this picture's art put a piece of road edge in the grass.
static void blendPaced(PpuFullView* f, float t, int hudLayer, bool fromPrev) {
  if(f->liveLines[0] == NULL || !f->haveLive[0]) return;
  for(int y = 0; y < (f->soloLive[0] && f->soloLive[1] ? LINE_ROWS : SCREEN_LINES); y++) {
    if(!f->paced[y]) continue;
    Ppu* b = (Ppu*) (f->blend + (size_t) y * stateSize() - stateStart());
    const Ppu* p = asPpu(f->liveLines[0] + (size_t) y * stateSize());
    const Ppu* c = asPpu(f->liveLines[1] + (size_t) y * stateSize());
    if(c->mode != p->mode || b->mode != c->mode) continue;
    for(int l = 0; l < 2; l++) {
      if(l == hudLayer) continue;
      const BgLayer* pl = &p->bgLayer[l];
      const BgLayer* cl = &c->bgLayer[l];
      if(layerJumps(pl, cl)) {
        b->bgLayer[l].hScroll = (fromPrev ? pl : cl)->hScroll;
        b->bgLayer[l].vScroll = (fromPrev ? pl : cl)->vScroll;
        continue;
      }
      int dv = wrap10(cl->vScroll - pl->vScroll);
      b->bgLayer[l].vScroll = (uint16_t) ((pl->vScroll + (int) floorf(dv * t + 0.5f)) & 0x3ff);
      b->bgLayer[l].hScroll = lerpScenery(pl, cl, t);
    }
  }
}
static void useVram(Ppu* ppu, PpuFullView* f, bool top);

// High frame rate: keeps this race frame's line states, and the last one's. With
// interpSpans, only frames where the game's picture changed count: the frames in between
// show the same picture again.
static void keepFrame(Ppu* ppu, PpuFullView* f, uint8_t flags, int m) {
  size_t size = LINE_ROWS * stateSize();
  if(ppu->interpSpans) {
    keepLive(f, flags & (uint8_t) ~PPU_NEW_PICTURE, (flags & PPU_NEW_PICTURE) != 0);
    // While the picture stays, its VRAM is kept as last shown: the game sends the next
    // picture's art in the frames between (and the HUD's), and the picture before is drawn
    // with the art it was last shown with.
    if(!(flags & PPU_NEW_PICTURE) && f->haveCur) {
      if(f->phase < 8) f->phase++;
      if(f->havePicVram[0]) {
        memcpy(f->picVram[0][0], f->haveVramTop ? f->vramTop : ppu->vram, sizeof(f->vramLive));
        memcpy(f->picVram[0][1], ppu->vram, sizeof(f->vramLive));
      }
      return;
    }
    f->span = f->haveCur ? f->phase + 1 : 1;
    f->phase = 0;
    flags &= (uint8_t) ~PPU_NEW_PICTURE;
    f->twoViews = ppu->twoViews && *ppu->twoViews;
    if(f->picVram[0][0] == NULL) {
      for(int i = 0; i < 3; i++) for(int j = 0; j < 2; j++) f->picVram[i][j] = malloc(sizeof(f->vramLive));
      f->havePicVram[0] = f->havePicVram[1] = false;
    }
    bool ok = true;
    for(int i = 0; i < 3; i++) for(int j = 0; j < 2; j++) ok = ok && f->picVram[i][j] != NULL;
    if(ok) {
      for(int j = 0; j < 2; j++) {
        uint16_t* t = f->picVram[1][j];
        f->picVram[1][j] = f->picVram[0][j];
        f->picVram[0][j] = t;
      }
      f->havePicVram[1] = f->havePicVram[0];
      memcpy(f->picVram[0][0], f->haveVramTop ? f->vramTop : ppu->vram, sizeof(f->vramLive));
      memcpy(f->picVram[0][1], ppu->vram, sizeof(f->vramLive));
      f->havePicVram[0] = true;
    }
  }
  if(f->cur == NULL) {
    f->cur = malloc(size);
    f->prev = malloc(size);
    f->blend = malloc(size);
    if(f->cur == NULL || f->prev == NULL || f->blend == NULL) {
      free(f->cur);
      free(f->prev);
      free(f->blend);
      f->cur = f->prev = f->blend = NULL;
      return;
    }
  }
  uint8_t* t = f->prev;
  f->prev = f->cur;
  f->cur = t;
  memcpy(f->cur, f->lines, size);
  f->soloPrev = f->soloCur;
  f->soloCur = f->solo;
  f->havePrev = f->haveCur && f->curFlags == flags && f->curMargin == m;
  f->haveCur = true;
  f->curFlags = flags;
  f->curMargin = m;
}

static Ppu* blendRow(PpuFullView* f, int row) { return (Ppu*) (f->blend + (size_t) row * stateSize() - stateStart()); }
static const Ppu* rowOf(const uint8_t* lines, int row) { return asPpu(lines + (size_t) row * stateSize()); }

static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static uint16_t lerpScroll(int a, int b, float t) { return (uint16_t) ((a + (int) floorf(wrap10(b - a) * t + 0.5f)) & 0x3ff); }
// The scenery's sideways scroll between two frames. Its picture repeats every tilemap width
// (256 or 512 pixels), and the game wraps the scroll there, so it moves the short way round.
static uint16_t lerpScenery(const BgLayer* p, const BgLayer* c, float t) {
  int w = c->tilemapWider ? 512 : 256;
  int d = (c->hScroll - p->hScroll) & (w - 1);
  if(d >= w / 2) d -= w;
  return (uint16_t) ((p->hScroll + (int) floorf(d * t + 0.5f)) & 0x3ff);
}

// In the rows first..last of a frame, the fractional row where the road is depth d ahead
// (depth grows up the screen), or -1 when no road row is that far. Clamped to the nearest
// road row below.
static float rowAtDepth(const uint8_t* lines, int first, int last, float d) {
  int below = -1;  // the lowest road row
  for(int y = last; y >= first; y--) {
    int dy = rowOf(lines, y)->lineDepth;
    if(dy == PPU_NO_DEPTH) continue;
    if(below < 0) {
      below = y;
      if(d <= dy) return (float) y;
      continue;
    }
    int dn = rowOf(lines, y + 1)->lineDepth;
    if(dn != PPU_NO_DEPTH && d >= dn && d <= dy) return dy == dn ? (float) y : y + 1 - (d - dn) / (float) (dy - dn);
  }
  return -1;
}

// The rows of one view for t of a frame after the last: each road row shows the row of
// the last frame that will be at its depth by then, its sideways scroll between the two
// frames; the sky and scenery scroll between the two frames.
static void blendView(PpuFullView* f, int first, int last, float t) {
  // How far the camera moved (track units).
  int moved = 0;
  for(int y = last; y >= first; y--) {
    const Ppu* c = rowOf(f->cur, y);
    const Ppu* p = rowOf(f->prev, y);
    if(c->lineDepth == PPU_NO_DEPTH || p->lineDepth == PPU_NO_DEPTH) continue;
    moved = (int16_t) (c->lineCam - p->lineCam);
    break;
  }
  if(moved < -0x80 || moved > 0x80) moved = 0;  // over the line, or a restart
  bool full = (f->curFlags & PPU_FULL_VIEW) || ((f->curFlags & PPU_SIDE_BY_SIDE) && f->curMargin > 0);
  for(int y = first; y <= last; y++) {
    Ppu* b = blendRow(f, y);
    const Ppu* c = rowOf(f->cur, y);
    const Ppu* p = rowOf(f->prev, y);
    if(c->lineDepth == PPU_NO_DEPTH) {
      b->bgLayer[1].hScroll = lerpScenery(&p->bgLayer[1], &c->bgLayer[1], t);
      // (In the full view it keeps this frame's place over the road up and down, or its
      // lowest rows, which the game colours only down to the road, would come out black
      // between the two: setView moves the two together.)
      if(!full) b->bgLayer[1].vScroll = lerpScroll(p->bgLayer[1].vScroll, c->bgLayer[1].vScroll, t);
      continue;
    }
    float d = c->lineDepth;
    float sc = rowAtDepth(f->cur, first, last, d - (1 - t) * moved * 8);
    if(sc < 0) continue;
    int a = (int) floorf(sc);
    float u = sc - a;
    if(a >= last) {
      a = last;
      u = 0;
    }
    int use = u >= 0.5f ? a + 1 : a;
    memcpy(f->blend + (size_t) y * stateSize(), f->cur + (size_t) use * stateSize(), stateSize());
    b = blendRow(f, y);
    // The road's shape on this row, its row of art (how wide the road is this far ahead) and
    // its sideways scroll (the bends, and where the car is across it), goes with the screen
    // row and hardly changes from one frame to the next: between this row in the two frames.
    // Only the stripes and colours above come from the row showing the same stretch of track:
    // its shape is a nearer row's, so the road came out wider, its edges bent outward at the
    // bottom of the view. (From Top Gear PC 2.3.0.)
    int rc = (c->bgLayer[2].vScroll + y + 1) & 0x3ff, shape = rc;
    uint16_t across = c->bgLayer[2].hScroll;
    if(p->lineDepth != PPU_NO_DEPTH) {
      int rp = (p->bgLayer[2].vScroll + y + 1) & 0x3ff, dr = wrap10(rc - rp);
      if(dr >= -16 && dr <= 16) shape = rp + (int) floorf(dr * t + 0.5f);
      else if(t < 0.5f) shape = rp;  // a hill's crest: the nearer frame's
      across = lerpScroll(p->bgLayer[2].hScroll, c->bgLayer[2].hScroll, t);
    }
    b->bgLayer[2].vScroll = (uint16_t) ((shape - (y + 1)) & 0x3ff);
    b->bgLayer[2].hScroll = across;
    // Keep the HUD and the scenery of the row itself.
    b->bgLayer[0] = c->bgLayer[0];
    b->bgLayer[1].hScroll = lerpScenery(&p->bgLayer[1], &c->bgLayer[1], t);
    b->bgLayer[1].vScroll = c->bgLayer[1].vScroll;
  }
}

// How far a layer's sideways scroll moved, the short way round its picture.
static int scrollAcross(const BgLayer* p, const BgLayer* c) {
  int w = c->tilemapWider ? 512 : 256;
  int d = (c->hScroll - p->hScroll) & (w - 1);
  return d >= w / 2 ? d - w : d;
}

// Whether a row of a layer shows something else than in the last frame, not the same moved.
static bool layerJumps(const BgLayer* p, const BgLayer* c) {
  int dv = wrap10(c->vScroll - p->vScroll), dh = scrollAcross(p, c);
  return dv < -16 || dv > 16 || dh < -48 || dh > 48;
}

// Top Gear 2 (no road depths recorded): every background row's scroll goes between the
// two frames. A road row's art row (vScroll + row) moves smoothly down the screen as the
// camera drives on, so at a fixed screen row it moves a short way between frames; where it
// jumps (a hill, the next segment's art) the nearer frame's row is kept as it is.
static void blendLerp(PpuFullView* f, int first, int last, float t, int hudLayer, bool fromPrev) {
  for(int y = first; y <= last; y++) {
    Ppu* b = blendRow(f, y);
    const Ppu* c = rowOf(f->cur, y);
    const Ppu* p = rowOf(f->prev, y);
    if(c->mode != p->mode) continue;
    if(t < 0.5f) {
      // A row that jumps is the last frame's as a whole, its colours too: the dark row the
      // game joins the scenery to the road with showed as a blue line in this frame's.
      bool jumps = false;
      for(int l = 0; l < 4; l++) jumps = jumps || (l != hudLayer && layerJumps(&p->bgLayer[l], &c->bgLayer[l]));
      if(jumps) {
        memcpy(f->blend + (size_t) y * stateSize(), f->prev + (size_t) y * stateSize(), stateSize());
        if(!fromPrev) copySprites(b, c);
        if(hudLayer >= 0 && hudLayer < 4) b->bgLayer[hudLayer] = c->bgLayer[hudLayer];
        continue;
      }
    }
    for(int l = 0; l < 4; l++) {
      if(l == hudLayer) continue;  // the HUD's layer stays put
      const BgLayer* pl = &p->bgLayer[l];
      const BgLayer* cl = &c->bgLayer[l];
      if(layerJumps(pl, cl)) continue;
      int dv = wrap10(cl->vScroll - pl->vScroll), dh = scrollAcross(pl, cl);
      b->bgLayer[l].vScroll = (uint16_t) ((pl->vScroll + (int) floorf(dv * t + 0.5f)) & 0x3ff);
      b->bgLayer[l].hScroll = (uint16_t) ((pl->hScroll + (int) floorf(dh * t + 0.5f)) & 0x3ff);
    }
  }
}

// Moves each object back toward where it was in the last frame: (1 - t) of the way. Uses
// the objects of one row, c in this frame and p in the last.
static void blendObjects(const Ppu* c, const Ppu* p, float t, int16_t dx[PPU_OBJS], int16_t dy[PPU_OBJS]) {
  int pn = ppu_objCount(p);
  for(int i = 0; i < PPU_OBJS; i++) {
    if(i >= ppu_objCount(c)) {
      dx[i] = dy[i] = 0;
      continue;
    }
    dx[i] = dy[i] = 0;
    uint16_t id = c->objIdent[i];
    if(id == 0) continue;
    // The object's first sprite in each frame.
    int k = 0, j = 0;
    while(c->objIdent[k] != id) k++;
    while(j < pn && p->objIdent[j] != id) j++;
    if(j == pn) continue;
    int mx = c->objAnchorX[k] - p->objAnchorX[j], my = c->objAnchorY[k] - p->objAnchorY[j];
    if(mx < -64 || mx > 64 || my < -64 || my > 64) continue;
    dx[i] = (int16_t) -floorf((1 - t) * mx + 0.5f);
    dy[i] = (int16_t) -floorf((1 - t) * my + 0.5f);
  }
}

// Whether two rows have the same objects in the same places.
static bool sameObjects(const Ppu* a, const Ppu* b) {
  return memcmp(a->objIdent, b->objIdent, sizeof(a->objIdent)) == 0 &&
         memcmp(a->objAnchorX, b->objAnchorX, sizeof(a->objAnchorX)) == 0 &&
         memcmp(a->objAnchorY, b->objAnchorY, sizeof(a->objAnchorY)) == 0;
}

static void moveObjects(Ppu* b, const int16_t dx[PPU_OBJS], const int16_t dy[PPU_OBJS], bool order) {
  for(int i = 0; i < ppu_objCount(b); i++) {
    if(dx[i] == 0 && dy[i] == 0) continue;
    int x = (b->oam[i * 2] & 0xff) | ((b->highOam[i >> 2] >> ((i & 3) * 2)) & 1) << 8;
    int y = b->oam[i * 2] >> 8;
    if(y >= 224 + 16 && y < 256) continue;  // hidden
    x = (x + dx[i]) & 0x1ff;
    y = (y + dy[i]) & 0xff;
    b->oam[i * 2] = (uint16_t) ((x & 0xff) | y << 8);
    uint8_t bit = (uint8_t) (1 << ((i & 3) * 2));
    b->highOam[i >> 2] = (uint8_t) ((b->highOam[i >> 2] & ~bit) | (x & 0x100 ? bit : 0));
    if(b->objGround[i] != PPU_NO_GROUND && !order) b->objGround[i] = (int16_t) (b->objGround[i] + dy[i]);
  }
}

// Top Gear 3000 (interpSpans): the sprites are the picture's nearer in time, each object's
// pieces moved toward where it is in the other. The game's pictures are far apart (two or
// three frames), and moving only the later picture's pieces back showed what that one
// lacked: an object's size from the later picture at the earlier place, the pieces of an
// object that had gone past the edge of the screen missing. Objects that are in one picture
// only show while it is the nearer one. The ground values are the objects' places in the
// game's list (objGroundOrder), not lines, so they don't move: moved, they put far cars in
// front of near ones.

// Where object id stands in a picture: the middle of the bottom of its pieces. The chip
// leaves out pieces past the edges of the screen, so for an object cut off at a side the
// middle comes from the side it still has and its width in the other picture (scaled by
// its height, as the object grows or shrinks with distance).
typedef struct ObjBox { int x0, x1, y0, y1; bool any; } ObjBox;

static ObjBox objBox(const Ppu* s, uint16_t id) {
  ObjBox b = {0, 0, 0, 0, false};
  for(int i = 0; i < ppu_objCount(s); i++) {
    if(s->objIdent[i] != id) continue;
    int x = (s->oam[i * 2] & 0xff) | ((s->highOam[i >> 2] >> ((i & 3) * 2)) & 1) << 8;
    int y = s->oam[i * 2] >> 8;
    if(y >= 224 + 16 && y < 256) continue;  // hidden
    if(x >= 384) x -= 512;
    if(y >= 224) y -= 256;
    int size = ppu_objSize((Ppu*) s, i);
    if(!b.any || x < b.x0) b.x0 = x;
    if(!b.any || x + size > b.x1) b.x1 = x + size;
    if(!b.any || y < b.y0) b.y0 = y;
    if(!b.any || y + size > b.y1) b.y1 = y + size;
    b.any = true;
  }
  return b;
}

static float objMiddle(ObjBox b, ObjBox o) {
  bool left = b.x0 <= 0, right = b.x1 >= 256;
  bool oLeft = o.x0 <= 0, oRight = o.x1 >= 256;
  if(left == right || b.y1 <= b.y0 || o.y1 <= o.y0) return (b.x0 + b.x1) * 0.5f;
  if(left ? oLeft : oRight) return (b.x0 + b.x1) * 0.5f;
  float w = (o.x1 - o.x0) * (float) (b.y1 - b.y0) / (float) (o.y1 - o.y0);
  return right ? b.x0 + w * 0.5f : b.x1 - w * 0.5f;
}

// Whether the pieces of object id are two objects apart: a gap of 32 pixels or more between
// them across the screen (a tree on each side of the road with the same identity).
// ppu_objSplit counts the objects between pictures that were so (tg_headless: TG_OBJ_SPLIT).
int ppu_objSplit;
static bool twoObjects(const Ppu* s, uint16_t id) {
  uint8_t cover[512 / 8] = {0};
  for(int i = 0; i < ppu_objCount(s); i++) {
    if(s->objIdent[i] != id) continue;
    int x = (s->oam[i * 2] & 0xff) | ((s->highOam[i >> 2] >> ((i & 3) * 2)) & 1) << 8;
    int y = s->oam[i * 2] >> 8;
    if(y >= 224 + 16 && y < 256) continue;  // hidden
    if(x >= 384) x -= 512;
    int size = ppu_objSize((Ppu*) s, i);
    for(int c = x; c < x + size; c++) cover[((c + 128) & 511) >> 3] = 1;
  }
  int gap = 0, run = 0;
  bool seen = false;
  for(int c = 0; c < 64; c++) {
    if(cover[c]) {
      if(seen && run > gap) gap = run;
      seen = true;
      run = 0;
    } else if(seen) {
      run++;
    }
  }
  return gap * 8 >= 32;
}

// How far object id moves s of the way from the picture from to the picture to (nothing when
// that is too far: a restart, or another object).
static void objMove(const Ppu* from, const Ppu* to, uint16_t id, float s, int* dx, int* dy) {
  *dx = *dy = 0;
  ObjBox a = objBox(from, id), b = objBox(to, id);
  if(!a.any || !b.any) return;
  if((a.x1 - a.x0 > 96 && twoObjects(from, id)) || (b.x1 - b.x0 > 96 && twoObjects(to, id))) ppu_objSplit++;
  float mx = objMiddle(b, a) - objMiddle(a, b);
  int my = b.y1 - a.y1;
  if(mx < -64 || mx > 64 || my < -64 || my > 64) return;
  *dx = (int) floorf(s * mx + 0.5f);
  *dy = (int) floorf(s * my + 0.5f);
}

static void objEmit(Ppu* b, int* n, const Ppu* src, int i, int dx, int dy) {
  if(*n >= PPU_OBJS) return;
  int o = (*n)++;
  int x = (src->oam[i * 2] & 0xff) | ((src->highOam[i >> 2] >> ((i & 3) * 2)) & 1) << 8;
  int y = src->oam[i * 2] >> 8;
  bool big = (src->highOam[i >> 2] >> ((i & 3) * 2 + 1)) & 1;
  if(!(y >= 224 + 16 && y < 256)) {
    x = (x + dx) & 0x1ff;
    y = (y + dy) & 0xff;
  }
  b->oam[o * 2] = (uint16_t) ((x & 0xff) | y << 8);
  b->oam[o * 2 + 1] = src->oam[i * 2 + 1];
  uint8_t bits = (uint8_t) (3 << ((o & 3) * 2));
  b->highOam[o >> 2] = (uint8_t) ((b->highOam[o >> 2] & ~bits) | ((x >> 8) & 1) << ((o & 3) * 2) | (big ? 2 : 0) << ((o & 3) * 2));
  b->objGround[o] = src->objGround[i];
  b->objFlag[o] = src->objFlag[i];
  b->objIdent[o] = src->objIdent[i];
  b->objAnchorX[o] = src->objAnchorX[i];
  b->objAnchorY[o] = src->objAnchorY[i];
}

// The sprites of the nearer picture (from: the one before, or this one), the objects in
// both moved s of the way toward where they are in the other.
static void mergeObjects(Ppu* b, const Ppu* from, const Ppu* to, float s) {
  int n = 0;
  int dx = 0, dy = 0;
  uint16_t last = 0;
  for(int i = 0; i < ppu_objCount(from); i++) {
    uint16_t id = from->objIdent[i];
    if(id == 0) {
      objEmit(b, &n, from, i, 0, 0);
      continue;
    }
    if(id != last) {
      objMove(from, to, id, s, &dx, &dy);  // nothing when the object isn't in the other picture
      last = id;
    }
    objEmit(b, &n, from, i, dx, dy);
  }
  for(; n < 128; n++) {
    b->oam[n * 2] = 0xf000;
    b->oam[n * 2 + 1] = 0;
    b->highOam[n >> 2] = (uint8_t) (b->highOam[n >> 2] & ~(3 << ((n & 3) * 2)));
    b->objGround[n] = PPU_NO_GROUND;
    b->objFlag[n] = 0;
    b->objIdent[n] = 0;
    b->objAnchorX[n] = b->objAnchorY[n] = 0;
  }
  b->objExtras = (uint8_t) (n - 128);
}

bool ppu_interpCompose(Ppu* ppu, float t) {
  PpuFullView* f = ppu->full;
  if(f == NULL || !f->haveCur || !f->havePrev || f->blend == NULL) return false;
  f->between = t < 0 ? 0 : t > 1 ? 1 : t;
  if(ppu->interpSpans && f->span > 0) t = (f->phase + t) / f->span;
  if(t < 0) t = 0;
  if(t > 1) t = 1;
  // Top Gear 3000: before half way, the picture before, moved on toward this one, with the
  // art and colours it was drawn with; then this picture, moved back.
  bool fromPrev = ppu->interpSpans && t < 0.5f && f->havePicVram[0] && f->havePicVram[1] && !f->twoViews;
  memcpy(f->blend, fromPrev ? f->prev : f->cur, LINE_ROWS * stateSize());
  // The 1-player view's rows above the half go between the two pictures' like the others.
  bool solo = f->soloCur && f->soloPrev;
  int rows = solo ? LINE_ROWS : SCREEN_LINES;
  // A picture drawn as the 1-player view next to one that isn't (the first of a race): its
  // sprites are where that view has them, the other's where the half has them.
  if(f->soloCur != f->soloPrev) return false;
  if(ppu->lineDepths == NULL) {
    blendLerp(f, 0, rows - 1, t, ppu->hudLayer, fromPrev);
    if(ppu->interpSpans) blendPaced(f, f->between, ppu->hudLayer, fromPrev);
  } else {
    blendView(f, VIEW_TOP, VIEW_LINES - 1, t);
    blendView(f, VIEW_STEP + VIEW_TOP, VIEW_STEP + VIEW_LINES - 1, t);
  }
  // Each view has its own objects (in 2 players the race loads the other view's OAM part
  // way down the screen), so an object's movement comes from the objects of its own rows:
  // worked out again wherever the objects change.
  int16_t dx[PPU_OBJS], dy[PPU_OBJS];
  const Ppu* lastC = NULL;
  const Ppu* lastP = NULL;
  for(int y = 0; y < rows; y++) {
    const Ppu* c = rowOf(f->cur, y);
    const Ppu* p = rowOf(f->prev, y);
    if(ppu->interpSpans && !f->twoViews) {
      Ppu* b = blendRow(f, y);
      if(lastC != NULL && sameObjects(c, lastC) && sameObjects(p, lastP) && memcmp(c->oam, lastC->oam, sizeof(c->oam)) == 0 &&
         memcmp(p->oam, lastP->oam, sizeof(p->oam)) == 0) {
        copySprites(b, blendRow(f, y - 1));
        memcpy(b->objAnchorX, blendRow(f, y - 1)->objAnchorX, sizeof(b->objAnchorX));
        memcpy(b->objAnchorY, blendRow(f, y - 1)->objAnchorY, sizeof(b->objAnchorY));
      } else if(fromPrev) {
        mergeObjects(b, p, c, t);
      } else {
        mergeObjects(b, c, p, 1 - t);
      }
      lastC = c;
      lastP = p;
      continue;
    }
    if(lastC == NULL || !sameObjects(c, lastC) || !sameObjects(p, lastP)) {
      blendObjects(c, p, t, dx, dy);
      lastC = c;
      lastP = p;
    }
    moveObjects(blendRow(f, y), dx, dy, ppu->interpSpans);  // Top Gear 3000's grounds are places in its list
  }
  uint8_t* lines = f->lines;
  bool linesSolo = f->solo;
  f->lines = f->blend;
  f->solo = solo;
  f->interpolating = true;
  if(fromPrev) {
    // Drawn with that picture's VRAM; this frame's goes back afterwards.
    useVram(ppu, f, false);
    memcpy(f->picVram[2][0], f->vramTop, sizeof(f->vramTop));
    memcpy(f->picVram[2][1], ppu->vram, sizeof(f->vramLive));
    memcpy(f->vramTop, f->picVram[1][0], sizeof(f->vramTop));
    memcpy(ppu->vram, f->picVram[1][1], sizeof(f->vramLive));
    composeFrame(ppu, f, f->curFlags, f->curMargin);
    memcpy(f->vramTop, f->picVram[2][0], sizeof(f->vramTop));
    memcpy(ppu->vram, f->picVram[2][1], sizeof(f->vramLive));
  } else {
    composeFrame(ppu, f, f->curFlags, f->curMargin);
  }
  f->interpolating = false;
  f->lines = lines;
  f->solo = linesSolo;
  return true;
}

// Draws from the VRAM of the top view (top) or of the end of the frame.
static void useVram(Ppu* ppu, PpuFullView* f, bool top) {
  if(!f->haveVramTop || top == f->vramIsTop) return;
  if(top) {
    memcpy(f->vramLive, ppu->vram, sizeof(f->vramLive));
    memcpy(ppu->vram, f->vramTop, sizeof(f->vramTop));
  } else {
    memcpy(ppu->vram, f->vramLive, sizeof(f->vramLive));
  }
  f->vramIsTop = top;
}

// Redraws the screen from the line states in f->lines.
// A second core draws the bottom half of the full-screen view's lines (each line depends
// only on the state the frame starts from, so the picture is the same either way). It
// works on its own copy of the PPU: everything but the picture buffer, which only the
// lines it draws are copied back from when there is no wide buffer to draw into.
bool ppu_parallel = true;

#ifdef PPU_HELPER
typedef struct Helper {
  pthread_t thread;
  pthread_mutex_t lock;
  pthread_cond_t go, done;
  int state;  // 0 idle, 1 working, 2 done
  bool ok;
  Ppu* ppu;
  PpuFullView* f;
  int first, last, m;
} Helper;
static Helper helper;

static void copyPpu(Ppu* to, const Ppu* from) {
  size_t a = offsetof(Ppu, pixelBuffer), b = a + sizeof(from->pixelBuffer);
  memcpy(to, from, a);
  memcpy((uint8_t*) to + b, (const uint8_t*) from + b, sizeof(Ppu) - b);
}

static void composeLine(Ppu* ppu, PpuFullView* f, int y);

static void helperLines(Ppu* ppu, PpuFullView* f, int first, int last, int m) {
  for(int y = first; y < last; y++) {
    ppu->lineOut = m > 0 ? ppu->wideBuffer + (size_t) y * (256 + 2 * m) : NULL;
    composeLine(ppu, f, y);
  }
}

static void* helperMain(void* arg) {
  (void) arg;
  pthread_mutex_lock(&helper.lock);
  for(;;) {
    while(helper.state != 1) pthread_cond_wait(&helper.go, &helper.lock);
    pthread_mutex_unlock(&helper.lock);
    helperLines(helper.ppu, helper.f, helper.first, helper.last, helper.m);
    pthread_mutex_lock(&helper.lock);
    helper.state = 2;
    pthread_cond_signal(&helper.done);
  }
  return NULL;
}

static bool helperStart(void) {
  if(helper.ok) return true;
  helper.ppu = calloc(1, sizeof(Ppu));  // zeroed: fields added later rely on it
  if(helper.ppu == NULL) return false;
  pthread_mutex_init(&helper.lock, NULL);
  pthread_cond_init(&helper.go, NULL);
  pthread_cond_init(&helper.done, NULL);
  if(pthread_create(&helper.thread, NULL, helperMain, NULL) != 0) {
    free(helper.ppu);
    helper.ppu = NULL;
    return false;
  }
  helper.ok = true;
  return true;
}
#endif

// The full-screen view's lines, on two cores when it can.
static void composeFullLines(Ppu* ppu, PpuFullView* f, int m) {
#ifdef PPU_HELPER
  if(ppu_parallel && helperStart()) {
    int split = SCREEN_LINES / 2;
    copyPpu(helper.ppu, ppu);
    pthread_mutex_lock(&helper.lock);
    helper.f = f;
    helper.first = split;
    helper.last = SCREEN_LINES;
    helper.m = m;
    helper.state = 1;
    pthread_cond_signal(&helper.go);
    pthread_mutex_unlock(&helper.lock);
    helperLines(ppu, f, 0, split, m);
    pthread_mutex_lock(&helper.lock);
    while(helper.state != 2) pthread_cond_wait(&helper.done, &helper.lock);
    helper.state = 0;
    pthread_mutex_unlock(&helper.lock);
    if(m == 0) {
      for(int y = split; y < SCREEN_LINES; y++) {
        size_t row = (size_t) (y + (ppu->evenFrame ? 0 : 239)) * 2048;
        memcpy(ppu->pixelBuffer + row, helper.ppu->pixelBuffer + row, 2048);
      }
    }
    // What the last line left behind, as if this core had drawn it.
    copyPpu(ppu, helper.ppu);
    return;
  }
#endif
  for(int y = 0; y < SCREEN_LINES; y++) {
    ppu->lineOut = m > 0 ? ppu->wideBuffer + (size_t) y * (256 + 2 * m) : NULL;
    composeLine(ppu, f, y);
  }
}

// PPU_SOLO: the other player's view, as the game draws it but without its HUD (too small to
// read there), for a little window over this player's.
static void composeInset(Ppu* ppu, PpuFullView* f, uint8_t flags) {
  bool bottom = !(flags & PPU_SOLO_BOTTOM);
  bool pit = flags & (bottom ? PPU_PIT_BOTTOM : PPU_PIT_TOP);
  if(ppu->insetBuffer == NULL) ppu->insetBuffer = calloc((size_t) PPU_INSET_W * PPU_INSET_H, sizeof(uint32_t));
  if(ppu->insetBuffer == NULL) return;
  useVram(ppu, f, !bottom);
  ppu->lineLeft = 0;
  ppu->lineRight = PPU_INSET_W;
  ppu->hudMargin = 0;
  ppu->hudLine = NULL;
  memset(ppu->objShift, 0, sizeof(ppu->objShift));
  for(int k = 0; k < PPU_INSET_H; k++) {
    int row = (bottom ? VIEW_STEP : 0) + VIEW_TOP + k;
    loadState(ppu, lineState(f, row));
    memset(ppu->objHudDx, 0, sizeof(ppu->objHudDx));
    if(!pit && ppu->hudStay) {
      // Top Gear 2 draws the player's car in the HUD layer: that part of it stays.
      static int32_t car[PPU_LINE_BUF];
      for(int x = 0; x < PPU_LINE_BUF; x++) car[x] = -1;
      if(k >= 44) for(int x = 68; x < 188; x++) car[PPU_OBJX(x)] = row << 9 | x | ppu_hudWindows(ppu, x);
      f->hudH[row] = ppu->bgLayer[ppu->hudLayer].hScroll;
      f->hudV[row] = ppu->bgLayer[ppu->hudLayer].vScroll;
      ppu->hudLine = car;
      ppu->hudRowH = f->hudH;
      ppu->hudRowV = f->hudV;
    }
    if(!pit) {
      if(!ppu->hudStay) ppu->layer[ppu->hudLayer].mainScreenEnabled = ppu->layer[ppu->hudLayer].subScreenEnabled = false;
      for(int i = 0; i < 128; i++)
        if(ppu->objGround[i] == PPU_NO_GROUND) ppu->oam[i * 2] = (uint16_t) ((ppu->oam[i * 2] & 0xff) | 0xf000);
    }
    ppu->lineOut = ppu->insetBuffer + (size_t) k * PPU_INSET_W;
    ppu_runLine(ppu, row + 1);
    ppu->hudLine = NULL;
  }
  ppu->lineOut = NULL;
  ppu->insetShown = true;
}

// PPU_SOLO in the pits: the rows of the player's half, moved to the middle of the screen.
static void centreHalf(Ppu* ppu, bool bottom, int m) {
  static uint8_t half[VIEW_STEP][2048];
  size_t bytes = m > 0 ? (size_t) (256 + 2 * m) * 4 : 2048;
  uint8_t* first = m > 0 ? (uint8_t*) ppu->wideBuffer : ppu->pixelBuffer + (ppu->evenFrame ? 0 : 239 * 2048);
  int gap = (SCREEN_LINES - VIEW_STEP) / 2;
  for(int y = 0; y < VIEW_STEP; y++) memcpy(half[y], first + (size_t) (y + (bottom ? VIEW_STEP : 0)) * bytes, bytes);
  for(int y = 0; y < SCREEN_LINES; y++) {
    uint8_t* row = first + (size_t) y * bytes;
    if(y >= gap && y < gap + VIEW_STEP) memcpy(row, half[y - gap], bytes);
    else memset(row, 0, bytes);
  }
}

// Smoothed hills: a BG layer's row of art on screen row r, as the game drew it.
static int bgRow(PpuFullView* f, int l, int r) {
  return (asPpu(lineState(f, r))->bgLayer[l].vScroll + r + 1) & 0x3ff;
}

// Whether row r's backgrounds (but the HUD's) are scrolled differently from the row above:
// every row of the road is, the sky and scenery above it are drawn as they are.
static bool tallScrollChanges(Ppu* ppu, PpuFullView* f, int r) {
  const Ppu* a = asPpu(lineState(f, r - 1));
  const Ppu* b = asPpu(lineState(f, r));
  for(int l = 0; l < 3; l++) {
    if(l == ppu->hudLayer) continue;
    if(a->bgLayer[l].hScroll != b->bgLayer[l].hScroll || a->bgLayer[l].vScroll != b->bgLayer[l].vScroll) return true;
  }
  return false;
}

// Smoothed hills: the sky's lower edge, or 0 if there is none. The game
// draws the sky by showing one row of a background's art again and again (its colours
// change by line); the edge is the first row, from TALL_SKY_FIRST down, where such a
// background shows another row. Backgrounds drawn as they are up there don't count.
static int tallSkyEdge(Ppu* ppu, PpuFullView* f) {
  bool sky[3];
  bool any = false;
  for(int l = 0; l < 3; l++) {
    int r = bgRow(f, l, TALL_SKY_FIRST);
    sky[l] = l != ppu->hudLayer && bgRow(f, l, TALL_SKY_FIRST + 1) == r && bgRow(f, l, TALL_SKY_FIRST + 2) == r;
    any = any || sky[l];
  }
  if(!any) return 0;
  for(int r = TALL_SKY_FIRST + 3; r < SCREEN_LINES; r++) {
    for(int l = 0; l < 3; l++) {
      if(sky[l] && bgRow(f, l, r) != bgRow(f, l, r - 1)) return r;
    }
  }
  return 0;
}

// Smoothed hills (Top Gear 2 and 3000's 1-player race): see the top of the file.
static void composeHills(Ppu* ppu, PpuFullView* f, int m) {
  int last = SCREEN_LINES - 1;
  // The horizon: the road is the rows up from the bottom that each scroll differently
  // (a row or two the same doesn't end it; nor do the last few rows, which Top Gear 3000
  // scrolls as the one above).
  int h = last, same = 0;
  bool found = false;
  for(int r = last; r > 0; r--) {
    if(tallScrollChanges(ppu, f, r)) {
      found = true;
      same = 0;
      h = r;
    } else if(found && ++same == 3) {
      break;
    }
  }
  int edge = tallSkyEdge(ppu, f);
  if(f->interpolating) {
    // In between, rows that jump (the horizon's) are one frame's or the other's (blendLerp), and
    // those beside it are blended: looked for there, the edge would be a row or two off.
    int shown = f->between < 0.5f;
    edge = f->tallEdge[shown];
    h = f->tallRoad[shown];
  } else {
    f->tallEdge[1] = f->haveTallCam ? f->tallEdge[0] : edge;
    f->tallRoad[1] = f->haveTallCam ? f->tallRoad[0] : h;
    f->tallEdge[0] = edge;
    f->tallRoad[0] = h;
  }
  f->tall = true;
  f->tallH = h;
  f->tallS = 1.0f;
  f->tallA = ppu->tallAnchor;
  f->tallD0 = (float) (ppu->tallAnchor - ppu->tallRow);
  f->tallOutH = 0;
  float raw = tallMap(f, (float) h);
  {
    // The horizon the road finds above jumps between a crest and the
    // road beyond it, and rain or snow (no scenery) can take it to the top: the camera
    // follows the sky's lower edge instead, the first row down from the top where the
    // backgrounds stop repeating one row of sky. The near road (from the car up to where
    // level road starts, or to the horizon if nearer) is drawn taller or shorter, from
    // half to twice its usual height, so that edge goes where the smoothed camera has it;
    // the far road, the scenery and the sky move with it.
    float d = f->tallA - h;
    float near = d > f->tallD0 ? f->tallD0 : d;  // rows of road the height change applies to
    float sc = f->haveTallCam ? f->tallCamS : 1;
    if(edge > 0 && near >= 8 && (!f->haveTallCam || abs(edge - f->tallCamH) <= TALL_CAM_JUMP)) {
      if(!f->haveTallCam) f->tallCamLevel = (float) edge;
      // Its place on level ground: where it has been on average lately.
      if(!f->interpolating) f->tallCamLevel += (edge - f->tallCamLevel) * TALL_CAM_LEVEL;
      float c = smoothCam(f, f->tallCam, &f->haveTallCam, f->tallCamLevel, (float) edge);
      if(c > edge + TALL_CAM_GAP) c = (float) (edge + TALL_CAM_GAP);  // little sky to make up above the game's
      sc = 1 - (c - edge) / near;
      if(sc < 0.5f) sc = 0.5f;
      if(sc > 2.0f) sc = 2.0f;
      if(!f->interpolating) {
        f->tallCamH = edge;
        f->tallCamS = sc;
      }
    }
    f->tallS = sc;
    raw = tallMap(f, (float) h);
  }
  f->tallOutH = (int) floorf(raw + 0.5f);
  // In between, the scenery and the objects are part way from the last frame's place to this
  // one's, so what moves them is too: worked out from the edge at that same point.
  float away = f->interpolating ? lerpf((float) f->tallEdge[1], (float) f->tallEdge[0], f->between) - edge : 0;
  if(away < -16 || away > 16) away = 0;
  int skyMove = (int) floorf(raw - h - away + 0.5f);
  f->off = 0;
  // The HUD keeps its place (widescreen moves its sides out).
  useVram(ppu, f, true);
  layoutHud(ppu, f, 0, VIEW_STEP - 1, m, false, 0);
  useVram(ppu, f, false);
  layoutHud(ppu, f, VIEW_STEP, last, m, false, 1);
  // Where each object's sprites move: with the line it stands on. Top Gear 3000 gives its
  // objects their place in its list: the line is the bottom of that object's lowest sprite.
  int16_t shift[PPU_OBJS];
  float roadS = f->tallS;
  {
    if(f->tallA - h >= 8) f->tallS += away / (f->tallA - h > f->tallD0 ? f->tallD0 : f->tallA - h);
    f->tallOutH = h + skyMove;
    loadState(ppu, lineState(f, last));
    const Ppu* s = ppu;
    int count = ppu_objCount(s);
    int ground[PPU_OBJS];
    for(int i = 0; i < PPU_OBJS; i++) {
      ground[i] = PPU_NO_GROUND;
      int g = s->objGround[i];
      if(i >= count || g == PPU_NO_GROUND) continue;
      if(!ppu->objGroundOrder) {
        ground[i] = g;
        continue;
      }
      int oy = s->oam[i * 2] >> 8;
      if(oy >= 224) oy -= 256;
      ground[i] = oy + ppu_objSize(ppu, i);
    }
    if(ppu->objGroundOrder) {
      // Behind a hill, the object's part below the crest is covered: a cover sprite (behind
      // the backgrounds, priority 0) earlier in the list hides it, and the road shows
      // there. Such an object is seen over the crest, so it moves with the cover's top.
      int low[PPU_OBJS];
      for(int i = 0; i < PPU_OBJS; i++) {
        low[i] = ground[i];
        if(ground[i] == PPU_NO_GROUND) continue;
        int cover = PPU_NO_GROUND;
        for(int j = 0; j < count; j++) {
          if(ground[j] == PPU_NO_GROUND || s->objGround[j] != s->objGround[i]) continue;
          if(ground[j] > low[i]) low[i] = ground[j];
          if(((s->oam[j * 2 + 1] >> 12) & 3) == 0) {
            int top = ground[j] - ppu_objSize(ppu, j);
            if(cover == PPU_NO_GROUND || top < cover) cover = top;
          }
        }
        if(cover != PPU_NO_GROUND) low[i] = cover;
      }
      memcpy(ground, low, sizeof(ground));
      // A floating object (a pickup bobbing over the road) stands where its shadow, the
      // next object in the list, does: its own lowest line is in the air.
      for(int i = 0; i < count; i++) {
        if(ground[i] == PPU_NO_GROUND || !(s->objFlag[i] & PPU_OBJ_LIFTED)) continue;
        for(int j = 0; j < count; j++) {
          if(ground[j] != PPU_NO_GROUND && s->objGround[j] == s->objGround[i] - 1 && !(s->objFlag[j] & PPU_OBJ_LIFTED)) {
            low[i] = ground[j];
            break;
          }
        }
      }
      memcpy(ground, low, sizeof(ground));
    }
    for(int i = 0; i < PPU_OBJS; i++) {
      if(ground[i] == PPU_NO_GROUND) shift[i] = PPU_NO_GROUND;
      else shift[i] = (int16_t) ((int) floorf(tallMap(f, (float) ground[i]) + 0.5f) - ground[i]);
    }
  }
  f->tallS = roadS;
  f->tallOutH = (int) floorf(raw + 0.5f);
  ppu->lineLeft = (int16_t) -m;
  ppu->lineRight = (int16_t) (256 + m);
  ppu->hudMargin = (int16_t) m;
  for(int y = 0; y <= last; y++) {
    ppu->lineOut = m > 0 ? ppu->wideBuffer + (size_t) y * (256 + 2 * m) : NULL;
    bool road = y >= f->tallOutH;
    float src = road ? tallUnmap(f, y) : (float) (y - skyMove < h ? y - skyMove : h - 1);
    int a = (int) floorf(src);
    float t = src - a;
    // The sky can be moved down: rows above the game's first one (Top Gear 3000 starts with a
    // black edge, which stays where it is).
    int first = ppu->viewLow && y >= TALL_SKY_FIRST ? TALL_SKY_FIRST : 0;
    if(ppu->viewLow && y < TALL_SKY_FIRST) a = y, t = 0;
    int above = a < first ? a - first : 0;
    if(above) a = first, t = 0;
    if(a >= last) a = last, t = 0;
    int use = road && t >= 0.5f ? a + 1 : a;
    useVram(ppu, f, use < VIEW_STEP);
    loadState(ppu, lineState(f, use));
    // The backgrounds show the source row; on the road, its art row and curve go between
    // the two rows it falls between, so a taller road gets new detail.
    for(int l = 0; l < 3; l++) {
      if(l == ppu->hudLayer) continue;
      BgLayer* bg = &ppu->bgLayer[l];
      int row = bgRow(f, l, use);
      // Above the game's top row each background carries on as it goes there: the sky's
      // one row again, art drawn as it is (rain, snow) further up. Art that starts at the top
      // row of its map (Top Gear 2's) would go on with the bottom of the map (grass, clouds):
      // its top rows again instead, upside down.
      if(above) {
        int r0 = bgRow(f, l, first), d = bgRow(f, l, first + 1) - r0;
        row = r0 + d * above;
        if(row < 0 || row > 0x3ff) row = r0 - d * (above + 1);
      }
      if(road && t > 0) {
        int ra = bgRow(f, l, a), rb = bgRow(f, l, a + 1);
        int d = wrap10(rb - ra);
        if(d >= -16 && d <= 16) {
          row = ra + (int) floorf(d * t + 0.5f);
          int ha = asPpu(lineState(f, a))->bgLayer[l].hScroll, hb = asPpu(lineState(f, a + 1))->bgLayer[l].hScroll;
          bg->hScroll = (uint16_t) ((ha + (int) floorf(wrap10(hb - ha) * t + 0.5f)) & 0x3ff);
        }
      }
      bg->vScroll = (uint16_t) ((row - (y + 1)) & 0x3ff);
    }
    setHudLine(ppu, f, y, y >= VIEW_STEP);
    for(int i = 0; i < ppu_objCount(ppu); i++) {
      int oy = ppu->oam[i * 2] >> 8;
      int sh;
      if(shift[i] != PPU_NO_GROUND && (ppu->objFlag[i] & PPU_OBJ_FLAT)) {
        // Lying flat on the road: stretched with it, each line showing the object's
        // line as the road's source row has it.
        sh = y - use;
        if(oy >= 224) oy -= 256;
      } else if(shift[i] != PPU_NO_GROUND) {
        sh = shift[i];
        if(oy >= 224) oy -= 256;  // partly above the top
      } else if(oy < 224 && i < 128) {
        sh = f->objDy[y >= VIEW_STEP][i];
      } else {
        sh = 0;
      }
      ppu->objShift[i] = (int16_t) sh;
      if(sh) {
        int ny = oy + sh;
        ppu->oam[i * 2] = (uint16_t) ((ppu->oam[i * 2] & 0xff) | ((ny < 224 ? ny & 0xff : 0xf0) << 8));
      }
    }
    ppu_runLine(ppu, y + 1);
    ppu->hudLine = NULL;
  }
  f->tall = false;
  ppu->lineLeft = 0;
  ppu->lineRight = 256;
  ppu->hudMargin = 0;
  ppu->lineOut = NULL;
}

static void composeFrame(Ppu* ppu, PpuFullView* f, uint8_t flags, int m) {
  bool side = (flags & PPU_SIDE_BY_SIDE) && m > 0;
  bool full = (flags & PPU_FULL_VIEW) || side;
  bool solo = flags & PPU_SOLO, bottom = flags & PPU_SOLO_BOTTOM;
  memcpy(f->live, (uint8_t*) ppu + stateStart(), stateSize());
  ppu->fullComposing = true;
  if((flags & (PPU_HILLS | PPU_SOLO)) == PPU_HILLS && ppu->tallRow > 0 && !full) {
    composeHills(ppu, f, m);
    ppu->fullComposing = false;
    useVram(ppu, f, false);
    loadState(ppu, f->live);
    return;
  }
  if(solo && ppu->soloInset) composeInset(ppu, f, flags);
  if(side) {
    // Each view full height in half the width, showing the middle of its picture, with its
    // HUD's sides moved in to its edges.
    int w = 256 + 2 * m, half = w / 2;
    ppu->lineLeft = (int16_t) (128 - half / 2);
    ppu->lineRight = (int16_t) (ppu->lineLeft + half);
    ppu->hudMargin = (int16_t) (half / 2 - 128);
    for(int v = 0; v < 2; v++) {
      useVram(ppu, f, v == 0);
      setView(ppu, f, v * VIEW_STEP);
      layoutHud(ppu, f, v * VIEW_STEP + VIEW_TOP, v * VIEW_STEP + VIEW_LINES - 1, ppu->hudMargin, true, v);
      for(int y = 0; y < SCREEN_LINES; y++) {
        ppu->lineOut = ppu->wideBuffer + (size_t) y * w + v * (w - half);
        composeLine(ppu, f, y);
      }
    }
    for(int y = 0; y < SCREEN_LINES; y++) {  // a dark line between them
      uint32_t* out = ppu->wideBuffer + (size_t) y * w;
      out[half - 1] = out[w - half] = 0;
    }
    f->off = 0;
    useVram(ppu, f, false);
    ppu->fullComposing = false;
    ppu->lineLeft = 0;
    ppu->lineRight = 256;
    ppu->hudMargin = 0;
    ppu->lineOut = NULL;
    loadState(ppu, f->live);
    return;
  }
  if(full) {
    int off = bottom ? VIEW_STEP : 0;
    useVram(ppu, f, !bottom);
    setView(ppu, f, off);
    layoutHud(ppu, f, off + VIEW_TOP, off + VIEW_LINES - 1, m, true, bottom);
  } else if(m > 0) {
    useVram(ppu, f, true);
    layoutHud(ppu, f, 0, VIEW_STEP - 1, m, false, 0);
    useVram(ppu, f, false);
    layoutHud(ppu, f, VIEW_STEP, SCREEN_LINES - 1, m, false, 1);
  }
  ppu->lineLeft = (int16_t) -m;
  ppu->lineRight = (int16_t) (256 + m);
  ppu->hudMargin = (int16_t) m;
  if(full) {
    composeFullLines(ppu, f, m);
    f->off = 0;
  } else for(int y = 0; y < SCREEN_LINES; y++) {
    ppu->lineOut = m > 0 ? ppu->wideBuffer + (size_t) y * (256 + 2 * m) : NULL;
    useVram(ppu, f, y < VIEW_STEP);
    {
      loadState(ppu, lineState(f, y));
      memset(ppu->objShift, 0, sizeof(ppu->objShift));
      if(m > 0) setHudLine(ppu, f, y, y >= VIEW_STEP);
      ppu_runLine(ppu, y + 1);
      if(m > 0 && (flags & (y < VIEW_STEP ? PPU_PIT_TOP : PPU_PIT_BOTTOM))) {
        // The pit scene is scrolled art (the car too): past its sides there is only the HUD.
        uint32_t* out = ppu->lineOut;
        for(int x = -m; x < 256 + m; x++) {
          if(x == 0) x = 256;
          if(ppu->hudLine[PPU_OBJX(x)] < 0) out[x + m] = 0;
        }
      }
      ppu->hudLine = NULL;
    }
  }
  if(solo && !full) centreHalf(ppu, bottom, m);
  ppu->fullComposing = false;
  ppu->lineLeft = 0;
  ppu->lineRight = 256;
  ppu->hudMargin = 0;
  ppu->lineOut = NULL;
  useVram(ppu, f, false);
  loadState(ppu, f->live);
}

// A row of the 1-player view: the half's top row p with that row's scroll, colours and
// BGMODE. Above the first split, the frame's first: BGMODE 9, and the colours the frame
// starts with (as the screen's first row has them: top).
static void soloRow(Ppu* p, const PpuSoloRow* r, const Ppu* top) {
  for(int l = 0; l < 2; l++) {
    p->bgLayer[l].hScroll = r->h[l] & 0x3ff;
    p->bgLayer[l].vScroll = r->v[l] & 0x3ff;
  }
  for(int i = 0; i < 4; i++) {
    p->cgram[0x21 + i] = r->have & PPU_SOLO_FAR ? r->farColour[i] : top->cgram[0x21 + i];
    p->cgram[0x31 + i] = r->have & PPU_SOLO_NEAR ? r->nearColour[i] : top->cgram[0x31 + i];
  }
  uint8_t mode = r->have & PPU_SOLO_MODE ? r->mode : 0x09;
  p->mode = mode & 7;
  p->bg3priority = mode & 8;
  for(int l = 0; l < 4; l++) p->bgLayer[l].bigTiles = mode & (0x10 << l);
}

// The scroll of a half's rows (soloRows), as the 1-player view's rows 116 on would have it:
// o is the half's first row less VIEW_TOP.
static const uint16_t* halfScroll(PpuFullView* f, int o) {
  static uint16_t half[104 * 4];
  for(int k = 0; k < 104; k++) {
    const Ppu* p = asPpu(lineState(f, o + VIEW_TOP + k));
    for(int l = 0; l < 2; l++) half[k * 4 + l * 2] = p->bgLayer[l].hScroll, half[k * 4 + l * 2 + 1] = (uint16_t) ((p->bgLayer[l].vScroll + o - VIEW_STEP) & 0x3ff);
  }
  return half;
}

// The PPU's object fields from a 1-player view's sprites.
static void copyObjs(Ppu* p, const PpuSoloObjs* objs) {
  memcpy(p->oam, objs->oam, sizeof(p->oam));
  memcpy(p->highOam, objs->highOam, sizeof(p->highOam));
  memcpy(p->objGround, objs->objGround, sizeof(p->objGround));
  memcpy(p->objFlag, objs->objFlag, sizeof(p->objFlag));
  memcpy(p->objIdent, objs->objIdent, sizeof(p->objIdent));
  memcpy(p->objAnchorX, objs->objAnchorX, sizeof(p->objAnchorX));
  memcpy(p->objAnchorY, objs->objAnchorY, sizeof(p->objAnchorY));
  p->objExtras = objs->objExtras;
}

// A row's register writes, each window edge at its wide place as the game marked it.
static void solo2Writes(Ppu* ppu, const PpuSoloRow* row) {
  for(int k = 0; k < row->writes; k++) {
    uint8_t a = row->wAdr[k];
    ppu_write(ppu, a, row->wVal[k]);
    int16_t wide = row->wWide[k];
    if(wide == PPU_SOLO_NO_WIDE) continue;
    if(a == 0x26) ppu->window1leftW = wide;
    else if(a == 0x27) ppu->window1rightW = wide;
    else if(a == 0x28) ppu->window2leftW = wide;
    else if(a == 0x29) ppu->window2rightW = wide;
  }
}
static bool soloChecking(void) {
  static int on = -1;
  if(on < 0) on = getenv("TG_SOLO_CHECK") != NULL;
  return on;
}

// Top Gear 2, PPU_SOLO: the 1-player view, every row from the register writes soloRows gives,
// made on the half's top row (its colours, layers and VRAM). The rows above the half are
// kept after the screen's rows; the half's own rows (the view's rows 120 on) take the
// view's rows in their place. All through the view, the view's sprite list.
static void fillSolo2(Ppu* ppu, PpuFullView* f, uint8_t flags) {
  int player = flags & PPU_SOLO_BOTTOM ? 2 : 1, o = player == 2 ? VIEW_STEP : 0;
  static PpuSoloRow rows[SCREEN_LINES];
  static PpuSoloObjs objs;
  if(!ppu->soloRows(NULL, asPpu(lineState(f, o + VIEW_TOP))->oam, player, rows, &objs)) return;
  for(int y = 0; y < SCREEN_LINES; y++) if(!rows[y].used) return;
  if(ppu->objFlags == NULL) memset(objs.objFlag, 0, sizeof(objs.objFlag));
  if(ppu->objIdents == NULL) {
    memset(objs.objIdent, 0, sizeof(objs.objIdent));
    memset(objs.objAnchorX, 0, sizeof(objs.objAnchorX));
    memset(objs.objAnchorY, 0, sizeof(objs.objAnchorY));
  }
  memcpy(f->live, (uint8_t*) ppu + stateStart(), stateSize());
  loadState(ppu, lineState(f, o + VIEW_TOP));
  copyObjs(ppu, &objs);
  for(int k = 0; k < objs.writes; k++) ppu_write(ppu, objs.wAdr[k], objs.wVal[k]);
  for(int y = 0; y < SCREEN_LINES; y++) {
    solo2Writes(ppu, &rows[y]);
    memcpy(solo2Row(f, o, y), (uint8_t*) ppu + stateStart(), stateSize());
  }
  loadState(ppu, f->live);
  f->solo = true;
  f->soloShift = SOLO_ROWS;
  if(soloChecking()) {  // TG_SOLO_CHECK in a 2-player race: how many pictures were drawn as the 1-player view
    static int drawn;
    if(++drawn % 500 == 0) fprintf(stderr, "solo drawn: %d\n", drawn);
  }
}

// TG_SOLO_CHECK (a test, tools/tg2_solo_view.py): in a 1-player Top Gear 2 race, the frame
// against the rows and sprites soloRows gives for it, made from the game's state as for the
// 1-player view of a 2-player race (port2/solo_view.c). Each line's PPU state, wide window
// edges included, and the sprite list must be the game's. Counts are printed to stderr.
static void soloCheck(Ppu* ppu, PpuFullView* f) {
  static PpuSoloRow rows[SCREEN_LINES];
  static PpuSoloObjs objs;
  static int frames, missed, badFrames, badLines, badObjs;
  frames++;
  if(!ppu->soloRows(NULL, asPpu(lineState(f, 0))->oam, 1, rows, &objs)) missed++;
  else {
    bool bad = memcmp(asPpu(lineState(f, 0))->oam, objs.oam, 256 * sizeof(uint16_t)) != 0;
    badObjs += bad;
    memcpy(f->live, (uint8_t*) ppu + stateStart(), stateSize());
    loadState(ppu, lineState(f, 0));
    for(int k = 0; k < objs.writes; k++) ppu_write(ppu, objs.wAdr[k], objs.wVal[k]);
    for(int y = 0; y < SCREEN_LINES; y++) {
      solo2Writes(ppu, &rows[y]);
      const Ppu* h = asPpu(lineState(f, y));
      ppu->timeOver = h->timeOver, ppu->rangeOver = h->rangeOver;  // what drawing the lines above found
      bool line = memcmp((const uint8_t*) h + stateStart(), (uint8_t*) ppu + stateStart(), stateSize()) != 0 ||
                  h->window1leftW != ppu->window1leftW || h->window1rightW != ppu->window1rightW ||
                  h->window2leftW != ppu->window2leftW || h->window2rightW != ppu->window2rightW;
      badLines += line;
      bad |= line;
    }
    loadState(ppu, f->live);
    badFrames += bad;
  }
  if(frames % 500 == 0) fprintf(stderr, "solo check: frames %d missed %d bad %d (lines %d, sprite lists %d)\n", frames, missed, badFrames, badLines, badObjs);
}

// viewLow with PPU_SOLO: the 1-player view's rows above the half, after the screen's rows.
// Each is the half's top row with the scroll, road colours and BGMODE of that row of the
// 1-player view; the hills' h is the half's own where it shows hills.
static void fillSolo(Ppu* ppu, PpuFullView* f, uint8_t flags) {
  f->solo = false;
  f->soloShift = 0;
  if(ppu->soloKind == 2 && (flags & PPU_SOLO) && ppu->soloRows != NULL) {
    fillSolo2(ppu, f, flags);
    return;
  }
  if(!ppu->viewLow || !(flags & PPU_SOLO) || ppu->soloRows == NULL) return;
  int player = flags & PPU_SOLO_BOTTOM ? 2 : 1, o = player == 2 ? VIEW_STEP : 0;
  static PpuSoloRow rows[SCREEN_LINES];
  static PpuSoloObjs objs;
  if(!ppu->soloRows(halfScroll(f, o), asPpu(lineState(f, o + VIEW_TOP))->oam, player, rows, &objs)) return;
  for(int y = VIEW_TOP; y < SOLO_ROWS; y++) if(!rows[y].used) return;
  for(int l = 0; l < 2; l++) {
    for(int y = SOLO_ROWS; y < VIEW_STEP + VIEW_LINES; y++) {
      if(!(rows[y].hills & (1 << l))) continue;
      uint16_t h = asPpu(lineState(f, y - VIEW_STEP + o))->bgLayer[l].hScroll;
      for(int k = 0; k < SOLO_ROWS; k++) if(rows[k].hills & (1 << l)) rows[k].h[l] = h;
      break;
    }
  }
  for(int y = VIEW_TOP; y < SOLO_ROWS; y++) {
    uint8_t* dst = f->lines + (size_t) (SCREEN_LINES + y) * stateSize();
    memcpy(dst, lineState(f, o + VIEW_TOP), stateSize());
    Ppu* p = (Ppu*) (dst - stateStart());
    soloRow(p, &rows[y], asPpu(lineState(f, 0)));
  }
  // The view's sprites, the half's rows' too: the 1-player view's list, its objects whole
  // and where that view has them (composeLowLine doesn't move them down).
  if(ppu->objFlags == NULL) memset(objs.objFlag, 0, sizeof(objs.objFlag));
  if(ppu->objIdents == NULL) {
    memset(objs.objIdent, 0, sizeof(objs.objIdent));
    memset(objs.objAnchorX, 0, sizeof(objs.objAnchorX));
    memset(objs.objAnchorY, 0, sizeof(objs.objAnchorY));
  }
  if(ppu->objExtra == NULL) {
    for(int i = 128; i < PPU_OBJS; i++) objs.oam[i * 2] = 0xe0e0, objs.oam[i * 2 + 1] = 0, objs.objGround[i] = PPU_NO_GROUND;
    memset(objs.highOam + 0x20, 0, sizeof(objs.highOam) - 0x20);
    objs.objExtras = 0;
  }
  for(int k = 0; k < SOLO_ROWS + VIEW_LINES - VIEW_TOP; k++) {
    int row = k < SOLO_ROWS ? SCREEN_LINES + k : o + k - SOLO_ROWS + VIEW_TOP;
    if(k < VIEW_TOP) continue;
    Ppu* p = (Ppu*) (f->lines + (size_t) row * stateSize() - stateStart());
    memcpy(p->oam, objs.oam, sizeof(p->oam));
    memcpy(p->highOam, objs.highOam, sizeof(p->highOam));
    memcpy(p->objGround, objs.objGround, sizeof(p->objGround));
    memcpy(p->objFlag, objs.objFlag, sizeof(p->objFlag));
    memcpy(p->objIdent, objs.objIdent, sizeof(p->objIdent));
    memcpy(p->objAnchorX, objs.objAnchorX, sizeof(p->objAnchorX));
    memcpy(p->objAnchorY, objs.objAnchorY, sizeof(p->objAnchorY));
    p->objExtras = objs.objExtras;
  }
  f->solo = true;
}

void ppu_fullCompose(Ppu* ppu) {
  PpuFullView* f = ppu->full;
  uint8_t flags = ppu->fullArmed;
  ppu->fullArmed = *ppu->raceFrame;
  *ppu->raceFrame = 0;
  ppu->insetShown = false;
  int m = ppu->wideMargin;
  if(m > PPU_WIDE_MAX) m = PPU_WIDE_MAX;
  if(m > 0 && ppu->wideBuffer == NULL) {
    ppu->wideBuffer = calloc((size_t) PPU_LINE_BUF * SCREEN_LINES, sizeof(uint32_t));
    if(ppu->wideBuffer == NULL) return;
  }
  bool all = f != NULL && (flags & PPU_RACE_FRAME);
  int need = (flags & PPU_FULL_VIEW) && !(flags & PPU_SOLO) && m == 0 ? VIEW_LINES : SCREEN_LINES;
  for(int i = 0; all && i < need; i++) all = f->got[i];
  bool got[SCREEN_LINES] = {false};
  if(f != NULL) {
    memcpy(got, f->got, sizeof(got));
    memset(f->got, 0, sizeof(f->got));
  }
  if(!all && ppu->fullSkipDraw && f != NULL && (flags & PPU_RACE_FRAME)) {
    // This frame's lines were left undrawn, but it can't be redrawn: draw the lines that
    // were kept as they were.
    memcpy(f->live, (uint8_t*) ppu + stateStart(), stateSize());
    ppu->fullComposing = true;
    for(int y = 0; y < SCREEN_LINES; y++) {
      if(!got[y]) continue;
      loadState(ppu, lineState(f, y));
      ppu_runLine(ppu, y + 1);
    }
    ppu->fullComposing = false;
    loadState(ppu, f->live);
  }
  ppu->fullSkipDraw = all;
  ppu->fullShown = all ? flags : 0;
  if(!all) {
    if(f != NULL) {
      f->haveCur = f->havePrev = false;
      f->haveLive[1] = false;
      // Camera smoothing starts afresh after a while away from the race (not for a frame or
      // two the game skips).
      if(f->camIdle < 30) f->camIdle++;
      else f->haveCam[0] = f->haveCam[1] = f->haveTallCam = f->skySeen[0] = f->skySeen[1] = f->haveSkyColour[0] = f->haveSkyColour[1] = f->haveGap[0] = f->haveGap[1] = false;
    }
    if(m > 0) pillarbox(ppu);
    return;
  }
  f->camIdle = 0;
  if(ppu->soloKind == 2 && ppu->soloRows && !(flags & PPU_SOLO) && soloChecking()) soloCheck(ppu, f);
  fillSolo(ppu, f, flags);
  if(ppu->interp) keepFrame(ppu, f, flags, m);
  composeFrame(ppu, f, flags, m);
}

// Debugging: each line's layer setup in the last race frame (env TG_PPU_DUMP).
void ppu_fullDump(Ppu* ppu, FILE* out) {
  PpuFullView* f = ppu->full;
  if(f == NULL) return;
  for(int y = 0; y < SCREEN_LINES; y++) {
    const Ppu* p = asPpu(lineState(f, y));
    fprintf(out, "%3d m%d main", y, p->mode);
    for(int l = 0; l < 5; l++) fprintf(out, "%c", p->layer[l].mainScreenEnabled ? '0' + l : '.');
    fprintf(out, " sub");
    for(int l = 0; l < 5; l++) fprintf(out, "%c", p->layer[l].subScreenEnabled ? '0' + l : '.');
    fprintf(out, " win");
    for(int l = 0; l < 6; l++) fprintf(out, "%c", p->layer[l < 5 ? l : 4].mainScreenWindowed && l < 5 ? 'w' : '.');
    fprintf(out, " w1 %3d-%3d w2 %3d-%3d", p->window1left, p->window1right, p->window2left, p->window2right);
    for(int l = 0; l < 6; l++) {
      const WindowLayer* w = &p->windowLayer[l];
      fprintf(out, " %c%c%c%c%d", w->window1enabled ? 'A' : '-', w->window1inversed ? 'i' : '-', w->window2enabled ? 'B' : '-', w->window2inversed ? 'i' : '-', w->maskLogic);
    }
    fprintf(out, " clip%d pm%d", p->clipMode, p->preventMathMode);
    for(int l = 0; l < 3; l++) fprintf(out, " bg%d %03x/%03x map%04x%c%c", l + 1, p->bgLayer[l].hScroll, p->bgLayer[l].vScroll, p->bgLayer[l].tilemapAdr, p->bgLayer[l].tilemapWider ? 'W' : '-', p->bgLayer[l].tilemapHigher ? 'H' : '-');
    fprintf(out, "\n");
  }
}
