// The Mega Drive VDP's picture, drawn one line at a time (see md.h).
//
// Written from the public documentation of the Sega VDP: the name table and sprite attribute
// table layouts of the Genesis Software Manual (as collected on wiki.megadrive.org and in the
// Sega reference sheets), the scroll rules, and the nine bit colour format. Not derived from
// any emulator source.
//
// One line is drawn with the VDP state as the 68000 left it at the end of that line's visible
// part, which is what lets a game change scroll, colours, registers or the display enable in
// the middle of a frame.

#include "md.h"

#include <string.h>

// A nine bit colour: three bits each of red, green and blue.
static uint32_t cramColour(const MdVdp* v, int index) {
  uint16_t c = (uint16_t) ((v->cram[(index * 2) & 0x7F] << 8) | v->cram[(index * 2 + 1) & 0x7F]);
  uint32_t r = (uint32_t) ((c >> 1) & 7) * 255 / 7;
  uint32_t g = (uint32_t) ((c >> 5) & 7) * 255 / 7;
  uint32_t b = (uint32_t) ((c >> 9) & 7) * 255 / 7;
  return (r << 16) | (g << 8) | b;
}

static uint16_t word(const MdVdp* v, uint32_t adr) {
  return (uint16_t) ((v->vram[adr & 0xFFFF] << 8) | v->vram[(adr + 1) & 0xFFFF]);
}

// The colour a pixel of a tile uses, or -1 where the tile is transparent.
static int tilePixel(const MdVdp* v, int tile, int pal, int x, int y) {
  uint32_t o = (uint32_t) tile * 32 + (uint32_t) (y * 4) + (uint32_t) (x >> 1);
  uint8_t b = v->vram[o & 0xFFFF];
  int px = (x & 1) ? (b & 0x0F) : (b >> 4);
  return px == 0 ? -1 : pal * 16 + px;
}

// A name table: where it starts, and how many cells across and down it is. Bits 1-0 of
// register 16 pick the width and bits 5-4 the height: 00 is 32 cells, 01 is 64, and 11 is 128.
typedef struct {
  int base, cellsW, cellsH;
} Plane;

static int cellsOf(int bits) { return bits == 0 ? 32 : bits == 1 ? 64 : 128; }

static Plane planeA(const MdVdp* v) {
  Plane p;
  p.base = (v->reg[2] & 0x38) << 10;
  p.cellsW = cellsOf(v->reg[16] & 0x03);
  p.cellsH = cellsOf((v->reg[16] >> 4) & 0x03);
  return p;
}

static Plane planeB(const MdVdp* v) {
  Plane p;
  p.base = (v->reg[4] & 0x07) << 13;
  p.cellsW = cellsOf(v->reg[16] & 0x03);
  p.cellsH = cellsOf((v->reg[16] >> 4) & 0x03);
  return p;
}

// The window's table does not follow register 16: it is 64 cells wide in H40 and 32 in H32,
// and its base uses one more bit in H32.
static Plane windowPlane(const MdVdp* v) {
  bool h40 = (v->reg[12] & 0x01) != 0;
  Plane p;
  p.base = (v->reg[3] & (h40 ? 0x3C : 0x3E)) << 10;
  p.cellsW = h40 ? 64 : 32;
  p.cellsH = 32;
  return p;
}

// A plane pixel: the colour index and the cell's priority bit, or -1 where it is transparent.
// A positive horizontal scroll moves the plane to the right, so the picture is read `hscroll`
// pixels to the left of where it is drawn.
static int planePixel(const MdVdp* v, Plane p, int x, int y, int hscroll, int vscroll, int* high) {
  int w = p.cellsW * 8, h = p.cellsH * 8;
  int sx = (x - hscroll) % w;
  int sy = (y + vscroll) % h;
  if(sx < 0) sx += w;
  if(sy < 0) sy += h;
  uint16_t e = word(v, (uint32_t) p.base + (uint32_t) (((sy >> 3) * p.cellsW) + (sx >> 3)) * 2);
  int tile = e & 0x7FF;
  int pal = (e >> 13) & 3;
  int tx = sx & 7, ty = sy & 7;
  if(e & 0x0800) tx = 7 - tx;
  if(e & 0x1000) ty = 7 - ty;
  *high = (e & 0x8000) != 0;
  return tilePixel(v, tile, pal, tx, ty);
}

// The window is drawn instead of plane A where it covers the picture. Its cells are not
// scrolled: they start at the top left corner of the window's own table.
static int windowPixel(const MdVdp* v, int x, int y, int* high) {
  Plane p = windowPlane(v);
  uint16_t e = word(v, (uint32_t) p.base + (uint32_t) (((y >> 3) * p.cellsW) + (x >> 3)) * 2);
  int tile = e & 0x7FF;
  int pal = (e >> 13) & 3;
  int tx = x & 7, ty = y & 7;
  if(e & 0x0800) tx = 7 - tx;
  if(e & 0x1000) ty = 7 - ty;
  *high = (e & 0x8000) != 0;
  return tilePixel(v, tile, pal, tx, ty);
}

// Whether the window covers a pixel. Bit 7 of each position picks the side: in register 17,
// clear runs from the left edge to the position and set runs from it to the right; in
// register 18, clear runs from the top to the position and set runs from it to the bottom.
// A line inside the vertical band is all window; otherwise the horizontal band decides, so
// the two are combined with an OR.
static bool windowCovers(const MdVdp* v, int x, int y) {
  int h = (v->reg[17] & 0x1F) * 16;
  int vpos = (v->reg[18] & 0x1F) * 8;
  bool vOk = (v->reg[18] & 0x80) ? y >= vpos : y < vpos;
  bool hOk = (v->reg[17] & 0x80) ? x >= h : x < h;
  return vOk || hOk;
}

// The horizontal scroll a line uses, from the table in VRAM. Register 11 bits 1-0 pick the
// mode: 00 the whole screen, 01 the first eight lines, 10 each cell of eight lines, and 11
// every line, which is what a road that curves needs.
static int hscrollFor(const MdVdp* v, int line, int plane) {
  int base = (v->reg[13] & 0x3F) << 10;
  int mode = v->reg[11] & 3;
  int entry = mode == 3 ? line : mode == 2 ? (line & ~7) : mode == 1 ? (line & 7) : 0;
  uint16_t e = word(v, (uint32_t) base + (uint32_t) entry * 4 + (uint32_t) plane * 2);
  // The value is ten bits wide and wraps around the plane.
  return (int) (e & 0x3FF);
}

// The vertical scroll of a plane for one column. The VSRAM interleaves the two planes: column
// n of plane A is the word at byte 4n, and the same column of plane B the word at 4n + 2.
// With register 11 bit 2 clear the whole screen has one column.
static int vscrollFor(const MdVdp* v, int x, int plane) {
  int column = (v->reg[11] & 0x04) ? ((x >> 4) & 0x1F) : 0;
  unsigned o = (unsigned) (column * 4 + plane * 2) % 0x50;
  o &= 0x7E;
  return (v->vsram[o] << 8) | v->vsram[o | 1];
}

// Ranks decide what covers what: the part puts the high priority sprites in front, then plane
// A, then plane B, then the low priority sprites, then plane A, plane B again and the
// backdrop. Bigger wins.
enum {
  RANK_BACKDROP = 0, RANK_B_LOW, RANK_A_LOW, RANK_SPRITE_LOW,
  RANK_B_HIGH, RANK_A_HIGH, RANK_SPRITE_HIGH
};

typedef struct {
  uint8_t rank[448];
  uint32_t colour[448];
} Line;

static void put(Line* l, int x, int width, int rank, uint32_t c) {
  if(x < 0 || x >= width) return;
  if(rank <= l->rank[x]) return;
  l->rank[x] = (uint8_t) rank;
  l->colour[x] = c;
}

static void drawPlane(const MdVdp* v, Plane p, int line, int width, int hs, int vs, int rankLow,
                      int rankHigh, Line* l, bool skipWindow) {
  for(int x = 0; x < width; x++) {
    if(skipWindow && windowCovers(v, x, line)) continue;
    int high = 0;
    int c = planePixel(v, p, x, line, hs, vs, &high);
    if(c >= 0) put(l, x, width, high ? rankHigh : rankLow, cramColour(v, c));
  }
}

static void drawWindow(const MdVdp* v, int line, int width, Line* l) {
  for(int x = 0; x < width; x++) {
    if(!windowCovers(v, x, line)) continue;
    int high = 0;
    int c = windowPixel(v, x, line, &high);
    if(c >= 0) put(l, x, width, high ? RANK_A_HIGH : RANK_A_LOW, cramColour(v, c));
  }
}

// Walks the sprite list and draws the ones that cover this line. The VDP spends a limited
// time on sprites per line, so only 16 are considered in H32 and 20 in H40. A sprite at
// x = 0 (raw) after a sprite at another x on the line masks the rest of the list on that line:
// games hide things that way (Top Gear 2 what is past a hill's crest). Returns whether the
// line was masked.
static bool drawSprites(const MdVdp* v, int line, int width, Line* l) {
  bool other = false;
  int base = (v->reg[5] & 0x7F) << 9;
  int maxPerLine = (v->reg[12] & 0x01) ? 20 : 16;
  int index = 0;
  int drawn = 0;
  // Outside interlaced mode the sprite coordinates are nine bits wide.
  uint32_t mask = (v->reg[12] & 0x04) ? 0x3FF : 0x1FF;
  for(int n = 0; n < 80 && drawn < maxPerLine; n++) {
    uint32_t o = (uint32_t) base + (uint32_t) index * 8;
    uint16_t w0 = word(v, o), w1 = word(v, o + 2), w2 = word(v, o + 4), w3 = word(v, o + 6);
    int y = (int) (w0 & mask) - 128;
    // Word 1 of a sprite entry: bits 11-10 are the width in cells minus one, bits 9-8 the
    // height, and bits 6-0 the link to the next sprite.
    int cellW = ((w1 >> 10) & 3) + 1;
    int cellH = ((w1 >> 8) & 3) + 1;
    int x0 = (int) (w3 & mask) - 128;
    int tile = w2 & 0x7FF;
    int pal = (w2 >> 13) & 3;
    bool vflip = (w2 & 0x1000) != 0, hflip = (w2 & 0x0800) != 0;
    int rank = (w2 & 0x8000) ? RANK_SPRITE_HIGH : RANK_SPRITE_LOW;
    if(line >= y && line < y + cellH * 8) {
      if((w3 & mask) == 0 && other) return true;
      if((w3 & mask) != 0) other = true;
      int row = line - y;
      drawn++;
      for(int cx = 0; cx < cellW; cx++) {
        for(int px = 0; px < 8; px++) {
          int ty = vflip ? (cellH * 8 - 1 - row) : row;
          int tx = hflip ? (cellW * 8 - 1 - (cx * 8 + px)) : (cx * 8 + px);
          // The tiles of a sprite run down its first column, then down the next one.
          int t = tile + (tx >> 3) * cellH + (ty >> 3);
          int c = tilePixel(v, t, pal, tx & 7, ty & 7);
          if(c >= 0) put(l, x0 + cx * 8 + px, width, rank, cramColour(v, c));
        }
      }
    }
    int link = w1 & 0x7F;
    if(link == 0 || link <= index) break;
    index = link;
  }
  return false;
}

void md_renderLine(const MdVdp* vdp, int line, uint32_t* pixels, int width) {
  if(width > 320) width = 320;
  uint32_t back = cramColour(vdp, vdp->reg[7] & 0x3F);
  // With the display off (register 1 bit 6) the line is only the backdrop colour.
  if(!(vdp->reg[1] & 0x40)) {
    for(int x = 0; x < width; x++) pixels[x] = back;
    return;
  }
  Line l;
  for(int x = 0; x < width; x++) {
    l.rank[x] = RANK_BACKDROP;
    l.colour[x] = back;
  }

  int hsa = hscrollFor(vdp, line, 0);
  int hsb = hscrollFor(vdp, line, 1);
  bool cellScroll = (vdp->reg[11] & 0x04) != 0;

  // Plane B is behind plane A, and each of them can ask to be in front of the sprites.
  if(cellScroll) {
    // Every column of two cells keeps its own vertical offset.
    for(int x = 0; x < width; x++) {
      int high = 0;
      int c = planePixel(vdp, planeB(vdp), x, line, hsb, vscrollFor(vdp, x, 1), &high);
      if(c >= 0) put(&l, x, width, high ? RANK_B_HIGH : RANK_B_LOW, cramColour(vdp, c));
    }
  } else {
    drawPlane(vdp, planeB(vdp), line, width, hsb, vscrollFor(vdp, 0, 1), RANK_B_LOW, RANK_B_HIGH,
              &l, false);
  }

  // Where the window covers the picture it takes the place of plane A, and plane A is not
  // drawn at all.
  if(cellScroll) {
    for(int x = 0; x < width; x++) {
      if(windowCovers(vdp, x, line)) continue;
      int high = 0;
      int c = planePixel(vdp, planeA(vdp), x, line, hsa, vscrollFor(vdp, x, 0), &high);
      if(c >= 0) put(&l, x, width, high ? RANK_A_HIGH : RANK_A_LOW, cramColour(vdp, c));
    }
  } else {
    drawPlane(vdp, planeA(vdp), line, width, hsa, vscrollFor(vdp, 0, 0), RANK_A_LOW, RANK_A_HIGH,
              &l, true);
  }
  drawWindow(vdp, line, width, &l);

  drawSprites(vdp, line, width, &l);

  for(int x = 0; x < width; x++) pixels[x] = l.colour[x];
}

// The dashboard: up to here from the left, and from here on to the right, on the game's screen.
// (In a race for two some tracks' maps start a little before, at 180; the car ends at 174.)
enum { HUD_LEFT = 64, HUD_RIGHT = 184, HUD_RIGHT2 = 176 };

// The sprites on a widescreen line. The HUD's sprites (the map markers, and the whole HUD
// while plane A draws a bridge) use the low tiles; they stay on their side of the screen.
// The rest (the car's overlay, the track objects) move with the world. The VDP's per-line
// sprite limit is unchanged.
// `up` lines above `line` (the first of a view in a race for two): the view's own sprites only,
// which are those that reach it, and none of the masks between the two views' sprites.
static bool drawSpritesWide(const MdVdp* v, int line, int up, int width, Line* l, const MdWide* wide) {
  const int view = line;
  line -= up;
  bool other = false;  // for the masking, as in drawSprites
  int base = (v->reg[5] & 0x7F) << 9;
  int maxPerLine = (v->reg[12] & 0x01) ? 20 : 16;
  int index = 0;
  int drawn = 0;
  uint32_t mask = (v->reg[12] & 0x04) ? 0x3FF : 0x1FF;
  for(int n = 0; n < 80 && drawn < maxPerLine; n++) {
    uint32_t o = (uint32_t) base + (uint32_t) index * 8;
    uint16_t w0 = word(v, o), w1 = word(v, o + 2), w2 = word(v, o + 4), w3 = word(v, o + 6);
    int y = (int) (w0 & mask) - 128;
    int cellW = ((w1 >> 10) & 3) + 1;
    int cellH = ((w1 >> 8) & 3) + 1;
    int x0 = (int) (w3 & mask) - 128;
    int tile = w2 & 0x7FF;
    int pal = (w2 >> 13) & 3;
    bool vflip = (w2 & 0x1000) != 0, hflip = (w2 & 0x0800) != 0;
    int rank = (w2 & 0x8000) ? RANK_SPRITE_HIGH : RANK_SPRITE_LOW;
    if(line >= y && line < y + cellH * 8 && (up == 0 || (y + cellH * 8 > view && (w3 & mask) != 0))) {
      if((w3 & mask) == 0 && other) return true;
      if((w3 & mask) != 0) other = true;
      int row = line - y;
      drawn++;
      int shift = tile > wide->hudTile1 || y >= wide->hudLine1 ? wide->margin
                : x0 < 128 ? 0 : 2 * wide->margin;
      if(wide->two) {
        // Both views have a dashboard; a car (in the air) is between its sides.
        shift = tile > wide->hudTile1 ? wide->margin : x0 + cellW * 8 <= HUD_LEFT + 8 ? 0
              : x0 >= HUD_RIGHT2 - 8 ? 2 * wide->margin : wide->margin;
      }
      int xw = x0 + shift;
      for(int cx = 0; cx < cellW; cx++) {
        for(int px = 0; px < 8; px++) {
          int ty = vflip ? (cellH * 8 - 1 - row) : row;
          int tx = hflip ? (cellW * 8 - 1 - (cx * 8 + px)) : (cx * 8 + px);
          int t = tile + (tx >> 3) * cellH + (ty >> 3);
          int c = tilePixel(v, t, pal, tx & 7, ty & 7);
          if(c >= 0) put(l, xw + cx * 8 + px, width, rank, cramColour(v, c));
        }
      }
    }
    int link = w1 & 0x7F;
    if(link == 0 || link <= index) break;
    index = link;
  }
  return false;
}

// The extra sprites of the wide screen, behind the game's own (as later entries of the
// list would be). They are not counted against the per-line limit: the original screen
// never had them.
static void drawExtraSprites(const MdVdp* v, int line, int up, int width, Line* l, const MdWide* wide) {
  bool view2 = line >= MD_VIEW1_END;
  line -= up;
  for(int i = 0; i < wide->extraCount; i++) {
    const uint16_t* s = wide->extras[i];
    if(wide->two && ((s[3] & MD_EXTRA_VIEW2) != 0) != view2) continue;
    int y = (int) (s[0] & 0x1FF) - 128;
    int cellW = ((s[1] >> 10) & 3) + 1;
    int cellH = ((s[1] >> 8) & 3) + 1;
    if(line < y || line >= y + cellH * 8) continue;
    int x0 = (int) (s[3] & 0x1FF) - 128 + wide->margin;
    int tile = s[2] & 0x7FF;
    int pal = (s[2] >> 13) & 3;
    bool vflip = (s[2] & 0x1000) != 0, hflip = (s[2] & 0x0800) != 0;
    int rank = (s[2] & 0x8000) ? RANK_SPRITE_HIGH : RANK_SPRITE_LOW;
    int row = line - y;
    for(int cx = 0; cx < cellW; cx++) {
      for(int px = 0; px < 8; px++) {
        int ty = vflip ? (cellH * 8 - 1 - row) : row;
        int tx = hflip ? (cellW * 8 - 1 - (cx * 8 + px)) : (cx * 8 + px);
        int c = tilePixel(v, tile + (tx >> 3) * cellH + (ty >> 3), pal, tx & 7, ty & 7);
        if(c >= 0) put(l, x0 + cx * 8 + px, width, rank, cramColour(v, c));
      }
    }
  }
}

int md_planePixelAt(const MdVdp* vdp, int plane, int x, int y) {
  int high = 0;
  int c = planePixel(vdp, plane ? planeB(vdp) : planeA(vdp), x, y, 0, 0, &high);
  return c < 0 ? -1 : c | (high ? 0x100 : 0);
}

// planePixel for the wide screen's plane B, with the filled rows (MdWide.fillRows).
static int planePixelFill(const MdVdp* v, Plane p, int x, int y, int hscroll, int vscroll, int* high,
                          const MdWide* wide) {
  int w = p.cellsW * 8, h = p.cellsH * 8;
  int sx = (x - hscroll) % w;
  int sy = (y + vscroll) % h;
  if(sx < 0) sx += w;
  if(sy < 0) sy += h;
  int row = sy >> 3;
  uint16_t e = word(v, (uint32_t) p.base + (uint32_t) ((row * p.cellsW) + (sx >> 3)) * 2);
  if(row < 64 && (wide->fillRows >> row & 1) && e == wide->fillFrom[row]) e = wide->fillTo[row];
  int tile = e & 0x7FF;
  int pal = (e >> 13) & 3;
  int tx = sx & 7, ty = sy & 7;
  if(e & 0x0800) tx = 7 - tx;
  if(e & 0x1000) ty = 7 - ty;
  *high = (e & 0x8000) != 0;
  return tilePixel(v, tile, pal, tx, ty);
}

// `up`: how many lines above `line` (a view's first, in a race for two) the picture's line is:
// the sky goes on, what plane A has there too (a bridge, a tunnel), and the sprites.
static void renderWideLine(const MdVdp* vdp, int line, int up, uint32_t* pixels, int width, const MdWide* wide) {
  if(width > 448) width = 448;
  if(width <= 0) return;
  if(!wide->race) {
    for(int x = 0; x < width; x++) pixels[x] = 0;
    return;
  }
  uint32_t back = cramColour(vdp, vdp->reg[7] & 0x3F);
  if(!(vdp->reg[1] & 0x40) && !wide->full) {
    for(int x = 0; x < width; x++) pixels[x] = back;
    return;
  }
  // The game's top window covers the whole original line; its row is a single colour, so
  // the width extension keeps that colour. The vertical band is what register 18 selects.
  // At full height the planes show there instead.
  int vpos = (vdp->reg[18] & 0x1F) * 8;
  bool vOk = (vdp->reg[18] & 0x80) ? line >= vpos : line < vpos;
  if(vOk && !wide->full) {
    int high = 0;
    int c = windowPixel(vdp, 0, line, &high);
    uint32_t col = c >= 0 ? cramColour(vdp, c) : back;
    for(int x = 0; x < width; x++) pixels[x] = col;
    return;
  }

  Line l;
  for(int x = 0; x < width; x++) {
    l.rank[x] = RANK_BACKDROP;
    l.colour[x] = back;
  }
  int hsa = hscrollFor(vdp, line, 0);
  int hsb = hscrollFor(vdp, line, 1);
  int margin = wide->margin;
  // A line the game does not show at all: its scroll values come with the picture.
  bool own = wide->full && line >= 0 && line < 224 && wide->line[line].set;
  if(own) {
    hsa = wide->line[line].hsA & 0x3FF;
    hsb = wide->line[line].hsB & 0x3FF;
  }
#define VS(x, plane) (own ? (plane ? wide->line[line].vsB : wide->line[line].vsA) : vscrollFor(vdp, x, plane))

  // Plane B is the world: it fills the whole wide line, with the game's scroll, so the
  // extra columns are the part of the map the narrow screen cut off. On the road's lines
  // (its texture is the plane's rows 0..431) the road is centred on the plane's column 0
  // and the grass on 256: the plane wraps round there, which the narrow screen never
  // reaches, so a wide one would see the far side of the road. Past the grass's middle the
  // line keeps that column's colour.
  int rowB = (line + VS(0, 1)) & 511;
  bool road = rowB < 432 || (own && wide->line[line].rowB);
  // The sky is the rows from SKY on, and stops at the first. On a steep climb the line is the
  // road's far end instead: it goes on to its last row, sideways as it was going, and then
  // there is the grass behind it (GRASS, the row the game shows there). Other rows repeat.
  enum { SKY = 448, GRASS = 441 };
  int lineB = line;
  if(up > 0 && rowB >= SKY) lineB -= up < rowB - SKY ? up : rowB - SKY;
  else if(up > 0 && rowB < 432) {
    int far = rowB % 144 - up / 2;
    int drift = ((hsb - hscrollFor(vdp, line + 4, 1) + 512) & 1023) - 512;
    if(far >= 0) {
      lineB -= up / 2;
      hsb = (hsb + drift * up / 4) & 1023;
    } else {
      lineB += GRASS - rowB;
      road = false;
    }
  }
  int centre = hsb & 511;                     // where the plane's column 0 is on the screen
  if(centre > 128 + 256) centre -= 512;
  for(int x = 0; x < width; x++) {
    int high = 0;
    int c;
    int px = x - margin;
    if(road) {
      int d = px - centre;
      if(d > 256) px = centre + 256;
      else if(d < -256) px = centre - 256;
    }
    if(own && wide->line[line].rowB) {
      int e = wide->line[line].rowB[(px - hsb) & 511];
      c = e < 0 ? -1 : (e & 0xFF);
      high = e >= 0 && (e & 0x100);
    } else {
      c = planePixelFill(vdp, planeB(vdp), px, lineB, hsb, VS(x, 1), &high, wide);
    }
    if(c >= 0) put(&l, x, width, high ? RANK_B_HIGH : RANK_B_LOW, cramColour(vdp, c));
  }

  // Plane A. On the HUD's lines (scroll 0, nothing in the original centre, x 64..183) the
  // left half stays at the left edge and the right half goes to the right edge, so the HUD
  // keeps its distance from the edges. Every other line moves with the world: the car's
  // (the plane's other half, scroll 256) and the strips a bridge is built from (each line
  // picks a solid strip with the vertical scroll and places it with the horizontal one;
  // the game draws them only as long as the original screen needs). Past the original
  // edges such a line goes on with the colour at the edge, which is nothing on the car's
  // lines and the strip on a bridge's.
  Plane pa = planeA(vdp);
  int vsa = VS(0, 0);
  bool hudLine = false;
  bool noA = own && wide->line[line].noA;
  // In a race for two the car is on the dashboard's lines: such a line is in three, with the
  // middle staying in the middle.
  bool split = wide->two && (hsa == 0 || hsa == 256);
  // Its rain is on whole frames, every line a little to the side of the one before.
  bool rain2 = false;
  if(wide->two) {
    int step = line + 8 < (line < MD_VIEW1_END ? MD_VIEW1_END : MD_VIEW2_END) ? 1 : -1;
    int total = 0, steps = 0, prev = hsa;
    for(int i = 1; i <= 8; i++) {
      int h = hscrollFor(vdp, line + step * i, 0);
      int d = ((h - prev + 512) & 1023) - 512;
      total += d * step;
      steps += d < 0 ? -d : d;
      if(d > 1 || d < -1) steps = 1000;
      prev = h;
    }
    rain2 = total != 0 && steps == (total < 0 ? -total : total);
    if(rain2 && up > 0) {
      // Above the view it goes on; the drops repeat every 256 rows.
      hsa = (hsa - total * up / 8) & 1023;
      vsa = (vsa - up) & 1023;
      if(((line + vsa) & 511) < 256) vsa = (vsa + 256) & 1023;
    }
    if(rain2) {
      int drops = 0;
      for(int ox = 0; ox < 512; ox++) {
        int high = 0;
        if(planePixel(vdp, pa, ox, line, hsa, vsa, &high) >= 0) drops++;
      }
      rain2 = drops < 128;
      split = split && !rain2;
    }
  }
  if(hsa == 0 && !wide->two) {
    hudLine = true;
    for(int ox = HUD_LEFT; ox < HUD_RIGHT && hudLine; ox++) {
      int high = 0;
      if(planePixel(vdp, pa, ox, line, hsa, vsa, &high) >= 0) hudLine = false;
    }
  }
  // Rain: drops scattered over the whole plane (both halves, few pixels each), slanted by a
  // scroll that moves one pixel a line. Such a line reads the plane past the original edges
  // instead of carrying its edge colour on. A frame after one with many such lines also gets
  // rain on the lines the game does not show (above line 9 and below line 199), the plane's
  // rows following on and the scroll keeping its slant.
  static const MdVdp* rainVdp;
  static int rainLine, rainVs, rainHs, rainSlope, prevHsa, rainCount, rainBefore;
  static int rainTop[2] = {-1, -1};  // line 9's vertical scroll two frames ago, one frame ago
  // The plane's rows the drops are in (256 of them, from a tile row): the lowest row a rain
  // line showed, this frame and the one before.
  static int rainRow0 = 512, rainRowBefore = 512;
  if(line == 0 || rainVdp != vdp) {
    if(rainVdp != vdp) rainCount = 0;
    rainVdp = vdp;
    rainBefore = rainCount;
    rainCount = 0;
    rainRowBefore = rainRow0;
    rainRow0 = 512;
    rainLine = -1000;
    prevHsa = -1;
  }
  int rainLo = rainRowBefore & ~7;
  bool rainFrame = !wide->two && rainBefore >= 64 && width > 256 && rainLo + 256 <= 512;
  bool spread = false, rainMade = false;
  int slant = prevHsa < 0 ? 0 : ((hsa - prevHsa + 512) & 1023) - 512;
  prevHsa = hsa;
  if(rain2) spread = true;
  else if(!hudLine && !noA && width > 256 && (slant == 1 || slant == -1)) {
    int seen = 0, hidden = 0;
    for(int ox = -128; ox < 384; ox++) {
      int high = 0;
      if(planePixel(vdp, pa, ox & 511, line, hsa, vsa, &high) >= 0) {
        if(ox >= 0 && ox < 256) seen++; else hidden++;
      }
    }
    spread = hidden > 0 && seen > 0 && seen < 64 && hidden < 64;
  }
  if(spread && !wide->two) {
    rainCount++;
    rainSlope = slant;
    if(((line + vsa) & 511) < rainRow0) rainRow0 = (line + vsa) & 511;
    if(line == 9) { rainTop[0] = rainTop[1]; rainTop[1] = vsa & 1023; }
    rainLine = line; rainVs = vsa; rainHs = hsa;
  } else if(rainFrame && line < 9) {
    int h9 = hscrollFor(vdp, 9, 0), h10 = hscrollFor(vdp, 10, 0);
    int s = ((h10 - h9 + 512) & 1023) - 512;
    // The drops repeat every 256 rows and fall by the same amount each frame.
    if((s == 1 || s == -1) && rainTop[0] >= 0) {
      spread = rainMade = true;
      noA = false;
      hsa = (h9 - s * (9 - line)) & 1023;
      int fall = ((rainTop[1] - rainTop[0] + 128) & 255) - 128;
      vsa = (rainTop[1] + fall) & 1023;
    }
  } else if(rainFrame && line >= 200 && line - rainLine <= 32) {
    spread = rainMade = true;
    noA = false;
    hsa = (rainHs + rainSlope * (line - rainLine)) & 1023;
    vsa = rainVs;
  }
  if(rainMade) {
    // Kept within the drops' rows: past them the plane has the HUD and its bands.
    int r = (line + vsa) & 511;
    r = rainLo + ((r - rainLo) & 255);
    vsa = (r - line) & 1023;
  }
  for(int x = 0; x < width && !noA; x++) {
    int ox;
    if(spread) {
      ox = (x - margin) & 511;
    } else if(split) {
      if(x < HUD_LEFT) ox = x;
      else if(x >= HUD_RIGHT2 + 2 * margin) ox = x - 2 * margin;
      else if(x >= HUD_LEFT + margin && x < HUD_RIGHT2 + margin) ox = x - margin;
      else {
        // Between the parts: nothing, or the colour of a band right across the screen.
        int edge = x < HUD_LEFT + margin ? HUD_LEFT : HUD_RIGHT2, h = 0;
        int a = planePixel(vdp, pa, edge - 1, line, hsa, vsa, &h), b = planePixel(vdp, pa, edge, line, hsa, vsa, &h);
        if(a < 0 || a != b) continue;
        ox = edge;
      }
    } else if(hudLine) {
      if(x < 128) ox = x;
      else if(x >= 128 + 2 * margin) ox = x - 2 * margin;
      else continue;
    } else {
      ox = x - margin;
      if(ox < 0) ox = 0;
      if(ox > 255) ox = 255;
    }
    int high = 0;
    int c = planePixel(vdp, pa, ox, line, hsa, rainMade || rain2 ? vsa : VS(ox, 0), &high);
    if(c >= 0) put(&l, x, width, high ? RANK_A_HIGH : RANK_A_LOW, cramColour(vdp, c));
  }

  // The extra sprites come after the game's in the list: a mask hides them too.
  // (In a race for two, not the mask at the end of player 1's, which is for player 2's.)
  bool masked = drawSpritesWide(vdp, line, up, width, &l, wide);
  if(!masked || (wide->two && line < MD_VIEW2_TOP)) drawExtraSprites(vdp, line, up, width, &l, wide);
#undef VS
  for(int x = 0; x < width; x++) pixels[x] = l.colour[x];
}

void md_renderLineWide(const MdVdp* vdp, int line, uint32_t* pixels, int width, const MdWide* wide) {
  renderWideLine(vdp, line, 0, pixels, width, wide);
}

void md_renderWide(const MdVdp* vdp, int line, uint32_t* picture, const MdWide* wide) {
  const int width = wide->width;
  if(!wide->race || !wide->tall) {
    renderWideLine(vdp, line, 0, picture + (size_t) line * (size_t) width, width, wide);
    return;
  }
  // From the top: the sky and player 1's view, two lines of black, the sky and player 2's.
  enum { ROW1 = MD_TALL_SKY1, END1 = ROW1 + MD_VIEW1_END - MD_VIEW1_TOP, ROW2 = END1 + 2 + MD_TALL_SKY2 };
  _Static_assert(ROW2 + MD_VIEW2_END - MD_VIEW2_TOP == 224, "the two views fill the picture");
  int row, sky = 0;
  if(line >= MD_VIEW1_TOP && line < MD_VIEW1_END) {
    row = ROW1 + line - MD_VIEW1_TOP;
    if(line == MD_VIEW1_TOP) sky = MD_TALL_SKY1;
  } else if(line >= MD_VIEW2_TOP && line < MD_VIEW2_END) {
    row = ROW2 + line - MD_VIEW2_TOP;
    if(line == MD_VIEW2_TOP) sky = MD_TALL_SKY2;
  } else {
    if(line == MD_VIEW1_END)
      for(int x = 0; x < 2 * width; x++) picture[END1 * width + x] = 0;
    return;
  }
  for(int up = sky; up >= 0; up--)
    renderWideLine(vdp, line, up, picture + (size_t) (row - up) * (size_t) width, width, wide);
}
