// The Mega Drive Top Gear 2's picture texts in Portuguese (see md_lang_art.h).
//
// Two kinds of packed picture (unpacked by $4512):
// - groups of sprites: +0 $10, +2 the tiles' count, +4 (long) where they are, +8 for each
//   group its sprites' count and (long) where they are: y, size, tile, x;
// - maps: +0 width, +2 height, +4 (long) the cells, +8 (long) the tiles, +12 their count.
// Each is read into a structure, drawn on as a canvas of colours and written again; what
// doesn't change keeps its tiles.

#include "md_lang_art.h"

#include <stdlib.h>
#include <string.h>

#include "md_lang.h"

enum { kW = 480, kH = 320, kX = 80, kY = 64 };  // a canvas, and its (0, 0)
typedef struct { uint8_t px[kH][kW]; } Canvas;
#define AT(c, x, y) ((c)->px[(y) + kY][(x) + kX])

enum { kMostTiles = 1200, kMostSprites = 3000, kMostGroups = 64, kMostCells = 80 * 36 };
typedef struct { int16_t y, x; uint16_t size, tile; } Sprite;
typedef struct {
  int tiles, room;                 // how many tiles, and up to where none of them is in use
  uint8_t tile[kMostTiles][32];
  bool used[kMostTiles];
  bool fixed[kMostTiles];          // no group or map has it: the game takes it by its number
  int groups, count[kMostGroups], first[kMostGroups], sprites;
  Sprite sprite[kMostSprites];
  int w, h;                        // a map's
  uint16_t cell[kMostCells];
  bool bad;
} Pic;

typedef struct { int w; uint8_t px[17][24]; } Glyph;
enum { kTop = 2, kBody = 7 };      // a word glyph's rows: two for the accent, then the capitals' seven
enum { kItalicTop = 3 };           // ... and the slanted ones': three, then eleven
enum { kAcutes = 128 };            // the accented letters, from this code

typedef struct {
  uint8_t* cart;
  const uint8_t* rom;
  const uint8_t *small, *tall;     // the fonts
  uint32_t table, at;
  Glyph word[160], italic[160], title[128], balloon[160];
  Canvas c;
  Pic p;
  uint8_t data[0x10000];
  bool ok;
} Art;

static uint16_t rd16(const uint8_t* p) { return (uint16_t) (p[0] << 8 | p[1]); }
static uint32_t rd32(const uint8_t* p) { return (uint32_t) rd16(p) << 16 | rd16(p + 2); }
static void wr16(uint8_t* p, uint32_t v) { p[0] = (uint8_t) (v >> 8); p[1] = (uint8_t) v; }
static void wr32(uint8_t* p, uint32_t v) { wr16(p, v >> 16); wr16(p + 2, v); }

// What moved, in the order of the table.
enum {
  P_OPTIONS, P_PASSWORD, P_COUNTRY, P_FAILED, P_RESULTS, P_SETUP, P_SETUP2, P_SHOP, P_PREVIEW,
  P_SKY, P_PLATES, P_TITLE, P_END1, P_END2, P_END3, P_DEMO, P_PAUSE, P_MESSAGES, P_HUD, P_MARKS, P_NAME,
  P_COUNT
};

// ---------------------------------------------------------------------------
// The pictures

static void use(Pic* p, int from, int n) {
  for(int i = from; i < from + n; i++) if(i >= 0 && i < kMostTiles) p->used[i] = true;
}

static int wide(const Sprite* s) { return (s->size >> 10 & 3) + 1; }
static int high(const Sprite* s) { return (s->size >> 8 & 3) + 1; }

static void marks(Pic* p) {
  memcpy(p->used, p->fixed, sizeof p->used);
  for(int i = 0; i < p->sprites; i++) use(p, p->sprite[i].tile & 0x7FF, wide(&p->sprite[i]) * high(&p->sprite[i]));
  for(int i = 0; i < p->w * p->h; i++) use(p, p->cell[i] & 0x7FF, 1);
}

static bool tilesFrom(Pic* p, const uint8_t* d, int n, uint32_t at, int count) {
  if(count > kMostTiles || at + (uint32_t) count * 32 > (uint32_t) n) return false;
  memcpy(p->tile, d + at, (size_t) count * 32);
  p->tiles = count;
  return true;
}

// After loading: what nothing here shows, the game's code may (the digits of the sound test).
static void keepRest(Pic* p) {
  for(int i = 0; i < p->tiles; i++) p->fixed[i] = !p->used[i];
  marks(p);
}

static void loadGroups(Art* a, uint32_t at, uint32_t second) {
  Pic* p = &a->p;
  memset(p, 0, sizeof *p);
  p->bad = true;
  uint8_t* d = a->data;
  int n = md_lang_unpack(a->rom, at, d, sizeof a->data);
  if(second && n) n += md_lang_unpack(a->rom, second, d + n, (int) sizeof a->data - n);
  if(n < 16 || !tilesFrom(p, d, n, rd32(d + 4), rd16(d + 2))) return;
  p->groups = (int) (rd32(d + 10) - 8) / 6;
  if(p->groups < 1 || p->groups > kMostGroups) return;
  for(int g = 0; g < p->groups; g++) {
    int count = rd16(d + 8 + g * 6);
    uint32_t from = rd32(d + 10 + g * 6);
    if(from + (uint32_t) count * 8 > (uint32_t) n) { p->groups = g; break; }   // past the last one
    if(p->sprites + count > kMostSprites) return;
    p->count[g] = count;
    p->first[g] = p->sprites;
    for(int i = 0; i < count; i++, from += 8)
      p->sprite[p->sprites++] = (Sprite) {(int16_t) rd16(d + from), (int16_t) rd16(d + from + 6), rd16(d + from + 2), rd16(d + from + 4)};
  }
  marks(p);
  keepRest(p);
  p->bad = false;
}

static void loadMap(Art* a, uint32_t at) {
  Pic* p = &a->p;
  memset(p, 0, sizeof *p);
  p->bad = true;
  uint8_t* d = a->data;
  int n = md_lang_unpack(a->rom, at, d, sizeof a->data);
  if(n < 16) return;
  int w = rd16(d), h = rd16(d + 2);
  uint32_t cells = rd32(d + 4);
  if(w * h > kMostCells || cells + (uint32_t) (w * h) * 2 > (uint32_t) n) return;
  if(!tilesFrom(p, d, n, rd32(d + 8), rd16(d + 12))) return;
  p->w = w;
  p->h = h;
  for(int i = 0; i < w * h; i++) p->cell[i] = rd16(d + cells + i * 2);
  marks(p);
  keepRest(p);
  p->bad = false;
}

static uint8_t tilePixel(const Pic* p, int tile, int x, int y) {
  if(tile >= kMostTiles) return 0;
  uint8_t b = p->tile[tile][y * 4 + x / 2];
  return x & 1 ? b & 15 : b >> 4;
}

static void clear(Canvas* c) { memset(c, 0, sizeof *c); }

static void showSprites(const Pic* p, int from, int count, Canvas* c) {
  for(int i = from + count - 1; i >= from; i--) {   // the first is in front
    const Sprite* s = &p->sprite[i];
    int w = wide(s) * 8, h = high(s) * 8;
    for(int y = 0; y < h; y++) for(int x = 0; x < w; x++) {
      int tx = s->tile & 0x800 ? w - 1 - x : x, ty = s->tile & 0x1000 ? h - 1 - y : y;
      uint8_t v = tilePixel(p, (s->tile & 0x7FF) + tx / 8 * (h / 8) + ty / 8, tx & 7, ty & 7);
      if(v && s->x + x > -kX && s->x + x < kW - kX && s->y + y > -kY && s->y + y < kH - kY) AT(c, s->x + x, s->y + y) = v;
    }
  }
}

static void showGroup(Art* a, int g) {
  clear(&a->c);
  if(g < a->p.groups) showSprites(&a->p, a->p.first[g], a->p.count[g], &a->c);
}

static uint8_t cellPixel(const Pic* p, uint16_t cell, int x, int y) {
  return tilePixel(p, cell & 0x7FF, cell & 0x800 ? 7 - x : x, cell & 0x1000 ? 7 - y : y);
}

static void showMap(Art* a) {
  clear(&a->c);
  for(int i = 0; i < a->p.w * a->p.h; i++)
    for(int y = 0; y < 8; y++) for(int x = 0; x < 8; x++)
      AT(&a->c, i % a->p.w * 8 + x, i / a->p.w * 8 + y) = cellPixel(&a->p, a->p.cell[i], x, y);
}

static void putTile(Pic* p, int t, const Canvas* c, int x, int y) {
  for(int i = 0; i < 32; i++)
    p->tile[t][i] = (uint8_t) (AT(c, x + i % 4 * 2, y + i / 4) << 4 | AT(c, x + i % 4 * 2 + 1, y + i / 4));
}

// `n` tiles in a row that nothing uses.
static int freeTiles(Pic* p, int n) {
  int run = 0;
  for(int t = 0; t < kMostTiles; t++) {
    run = p->used[t] ? 0 : run + 1;
    if(run == n) {
      use(p, t - n + 1, n);
      if(t >= p->tiles) p->tiles = t + 1;
      return t - n + 1;
    }
  }
  p->bad = true;
  return 0;
}

// The canvas back into the group's own tiles, where its sprites are.
static void keepGroup(Art* a, int g) {
  Pic* p = &a->p;
  for(int i = 0; g < p->groups && i < p->count[g]; i++) {
    const Sprite* s = &p->sprite[p->first[g] + i];
    if(s->tile & 0x1800) continue;
    for(int k = 0; k < wide(s) * high(s); k++)
      putTile(p, (s->tile & 0x7FF) + k, &a->c, s->x + k / high(s) * 8, s->y + k % high(s) * 8);
  }
}

// The canvas as new sprites for group `g`, in place of its sprites from `keep` on.
static void putGroup(Art* a, int g, int keep) {
  Pic* p = &a->p;
  if(p->bad || g >= p->groups || p->count[g] <= keep) { p->bad = true; return; }
  Sprite old = p->sprite[p->first[g] + keep];
  Sprite kept[80];
  if(keep > 80) { p->bad = true; return; }
  memcpy(kept, &p->sprite[p->first[g]], (size_t) keep * sizeof kept[0]);
  p->count[g] = 0;
  // Its tiles are free unless another group shares them.
  memcpy(p->used, p->fixed, sizeof p->used);
  for(int i = 0; i < p->groups; i++) for(int k = 0; k < p->count[i]; k++) {
    const Sprite* s = &p->sprite[p->first[i] + k];
    use(p, s->tile & 0x7FF, wide(s) * high(s));
  }
  for(int k = 0; k < keep; k++) use(p, kept[k].tile & 0x7FF, wide(&kept[k]) * high(&kept[k]));
  p->first[g] = p->sprites;
  if(p->sprites + keep + 64 > kMostSprites) { p->bad = true; return; }
  for(int k = 0; k < keep; k++) p->sprite[p->sprites++] = kept[k];
  // On the old ones' grid, as some screens put them on a map.
  int ox = ((old.x % 8) + 8) % 8 - kX + 8, oy = ((old.y % 8) + 8) % 8 - kY + 8;
  enum { kCols = (kW - 16) / 8, kRows = (kH - 16) / 8 };
  static bool ink[kRows][kCols];
  for(int r = 0; r < kRows; r++) for(int c = 0; c < kCols; c++) {
    ink[r][c] = false;
    for(int i = 0; i < 64; i++) if(AT(&a->c, ox + c * 8 + i % 8, oy + r * 8 + i / 8)) ink[r][c] = true;
  }
  for(int r = 0; r < kRows; r++) for(int c = 0; c < kCols; c++) {
    if(!ink[r][c]) continue;
    int w = 1, h = 1;
    while(w < 4 && c + w < kCols && (ink[r][c + w] || (r + 1 < kRows && ink[r + 1][c + w]))) w++;
    for(; h < 4 && r + h < kRows; h++) {
      bool any = false;
      for(int i = 0; i < w; i++) any = any || ink[r + h][c + i];
      if(!any) break;
    }
    int t = freeTiles(p, w * h);
    for(int k = 0; k < w * h; k++) {
      putTile(p, t + k, &a->c, ox + (c + k / h) * 8, oy + (r + k % h) * 8);
      ink[r + k % h][c + k / h] = false;
    }
    p->sprite[p->sprites++] = (Sprite) {(int16_t) (oy + r * 8), (int16_t) (ox + c * 8),
      (uint16_t) ((w - 1) << 10 | (h - 1) << 8 | (old.size & 0xFF)), (uint16_t) ((old.tile & 0xE000) | t)};
    if(p->sprites + 1 > kMostSprites) { p->bad = true; return; }
  }
  p->count[g] = p->sprites - p->first[g];
}

// The canvas back into the map: the cells that changed get tiles of their own (or the ones
// another has already).
static void putMap(Art* a) {
  Pic* p = &a->p;
  static uint8_t now[kMostCells][32];
  static bool changed[kMostCells];
  int cells = p->w * p->h;
  for(int i = 0; i < cells; i++) {
    changed[i] = false;
    for(int k = 0; k < 64; k++) {
      uint8_t v = AT(&a->c, i % p->w * 8 + k % 8, i / p->w * 8 + k / 8);
      if(v != cellPixel(p, p->cell[i], k % 8, k / 8)) changed[i] = true;
      now[i][k / 2] = (uint8_t) (k & 1 ? now[i][k / 2] | v : v << 4);
    }
  }
  memcpy(p->used, p->fixed, sizeof p->used);
  for(int i = 0; i < cells; i++) if(!changed[i]) use(p, p->cell[i] & 0x7FF, 1);
  for(int i = 0; i < cells; i++) {
    if(!changed[i]) continue;
    int t = 0;
    while(t < p->tiles && !(p->used[t] && memcmp(p->tile[t], now[i], 32) == 0)) t++;
    if(t == p->tiles) { t = freeTiles(p, 1); memcpy(p->tile[t], now[i], 32); }
    p->cell[i] = (uint16_t) ((p->cell[i] & 0xE000) | t);
  }
}

// What is at `at` in the cartridge now is picture `what`.
static void place(Art* a, int what, uint32_t size) {
  wr32(a->cart + a->table + what * 4, a->at);
  a->at += size + (size & 1);
  if(a->at > MD_LANG_CART - 0x10000) a->ok = false;
}

static void save(Art* a, int what) {
  Pic* p = &a->p;
  if(p->bad) { a->ok = false; return; }
  uint8_t* d = a->data;
  int n;
  if(p->w) {
    wr16(d, (uint32_t) p->w); wr16(d + 2, (uint32_t) (p->w == 18 ? 2 : p->h));   // the plates': of each
    n = 14;
    wr32(d + 4, (uint32_t) n);
    for(int i = 0; i < p->w * p->h; i++, n += 2) wr16(d + n, p->cell[i]);
    wr32(d + 8, (uint32_t) n);
    wr16(d + 12, (uint32_t) p->tiles);
  } else {
    wr16(d, 0x10); wr16(d + 2, (uint32_t) p->tiles);
    n = 8 + p->groups * 6;
    for(int g = 0; g < p->groups; g++) {
      wr16(d + 8 + g * 6, (uint32_t) p->count[g]);
      wr32(d + 10 + g * 6, (uint32_t) n);
      for(int i = 0; i < p->count[g]; i++, n += 8) {
        const Sprite* s = &p->sprite[p->first[g] + i];
        wr16(d + n, (uint16_t) s->y); wr16(d + n + 2, s->size);
        wr16(d + n + 4, s->tile); wr16(d + n + 6, (uint16_t) s->x);
      }
    }
    wr32(d + 4, (uint32_t) n);
  }
  memcpy(d + n, p->tile, (size_t) p->tiles * 32);
  n += p->tiles * 32;
  place(a, what, md_lang_pack(d, n, a->cart + a->at));
}

// ---------------------------------------------------------------------------
// The letters

static void fill(Canvas* c, int x0, int y0, int x1, int y1, uint8_t v) {
  for(int y = y0; y <= y1; y++) for(int x = x0; x <= x1; x++) AT(c, x, y) = v;
}

// Cuts the letters of `text` out of a line of the canvas: columns without ink part them. The
// ink is the colours in `inks`; `keep` leaves them as they are, and everything around.
static bool cut(Art* a, Glyph* to, const char* text, int x0, int y0, int x1, int rows, int top, uint32_t inks, bool keep) {
  int x = x0;
  for(; *text; text++) {
    if(*text == ' ') continue;
    Glyph g = {0};
    bool ink = false;
    while(x <= x1 && !ink) {
      for(int y = 0; y < rows; y++) if(inks >> AT(&a->c, x, y0 + y) & 1) ink = true;
      if(!ink) x++;
    }
    for(; x <= x1 && ink && g.w < 8; x++) {   // none is wider, and a few touch
      ink = false;
      for(int y = 0; y < rows; y++) {
        uint8_t v = AT(&a->c, x, y0 + y);
        if(!(inks >> v & 1)) continue;
        ink = true;
        g.px[top + y][g.w] = keep ? v : 1;
      }
      if(ink) g.w++;
    }
    if(g.w == 0) return false;
    to[(uint8_t) *text] = g;
  }
  return true;
}

static void shape(Glyph* g, int row, int x, const char* bits) {
  for(; *bits; bits++, x++) if(*bits == '1' && x >= 0) { g->px[row][x] = 1; if(x >= g->w) g->w = x + 1; }
}

// The codes of the letters with accents, from kAcutes on.
static const struct { const char* utf8; char base, accent; } kAccents[] = {
  {"á", 'a', '\''}, {"â", 'a', '^'}, {"ã", 'a', '~'}, {"ç", 'c', ','}, {"é", 'e', '\''}, {"ê", 'e', '^'},
  {"í", 'i', '\''}, {"ó", 'o', '\''}, {"ô", 'o', '^'}, {"õ", 'o', '~'}, {"Á", 'A', '\''}, {"Â", 'A', '^'},
  {"Ã", 'A', '~'}, {"Ç", 'C', ','}, {"É", 'E', '\''}, {"Ê", 'E', '^'}, {"Í", 'I', '\''}, {"Ó", 'O', '\''},
  {"Ô", 'O', '^'},
};
enum { kAccentCount = sizeof kAccents / sizeof kAccents[0] };

static int nextCode(const char** text) {
  for(int i = 0; i < kAccentCount; i++) {
    size_t n = strlen(kAccents[i].utf8);
    if(strncmp(*text, kAccents[i].utf8, n) == 0) { *text += n; return kAcutes + i; }
  }
  return (uint8_t) *(*text)++;
}

// The word letters with accents: the letter gives up a row or two that repeat.
static void accentWords(Glyph* g) {
  for(int i = 0; i < kAccentCount; i++) {
    Glyph l = g[(uint8_t) kAccents[i].base], *to = &g[kAcutes + i];
    char accent = kAccents[i].accent;
    bool capital = kAccents[i].base < 'a';
    if(accent == ',') {
      shape(&l, kTop + 7, l.w / 2, "11");
      shape(&l, kTop + 8, l.w / 2 - 1, "11");
      *to = l;
      continue;
    }
    if(kAccents[i].base == 'i') {
      memset(&l, 0, sizeof l);
      shape(&l, kTop - 1, 1, "11");
      shape(&l, kTop, 0, "11");
      for(int y = 2; y < 7; y++) shape(&l, kTop + y, 0, "11");
      *to = l;
      continue;
    }
    for(int gone = capital ? 2 : 1; gone > 0; gone--) {
      int best = kTop + (capital ? 2 : 3);
      for(int y = kTop + 6; y > kTop + 1; y--) if(memcmp(l.px[y], l.px[y - 1], sizeof l.px[y]) == 0) best = y;
      memmove(l.px[1], l.px[0], (size_t) best * sizeof l.px[0]);
      memset(l.px[0], 0, sizeof l.px[0]);
    }
    int mid = l.w / 2;
    if(accent == '\'') { shape(&l, kTop - 1, mid, "11"); shape(&l, kTop, mid - 1, "11"); }
    if(accent == '^') { shape(&l, kTop - 1, mid - 1, "111"); shape(&l, kTop, mid - 2, "11011"); }
    if(accent == '~') { shape(&l, kTop - 1, mid - 2, "01101"); shape(&l, kTop, mid - 2, "10110"); }
    if(kAccents[i].base == 'I') { memset(l.px[kTop - 1], 0, 24); memset(l.px[kTop], 0, 24); shape(&l, kTop - 1, 1, "11"); shape(&l, kTop, 0, "11"); }
    *to = l;
  }
}

typedef struct { uint8_t top, bottom, shadow; int gap, space; } Style;

static int wordWidth(const Glyph* font, const char* text, Style s) {
  int w = 0;
  while(*text) {
    int c = nextCode(&text);
    w += c == ' ' ? s.space : font[c].w + s.gap;
  }
  return w - s.gap;
}

// Words in the game's small letters, 7 rows high from y: the two lowest in the other colour,
// and a shadow under them.
static void word(Art* a, int x, int y, const char* text, Style s) {
  while(*text) {
    int c = nextCode(&text);
    if(c == ' ') { x += s.space; continue; }
    const Glyph* g = &a->word[c];
    if(g->w == 0) a->ok = false;
    for(int r = 0; r < 12; r++) for(int i = 0; i < g->w; i++) {
      if(!g->px[r][i]) continue;
      int at = y + r - kTop;
      AT(&a->c, x + i, at) = r - kTop < 5 ? s.top : s.bottom;
      // An accent casts none: it would join the letter.
      if(s.shadow && !g->px[r + 1][i] && (c < kAcutes || r > kTop)) AT(&a->c, x + i, at + 1) = s.shadow;
    }
    x += g->w + s.gap;
  }
}

static void wordMid(Art* a, int mid, int y, const char* text, Style s) {
  word(a, mid - wordWidth(a->word, text, s) / 2, y, text, s);
}

// A line in one of the fonts (8 wide; 8 or 16 high), in these colours.
static void line(Art* a, bool tall, int x, int y, const char* text, uint8_t outline, uint8_t top, uint8_t bottom) {
  uint8_t code[64];
  int n = md_lang_encode(text, code), h = tall ? 16 : 8;
  const uint8_t of[4] = {0, outline, bottom, top};
  for(int i = 0; i < n; i++) {
    const uint8_t* t = (tall ? a->tall : a->small) + (code[i] - ' ') * h * 4;
    for(int k = 0; k < h * 8; k++) {
      uint8_t v = (uint8_t) (t[k / 2] >> (k & 1 ? 0 : 4) & 15);
      if(v) AT(&a->c, x + i * 8 + k % 8, y + k / 8) = of[v & 3];
    }
  }
}

static int letters(const char* text) {
  uint8_t code[64];
  return md_lang_encode(text, code);
}

static void lineMid(Art* a, bool tall, int mid, int y, const char* text, uint8_t outline, uint8_t top, uint8_t bottom) {
  line(a, tall, mid - letters(text) * 4, y, text, outline, top, bottom);
}

// ---------------------------------------------------------------------------
// The small letters of the plates, the preparation and the shop

static const Style kPlate = {1, 3, 4, 1, 8}, kButton = {15, 14, 7, 2, 8}, kLabel = {15, 14, 7, 1, 6};

static void plate(Art* a, int k) {
  clear(&a->c);
  for(int i = 0; i < 36; i++) for(int y = 0; y < 8; y++) for(int x = 0; x < 8; x++)
    AT(&a->c, i % 18 * 8 + x, i / 18 * 8 + y) = cellPixel(&a->p, a->p.cell[k * 36 + i], x, y);
}

// The plates' picture is 80 maps of 18 x 2 cells in a row.
static void loadPlates(Art* a) {
  loadMap(a, 0xB175C);
  Pic* p = &a->p;
  if(p->bad || p->w != 18 || p->h != 2) { p->bad = true; return; }
  uint32_t cells = rd32(a->data + 4);
  p->h = 160;
  for(int i = 0; i < 18 * 160; i++) p->cell[i] = rd16(a->data + cells + i * 2);
  memset(p->fixed, 0, sizeof p->fixed);
  marks(p);
  keepRest(p);
}

static void cutWords(Art* a) {
  static const struct { int k; const char* text; } kFrom[] = {
    {0, "Australasia"}, {1, "Sydney"}, {2, "Auckland"}, {5, "Britain"}, {7, "Sheffield"},
    {10, "Canada"}, {11, "Toronto"}, {12, "Vancouver"}, {13, "Niagara"}, {15, "Egypt"}, {16, "Hugh Sitton"},
    {18, "Aswan"}, {20, "France"}, {21, "Paris"}, {23, "Bordeaux"}, {24, "Monaco"}, {25, "Germany"},
    {31, "Mykanos"}, {35, "India"}, {36, "Taj Mahal"}, {38, "Delhi"}, {41, "Dublin"}, {43, "Killarney"}, {44, "Limerick"},
    {50, "Japan"}, {54, "Yokohama"}, {57, "Helsinki"}, {59, "Reykjavik"}, {61, "Brazil"}, {72, "Zurich"},
  };
  loadPlates(a);
  if(a->p.bad) { a->ok = false; return; }
  for(size_t i = 0; i < sizeof kFrom / sizeof kFrom[0]; i++) {
    plate(a, kFrom[i].k);
    int x0 = 0, x1 = 143;
    while(x0 < 72 && AT(&a->c, x0, 7) == 0) x0++;
    while(x1 > 72 && AT(&a->c, x1, 7) == 0) x1--;
    if(!cut(a, a->word, kFrom[i].text, x0 + 2, 4, x1 - 2, 7, kTop, 1 << 1 | 1 << 3, false)) a->ok = false;
  }
  // A few capitals the plates don't have, from the controls' names.
  loadGroups(a, 0xB87D0, 0xB8D38);
  if(a->p.bad) { a->ok = false; return; }
  showGroup(a, 52);
  if(!cut(a, a->word, "UP", 0, 3, 43, 7, kTop, 1 << 14 | 1 << 15, false)) a->ok = false;
  if(!cut(a, a->word, "DOWN", 0, 41, 43, 7, kTop, 1 << 14 | 1 << 15, false)) a->ok = false;
  Glyph* q = &a->word['Q'];
  *q = a->word['O'];
  shape(q, kTop + 4, 3, "1");
  shape(q, kTop + 5, 3, "11");
  shape(q, kTop + 6, 4, "111");
  static const char* const kQ[6] = {".11111.", "11...11", "11...11", ".111111", ".....11", ".....11"};
  for(int y = 0; y < 6; y++) shape(&a->word['q'], kTop + 1 + y, 0, kQ[y]);
  shape(&a->word['.'], kTop + 5, 0, "11");
  shape(&a->word['.'], kTop + 6, 0, "11");
  accentWords(a->word);
}

// The plates: the countries' and the cities'.
static const struct { int k; const char* text; } kPlates[] = {
  {0, "Australásia"}, {5, "Reino Unido"}, {6, "Londres"}, {8, "Lago Ness"}, {10, "Canadá"}, {13, "Niágara"},
  {15, "Egito"}, {18, "Assuã"}, {19, "Abu Simbel"}, {20, "França"}, {24, "Mônaco"}, {25, "Alemanha"},
  {27, "Baviera"}, {28, "Colônia"}, {29, "Munique"}, {30, "Grécia"}, {31, "Mykonos"}, {32, "Atenas"},
  {34, "Meteora"}, {35, "Índia"}, {37, "Bombaim"}, {38, "Délhi"}, {39, "Forte Amber"}, {40, "Irlanda"},
  {45, "Itália"}, {47, "Roma"}, {48, "Sicília"}, {49, "Florença"}, {50, "Japão"}, {51, "Quioto"},
  {52, "Tóquio"}, {55, "Escandinávia"}, {56, "Copenhague"}, {57, "Helsinque"}, {58, "Estocolmo"},
  {60, "América do Sul"}, {61, "Brasil"}, {63, "México"}, {65, "Espanha"}, {68, "Andaluzia"}, {69, "Sevilha"},
  {70, "Suíça"}, {71, "Genebra"}, {72, "Zurique"}, {73, "Lucerna"}, {74, "Grindelwald"}, {75, "EUA"},
  {78, "Nova York"}, {79, "São Francisco"},
};

enum { kPlateCount = sizeof kPlates / sizeof kPlates[0] };

static void drawPlates(Art* a) {
  enum { kSide = 14 };
  loadPlates(a);
  if(a->p.bad) { a->ok = false; return; }
  // A frame's left side, from the first plate: the right one is its mirror image.
  uint8_t side[16][kSide];
  plate(a, 0);
  int left = 0;
  while(left < 72 && AT(&a->c, left, 7) == 0) left++;
  for(int y = 0; y < 16; y++) for(int x = 0; x < kSide; x++) {
    uint8_t v = AT(&a->c, left + x, y);
    side[y][x] = y >= 4 && y <= 11 && x >= 2 ? (y < 9 ? 7 : 8) : v;
  }
  Pic* p = &a->p;
  static bool changed[80];
  memset(changed, 0, sizeof changed);
  for(size_t i = 0; i < kPlateCount; i++) changed[kPlates[i].k] = true;
  memcpy(p->used, p->fixed, sizeof p->used);
  for(int i = 0; i < 80 * 36; i++) if(!changed[i / 36]) use(p, p->cell[i] & 0x7FF, 1);
  for(size_t i = 0; i < kPlateCount; i++) {
    int w = wordWidth(a->word, kPlates[i].text, kPlate), x0 = 66;
    while(x0 > 2 && 144 - 2 * x0 < w + 14) x0 -= 8;
    // Of the places near the middle, the one that shares the most tiles with the others: the
    // letters are 8 wide.
    int best = 99, shift = 0;
    for(int pass = 0; pass < 8; pass++) {
      int by = pass == 7 ? shift : pass & 1 ? -(pass + 1) / 2 : pass / 2, fresh = 0;
      clear(&a->c);
      for(int y = 0; y < 16; y++) for(int x = x0; x < 72; x++)
        AT(&a->c, x, y) = AT(&a->c, 143 - x, y) = side[y][x - x0 < kSide ? x - x0 : kSide - 1];
      word(a, 72 - w / 2 + by, 4, kPlates[i].text, kPlate);
      for(int c = 0; c < 36; c++) {
        putTile(p, kMostTiles - 1, &a->c, c % 18 * 8, c / 18 * 8);
        int t = 0;
        while(t < p->tiles && !(p->used[t] && memcmp(p->tile[t], p->tile[kMostTiles - 1], 32) == 0)) t++;
        if(t == p->tiles) {
          fresh++;
          if(pass < 7) continue;
          t = freeTiles(p, 1);
          memcpy(p->tile[t], p->tile[kMostTiles - 1], 32);
        }
        if(pass == 7) { uint16_t* to = &p->cell[kPlates[i].k * 36 + c]; *to = (uint16_t) ((*to & 0xE000) | t); }
      }
      if(pass < 7 && fresh < best) { best = fresh; shift = by; }
    }
  }
  save(a, P_PLATES);
}

// The race's preparation: the buttons, the gear box, the units and the controls.
static void drawSetup(Art* a) {
  loadGroups(a, 0xB87D0, 0xB8D38);
  Pic* p = &a->p;
  if(p->bad) { a->ok = false; return; }
  int before = p->tiles;
  static const char* const kButtons[5] = {"CORRIDA", "PILOTO", "CÂMBIO", "UNIDADE", "CONTROLE"};
  // The five are group 0; the lit ones are frames around nothing.
  showGroup(a, 0);
  for(int i = 0; i < 5; i++) {
    fill(&a->c, 47, i * 16 + 4, 152, i * 16 + 8, 12);
    fill(&a->c, 47, i * 16 + 9, 152, i * 16 + 12, 8);
    wordMid(a, 100, i * 16 + 4, kButtons[i], kButton);
  }
  keepGroup(a, 0);
  showGroup(a, 6);
  for(int i = 0; i < 2; i++) {
    int x = 24 + i * 88;
    fill(&a->c, x + 2, 68, x + 61, 75, 12);
    fill(&a->c, x + 2, 76, x + 61, 84, 8);
    wordMid(a, x + 32, 68, "Câmbio", kLabel);
    wordMid(a, x + 32, 77, i == 0 ? "Manual" : "Auto", kLabel);
  }
  keepGroup(a, 6);
  // KPH: the M of MPH in the P's place.
  showGroup(a, 9);
  int at = 54 + 20;
  while(at > 54 && AT(&a->c, at - 1, 14) != 12) at--;
  for(int y = 13; y <= 28; y++) for(int x = 0; x < 8; x++) {
    // The K's right side and the M's left share no column: the cells are 8 wide.
    AT(&a->c, at + 8 + x, y + 48) = AT(&a->c, at + x, y);
  }
  keepGroup(a, 9);
  showGroup(a, 51);
  fill(&a->c, 11, 76, 60, 80, 12);
  fill(&a->c, 11, 81, 60, 84, 8);
  wordMid(a, 36, 76, "TIPO", kButton);
  keepGroup(a, 51);
  // The controls: four on the left, three on the right; a dash joins each to the pad.
  static const char* const kControls[4][7] = {
    {"SOBE", "ESQ.", "REDUZ", "DIR.", "NITRO", "ACEL.", "FREIO"},
    {"SOBE", "ESQ.", "REDUZ", "DIR.", "NITRO", "FREIO", "ACEL."},
    {"ACEL.", "ESQ.", "FREIO", "DIR.", "NITRO", "SOBE", "REDUZ"},
    {"ACEL.", "SOBE", "FREIO", "REDUZ", "DIR.", "ESQ.", "NITRO"},
  };
  static const int kDash[7] = {3, 22, 41, 60, 9, 31, 53};
  for(int g = 0; g < 4; g++) {
    showGroup(a, 52 + g);
    // Its first sprite, the lit number, stays as it is.
    const Sprite* s = &p->sprite[p->first[52 + g]];
    fill(&a->c, s->x, s->y, s->x + 23, s->y + 15, 0);
    int edge[7];
    for(int i = 0; i < 7; i++) {
      int y = kDash[i], x = i < 4 ? 47 : 152;
      while(i < 4 ? x > 30 && AT(&a->c, x, y) != 15 : x < 170 && AT(&a->c, x, y) != 15) x += i < 4 ? -1 : 1;
      edge[i] = i < 4 ? x - 3 : x + 3;
    }
    fill(&a->c, -8, -8, edge[0] - 1, 71, 0);
    fill(&a->c, edge[4] + 1, -8, 215, 71, 0);
    for(int i = 0; i < 7; i++) {
      const char* t = kControls[g][i];
      int w = wordWidth(a->word, t, kLabel);
      word(a, i < 4 ? edge[i] - 2 - w : edge[i] + 4, kDash[i] - 4, t, kLabel);
    }
    putGroup(a, 52 + g, 1);
  }
  if(p->tiles > before + 8) p->bad = true;
  save(a, P_SETUP);
  // Both packed parts are in the first now; the second one is empty.
  a->cart[a->at] = 0;
  place(a, P_SETUP2, 2);

  // The name's letters: END, in two cells of its own.
  loadMap(a, 0xBA928);
  if(p->bad) { a->ok = false; return; }
  showMap(a);
  static const char* const kFim[5] = {"###.#.#...#", "#...#.##.##", "##..#.#.#.#", "#...#.#...#", "#...#.#...#"};
  int cell = 0;
  while(cell < p->w * p->h && (p->cell[cell] & 0x7FF) != 39) cell++;
  if(cell == p->w * p->h) { a->ok = false; return; }
  int x0 = cell % p->w * 8, y0 = cell / p->w * 8;
  fill(&a->c, x0, y0, x0 + 15, y0 + 7, 0);
  for(int y = 4; y >= 0; y--) for(int x = 0; x < 11; x++) {
    if(kFim[y][x] != '#') continue;
    AT(&a->c, x0 + 2 + x, y0 + 2 + y) = 1;
    if(y == 4 || kFim[y + 1][x] != '#') AT(&a->c, x0 + 2 + x, y0 + 3 + y) = 12;
  }
  putMap(a);
  save(a, P_NAME);
}

static void drawShop(Art* a) {
  static const char* const kTitles[9] = {"Motor", "Pneus Chuva", "Pneus Secos", "Câmbio", "Nitro",
    "Prot. Lateral", "Prot. Traseira", "Prot. Frontal", "Pintura"};
  loadGroups(a, 0xB4C0C, 0);
  if(a->p.bad) { a->ok = false; return; }
  showGroup(a, 1);
  fill(&a->c, -8, 80, 38, 87, 0);
  Style s = kLabel;
  s.shadow = 0;
  word(a, 34 - wordWidth(a->word, "Saldo", s), 80, "Saldo", s);
  keepGroup(a, 1);
  for(int i = 0; i < 9; i++) {
    int g = 4 + i;
    Pic* p = &a->p;
    // The title's sprites are the last three, 32 x 8 each from (0, 4): the game counts on that.
    Sprite* title = &p->sprite[p->first[g] + p->count[g] - 3];
    if(p->count[g] < 3 || title->x != 0 || title->y != 4 || title[2].x != 64) { a->ok = false; return; }
    clear(&a->c);
    Style t = kLabel;
    if(wordWidth(a->word, kTitles[i], t) > 96) t.space = 4;
    // One with an accent a row lower: there is nothing above to draw it in.
    wordMid(a, 48, strchr(kTitles[i], '\xC3') ? 5 : 4, kTitles[i], t);
    for(int j = 0; j < 12; j++) putTile(p, (title[j / 4].tile & 0x7FF) + j % 4, &a->c, j * 8, 4);
  }
  save(a, P_SHOP);
}

// ---------------------------------------------------------------------------
// The menus

enum { kTallFont = 1, kSmallFont = 0 };

// A box of the options with its title, 24 high from (x0, 20), made from the old one.
static void titledBox(Art* a, int g, const char* text) {
  showGroup(a, g);
  Canvas* c = &a->c;
  int left = 80;
  while(left < 140 && AT(c, left, 31) == 0) left++;
  uint8_t side[24][11];
  for(int y = 0; y < 24; y++) for(int x = 0; x < 11; x++) side[y][x] = AT(c, left + x, 20 + y);
  fill(c, 80, 20, 250, 43, 0);
  int w = (letters(text) * 8 + 24) / 2, x0 = 160 - w;
  for(int y = 0; y < 24; y++) for(int x = x0; x < 160; x++) {
    uint8_t v = side[y][x - x0 < 10 ? x - x0 : 10];
    if(y >= 4 && y <= 19 && x - x0 >= 9) v = side[y][8];
    AT(c, x, 20 + y) = AT(c, 319 - x, 20 + y) = v;
  }
  lineMid(a, kTallFont, 160, 24, text, 7, 11, 10);
  putGroup(a, g, 0);
}

static void menuLine(Art* a, int y, const char* text) { lineMid(a, kTallFont, 160, y, text, 1, 3, 2); }

// Moves a pair of arrows to each side of a text of `width`.
static void arrows(Art* a, int g, int width) {
  Pic* p = &a->p;
  if(p->count[g] != 2) { p->bad = true; return; }
  p->sprite[p->first[g]].x = (int16_t) (160 - width / 2 - 15);
  p->sprite[p->first[g] + 1].x = (int16_t) (160 + width / 2 + 7);
}

static void drawOptions(Art* a) {
  loadGroups(a, 0xBACC8, 0);
  Pic* p = &a->p;
  if(p->bad || p->groups < 24) { a->ok = false; return; }
  for(int i = 0; i < 2; i++) {
    clear(&a->c);
    menuLine(a, 12, i == 0 ? "1 JOGADOR" : "2 JOGADORES");   // the whole line with its number
    putGroup(a, i, 0);
  }
  clear(&a->c);
  menuLine(a, 32, "DIFICULDADE");
  menuLine(a, 52, "SOM");
  menuLine(a, 72, "CONTINUAR");
  menuLine(a, 92, "JOGAR");
  putGroup(a, 2, 0);
  arrows(a, 3, 88); arrows(a, 4, 88); arrows(a, 5, 24); arrows(a, 6, 72); arrows(a, 7, 40);
  titledBox(a, 8, "DIFICULDADE");
  static const char* const kLevels[3] = {"AMADOR", "PROFISSIONAL", "CAMPEONATO"};
  for(int i = 0; i < 3; i++) { clear(&a->c); menuLine(a, 68, kLevels[i]); putGroup(a, 9 + i, 0); }
  clear(&a->c);
  menuLine(a, 20, "SOM DA CORRIDA");
  menuLine(a, 52, "TESTE DE MÚSICA");
  menuLine(a, 84, "TESTE DE EFEITOS");
  putGroup(a, 12, 0);
  arrows(a, 13, 112); arrows(a, 14, 120); arrows(a, 15, 128);
  titledBox(a, 16, "SOM DA CORRIDA");
  clear(&a->c); menuLine(a, 68, "EFEITOS"); putGroup(a, 17, 0);
  clear(&a->c); menuLine(a, 68, "MÚSICA"); putGroup(a, 18, 0);
  titledBox(a, 19, "TESTE DE MÚSICA");
  titledBox(a, 20, "TESTE DE EFEITOS");
  clear(&a->c);
  menuLine(a, 32, "SENHA");
  menuLine(a, 72, "ESCOLHER PAÍS");
  putGroup(a, 21, 0);
  arrows(a, 22, 40); arrows(a, 23, 104);
  save(a, P_OPTIONS);
}

static void drawTitles(Art* a) {
  // The password: its words are placed by the code (kWords).
  loadGroups(a, 0xAC0C6, 0);
  if(a->p.bad) { a->ok = false; return; }
  static const char* const kPassword[3] = {"SENHA", "DIGITE A", "INVÁLIDA"};
  for(int i = 0; i < 3; i++) {
    clear(&a->c);
    line(a, kTallFont, 0, 0, kPassword[i], 1, 3, 2);
    putGroup(a, 38 + i, 0);
  }
  // END, at (188, 60); DEL stays, as keyboards here have it.
  showGroup(a, 0);
  Pic* p = &a->p;
  fill(&a->c, 188, 60, 211, 67, 0);
  line(a, kSmallFont, 188, 60, "FIM", 1, 3, 2);
  for(int i = 0; i < p->count[0]; i++) {
    const Sprite* s = &p->sprite[p->first[0] + i];
    if(s->x != 188 || s->y != 60) continue;
    for(int k = 0; k < 3; k++) putTile(p, (s->tile & 0x7FF) + k, &a->c, 188 + k * 8, 60);
  }
  save(a, P_PASSWORD);

  loadGroups(a, 0xBC5B2, 0);
  clear(&a->c);
  line(a, kTallFont, 12, 0, "ESCOLHA O PAÍS", 12, 14, 13);
  putGroup(a, 0, 0);
  save(a, P_COUNTRY);

  loadGroups(a, 0xB71CE, 0);
  clear(&a->c);
  line(a, kTallFont, 12, 0, "VOCÊ NÃO SE CLASSIFICOU", 1, 3, 2);
  putGroup(a, 0, 0);
  save(a, P_FAILED);

  loadGroups(a, 0xB6B70, 0);
  clear(&a->c); lineMid(a, kTallFont, 48, 0, "RESULTADO DA PROVA", 1, 11, 10); putGroup(a, 0, 0);
  clear(&a->c); lineMid(a, kTallFont, 72, 0, "CLASSIFICAÇÃO", 1, 11, 10); putGroup(a, 1, 0);
  clear(&a->c); line(a, kSmallFont, -8, 0, "TEMPO", 1, 11, 10); putGroup(a, 2, 0);
  save(a, P_RESULTS);
}

// The course before the race: "LENGTH  .  MILES" and "LAPS" are tiles after the ten digits,
// placed by the code (kWords).
static void drawPreview(Art* a) {
  loadMap(a, 0xB3788);
  Pic* p = &a->p;
  if(p->bad || p->tiles < 30) { a->ok = false; return; }
  uint8_t point[32];
  memcpy(point, p->tile[22], 32);
  clear(&a->c);
  line(a, kSmallFont, 0, 0, "VOLTASDIST.     MILHAS", 1, 3, 2);
  p->tiles = 32;
  for(int i = 0; i < 22; i++) putTile(p, 10 + i, &a->c, i * 8, 0);
  memcpy(p->tile[10 + 6 + 7], point, 32);
  save(a, P_PREVIEW);

  // WEATHER and TIME over their boxes.
  loadMap(a, 0xB38AA);
  showMap(a);
  static const struct { int x, w; const char* text; } kHeads[2] = {{4, 56, "CLIMA"}, {74, 31, "HORA"}};
  for(int i = 0; i < 2; i++) {
    int x0 = kHeads[i].x, x1 = x0 + kHeads[i].w;
    int mid = x0 + (kHeads[i].w + 1) / 2, half = letters(kHeads[i].text) * 4;
    for(int y = 0; y < 16; y++) for(int x = x0; x < x1; x++) {
      bool between = x >= mid - half && x < mid + half;   // the light behind the letters
      AT(&a->c, x, y) = y < 4 ? 0 : y < 10 && between ? 4 : 7;
    }
    for(int y = 4; y < 16; y++) if(y == 4) { AT(&a->c, x0, y) = AT(&a->c, x1 - 1, y) = 0; }
    lineMid(a, kTallFont, mid, 0, kHeads[i].text, 10, 3, 3);
  }
  putMap(a);
  save(a, P_SKY);
}

// The title: the letters of PRESENTS and PRESS START.
static void drawTitle(Art* a) {
  loadMap(a, 0xA86A8);
  if(a->p.bad) { a->ok = false; return; }
  showMap(a);
  const uint32_t inks = 1 << 1 | 1 << 3;
  if(!cut(a, a->title, "PRESENTS", 112, 11, 190, 7, 0, inks, true)) a->ok = false;
  if(!cut(a, a->title, "PRESS START", 100, 103, 205, 7, 0, inks, true)) a->ok = false;
  fill(&a->c, 112, 11, 190, 17, 0);
  fill(&a->c, 100, 103, 205, 109, 0);
  static const struct { int mid, y; const char* text; } kLines[2] = {{150, 11, "APRESENTA"}, {152, 103, "APERTE START"}};
  for(int i = 0; i < 2; i++) {
    int w = 0;
    for(const char* t = kLines[i].text; *t; t++) w += *t == ' ' ? 8 : a->title[(uint8_t) *t].w + 1;
    int x = kLines[i].mid - w / 2;
    for(const char* t = kLines[i].text; *t; t++) {
      if(*t == ' ') { x += 8; continue; }
      const Glyph* g = &a->title[(uint8_t) *t];
      for(int y = 0; y < 7; y++) for(int k = 0; k < g->w; k++) if(g->px[y][k]) AT(&a->c, x + k, kLines[i].y + y) = g->px[y][k];
      x += g->w + 1;
    }
  }
  putMap(a);
  save(a, P_TITLE);
}

// ---------------------------------------------------------------------------
// The ending screens

// The big slanted letters, each in one piece: where, by its leftmost pixel. In the first
// ending's picture and (end 3) the champion's.
static const struct { char c; uint8_t end3, y; int16_t x; } kItalics[] = {
  {'C', 0, 4, 39}, {'O', 0, 4, 50}, {'N', 0, 4, 61}, {'R', 0, 4, 84}, {'A', 0, 4, 95}, {'T', 0, 4, 109},
  {'I', 0, 4, 153}, {'S', 0, 4, 183}, {'!', 0, 4, 198}, {'D', 0, 110, 125}, {'V', 0, 110, 158},
  {'E', 0, 110, 167}, {'P', 1, 175, 183}, {'M', 1, 175, 167},
};

static void cutItalics(Art* a, int end3) {
  static int stack[4000];
  static bool seen[16][480];
  for(size_t i = 0; i < sizeof kItalics / sizeof kItalics[0]; i++) {
    if(kItalics[i].end3 != end3) continue;
    Glyph* g = &a->italic[(uint8_t) kItalics[i].c];
    int x0 = kItalics[i].x, y0 = kItalics[i].y, n = 0;
    memset(seen, 0, sizeof seen);
    memset(g, 0, sizeof *g);
    // Its lowest pixel in that column (the mark's point is another piece).
    for(int y = kItalics[i].c == '!' ? 8 : 10; y >= 0; y--) if(AT(&a->c, x0, y0 + y) == 5) { stack[n++] = y * 480 + x0; seen[y][x0] = true; break; }
    while(n) {
      int at = stack[--n], x = at % 480, y = at / 480;
      if(x - x0 >= 24 || x < x0) continue;
      g->px[kItalicTop + y][x - x0] = 1;
      if(x - x0 >= g->w) g->w = x - x0 + 1;
      static const int kStep[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
      for(int k = 0; k < 4; k++) {
        int nx = x + kStep[k][0], ny = y + kStep[k][1];
        if(ny < 0 || ny > 10 || nx < 0 || seen[ny][nx] || AT(&a->c, nx, y0 + ny) != 5) continue;
        seen[ny][nx] = true;
        stack[n++] = ny * 480 + nx;
      }
    }
    if(g->w == 0) a->ok = false;
  }
}

static void finishItalics(Art* a) {
  Glyph* g = a->italic;
  // The mark's point, two rows below it.
  shape(&g['!'], kItalicTop + 10, 0, "111");
  // B: the upper half of P twice, the lower one further left, as the letters slant.
  Glyph b = {0}, *p = &g['P'];
  for(int y = 0; y < 6; y++) for(int x = 0; x < p->w; x++) if(p->px[kItalicTop + y][x]) {
    b.px[kItalicTop + y][x] = 1;
    if(x >= 2 && y > 0) b.px[kItalicTop + y + 5][x - 2] = 1;
  }
  for(int x = 0; x < 24; x++) for(int y = 0; y < 17; y++) if(b.px[y][x] && x >= b.w) b.w = x + 1;
  g['B'] = b;
  for(int i = 0; i < kAccentCount; i++) {
    Glyph l = g[(uint8_t) kAccents[i].base];
    if(kAccents[i].base >= 'a' || l.w == 0) continue;
    int mid = 8;
    if(kAccents[i].accent == '\'') { shape(&l, 0, mid + 1, "111"); shape(&l, 1, mid, "111"); }
    if(kAccents[i].accent == '^') { shape(&l, 0, mid, "111"); shape(&l, 1, mid - 1, "11011"); }
    if(kAccents[i].accent == '~') { shape(&l, 0, mid - 1, "111001"); shape(&l, 1, mid - 2, "100111"); }
    g[kAcutes + i] = l;
  }
}

// A line in them, centred: ink 5, and `under` as the shadow below and to the right.
static void italics(Art* a, int mid, int y, const char* text, uint8_t under) {
  static bool ink[18][440];
  for(int pass = 0, x = 0; pass < 2; pass++) {
    int edge[18], start = pass == 0 ? 60 : mid + 60 - (x - 60) / 2;
    memset(ink, 0, sizeof ink);
    for(int r = 0; r < 18; r++) edge[r] = -1;
    x = start;
    bool space = false;
    int right = start;
    for(const char* t = text; *t;) {
      int c = nextCode(&t);
      if(c == ' ') { space = true; continue; }
      const Glyph* g = &a->italic[c];
      if(g->w == 0) a->ok = false;
      // As near as it goes to the letter before, in any two rows next to each other.
      int at = start;
      for(int r = kItalicTop; r < 14; r++) for(int k = 0; k < g->w; k++) if(g->px[r][k]) {
        for(int q = r - 1; q <= r + 1; q++) if(q >= kItalicTop && q < 14 && edge[q] >= 0 && edge[q] + 3 + (space ? 7 : 0) - k > at) at = edge[q] + 3 + (space ? 7 : 0) - k;
        break;
      }
      for(int r = 0; r < 14; r++) for(int k = 0; k < g->w; k++) if(g->px[r][k] && at + k < 440) {
        ink[r][at + k] = true;
        edge[r] = at + k;
        if(at + k > right) right = at + k;
      }
      space = false;
    }
    x = right;
  }
  for(int shadow = 1; shadow >= 0; shadow--)
    for(int r = 0; r < 14; r++) for(int x = 0; x < 438; x++) if(ink[r][x]) {
      int px = x - 60, py = y + r - kItalicTop;
      if(shadow) AT(&a->c, px, py + 1) = AT(&a->c, px, py + 2) = AT(&a->c, px + 1, py + 1) = AT(&a->c, px + 1, py + 2) = under;
      else AT(&a->c, px, py) = 5;
    }
}

// The rows as they are without the text: the stars behind it repeat every 32 pixels.
static void bare(Art* a, int y0, int y1, int x0, int x1) {
  for(int y = y0; y <= y1; y++) for(int x = x0; x <= x1; x++) AT(&a->c, x, y) = AT(&a->c, x % 32, y);
}

static void drawEndings(Art* a) {
  for(int i = 0; i < 2; i++) {
    loadMap(a, i == 0 ? 0xA4958 : 0xA7C3E);
    if(a->p.bad) { a->ok = false; return; }
    showMap(a);
    cutItalics(a, i);
  }
  finishItalics(a);
  bare(a, 12, 28, 64, 255);
  bare(a, 152, 191, 64, 255);
  italics(a, 159, 14, "PARABÉNS!!", 4);
  italics(a, 159, 159, "VOCÊ É O NOVO", 4);
  italics(a, 159, 177, "CAMPEÃO", 4);
  putMap(a);
  save(a, P_END3);
  for(int i = 0; i < 2; i++) {
    const uint8_t under = i == 0 ? 8 : 6;
    const Style kPlain = {5, 5, 5, 1, 8}, kLevel = {under, under, 5, 1, 8};
    loadMap(a, i == 0 ? 0xA4958 : 0xA6426);
    if(a->p.bad) { a->ok = false; return; }
    showMap(a);
    // The second's lines: the greeting one row lower, the rest 32 higher than the first's.
    int mid = i == 0 ? 124 : 158, first = i == 0 ? 4 : 5, drive = i == 0 ? 110 : 142, level = i == 0 ? 151 : 168, width = a->p.w * 8 - 1;
    while(first < 12) {   // where the greeting is
      bool any = false;
      for(int x = 32; x < width; x++) if(AT(&a->c, x, first) == 5) any = true;
      if(any) break;
      first++;
    }
    fill(&a->c, 32, first, width, first + 12, 0);
    while(drive < 160) {
      int n = 0;
      for(int x = 0; x <= width; x++) if(AT(&a->c, x, drive) == 5) n++;
      if(n > 0 && n < width / 2) break;
      drive++;
    }
    fill(&a->c, 0, drive, width, a->p.h * 8 - 1, 0);
    italics(a, mid, first, "PARABÉNS!!", under);
    italics(a, mid, drive + (i == 0 ? 0 : 1), "ÓTIMA CORRIDA", under);
    wordMid(a, mid, level, "AGORA TENTE O", kPlain);
    const char *text = "NÍVEL ", *which = i == 0 ? "PROFISSIONAL" : "CAMPEONATO";
    int w = wordWidth(a->word, text, kPlain) + 1, x = mid - (w + wordWidth(a->word, which, kLevel)) / 2;
    word(a, x, level + 16, text, kPlain);
    word(a, x + w, level + 16, which, kLevel);
    putMap(a);
    save(a, i == 0 ? P_END1 : P_END2);
  }
}

// ---------------------------------------------------------------------------
// The race

// The speech balloons' letters, from the balloons: which group, line and text.
static const struct { uint8_t group, row; const char* text; } kSpeech[] = {
  {11, 3, "BANZAI"}, {13, 3, "EAT"}, {13, 9, "DIRT"}, {14, 9, "GO"},
  {17, 3, "CRASH"}, {19, 3, "OUCH"}, {20, 3, "MOVE"}, {21, 3, "LOSER"}, {24, 9, "DUST"},
  {16, 9, "RIP"},
};

static void cutSpeech(Art* a) {
  for(size_t i = 0; i < sizeof kSpeech / sizeof kSpeech[0]; i++) {
    int g = kSpeech[i].group, x0 = g == 14 ? 21 : g < 19 ? 19 : g == 21 ? -50 : -53;   // past the balloon's edge
    showGroup(a, g);
    if(!cut(a, a->balloon, kSpeech[i].text, x0, kSpeech[i].row, x0 + 33, 5, kTop, 1 << 5, false)) a->ok = false;
  }
  Glyph* f = a->balloon;
  f['!'] = (Glyph) {0};
  for(int y = 0; y < 5; y++) if(y != 3) shape(&f['!'], kTop + y, 0, "11");
  f[','] = (Glyph) {0};
  shape(&f[','], kTop + 4, 0, "11"); shape(&f[','], kTop + 5, 0, "1");
  f['Q'] = f['O'];
  shape(&f['Q'], kTop + 4, 3, "11");
  for(int i = 0; i < kAccentCount; i++) {
    if(kAccents[i].base >= 'a') continue;
    Glyph l = f[(uint8_t) kAccents[i].base];
    int mid = l.w / 2;
    // A row less for the letter, and the accent over a gap.
    for(int y = kTop + 3; y > kTop; y--) memcpy(l.px[y], l.px[y - 1], sizeof l.px[0]);
    memset(l.px[kTop], 0, sizeof l.px[0]);
    if(kAccents[i].accent == '\'') shape(&l, kTop - 1, mid, "11");
    if(kAccents[i].accent == '^') shape(&l, kTop - 1, mid - 1, "111");
    f[kAcutes + i] = l;
  }
}

static void say(Art* a, int x0, int y, const char* text) {
  const Style s = {5, 5, 0, 1, 4};
  int x = x0 + 20 - (wordWidth(a->balloon, text, s)) / 2;
  while(*text) {
    int c = nextCode(&text);
    if(c == ' ') { x += s.space; continue; }
    const Glyph* g = &a->balloon[c];
    if(g->w == 0) a->ok = false;
    for(int r = 0; r < 8; r++) for(int i = 0; i < g->w; i++) if(g->px[r][i]) AT(&a->c, x + i, y + r - kTop) = 5;
    x += g->w + s.gap;
  }
}

static void drawMessages(Art* a) {
  loadGroups(a, 0xA0376, 0);
  Pic* p = &a->p;
  if(p->bad || p->groups < 26) { a->ok = false; return; }
  int before = p->tiles;
  cutSpeech(a);
  // The race sends each one's first 18 tiles (15 for the 40 x 24 ones) from its place: none
  // may take more, or others' places.
  p->sprite[p->first[0] + 1].x = 32;
  clear(&a->c);
  lineMid(a, kSmallFont, 32, 0, "FIM DA", 5, 11, 11);
  lineMid(a, kSmallFont, 32, 8, "CORRIDA", 5, 11, 11);
  for(int i = 0; i < 2; i++) p->sprite[p->first[0] + i].x = (int16_t) (p->sprite[p->first[0] + i].x + 4);
  for(int i = 0; i < 2; i++) {
    Sprite* s = &p->sprite[p->first[0] + i];
    for(int k = 0; k < 8; k++) putTile(p, (s->tile & 0x7FF) + k, &a->c, i * 32 + k / 2 * 8, k % 2 * 8);
  }
  for(int g = 1; g < 3; g++) {
    // The digit's place, then LAPS and LEFT.
    Sprite* s = &p->sprite[p->first[g]];
    clear(&a->c);
    line(a, kTallFont, 0, 0, "VOLTAS", 5, 11, 11);
    for(int i = 1; i < 3; i++)
      for(int k = 0; k < 8; k++) putTile(p, (s[i].tile & 0x7FF) + k, &a->c, (i - 1) * 32 + k / 2 * 8, k % 2 * 8);
    s[0].x = 12; s[1].x = 28; s[2].x = 60;
  }
  clear(&a->c);
  lineMid(a, kSmallFont, 32, 0, "ÚLTIMA", 5, 11, 11);
  lineMid(a, kSmallFont, 32, 8, "VOLTA", 5, 11, 11);
  keepGroup(a, 3);
  clear(&a->c);
  line(a, kTallFont, -16, 5, "VAI!", 5, 11, 11);
  keepGroup(a, 7);
  clear(&a->c);
  line(a, kSmallFont, -20, 8, "TURBO", 5, 11, 11);
  keepGroup(a, 9);
  showGroup(a, 10);
  fill(&a->c, -20, 0, 19, 7, 0);
  line(a, kSmallFont, -20, 0, "GRANA", 5, 11, 11);
  // The sign below starts at row 8.
  keepGroup(a, 10);
  static const struct { uint8_t g; const char *one, *two; } kSays[] = {
    {12, "PISA!", NULL}, {13, "COME", "TERRA!!"}, {14, "VAMOS", "LÁ!"}, {15, "SAI DO", "MEIO"},
    {16, "MANDA", "BALA!!"}, {17, "VAI", "BATER!!"}, {18, "SEU", "MANÉ!!"}, {19, "AAAI!!!!", NULL},
    {20, "ANDA", "LOGO!"}, {21, "OTÁRIO", NULL}, {22, "QUEIMA", "PNEU"}, {23, "SAI DA", "PISTA!!"},
    {24, "COME", "POEIRA!"}, {25, "E AÍ,", "CARA!!"},
  };
  for(size_t i = 0; i < sizeof kSays / sizeof kSays[0]; i++) {
    int g = kSays[i].g, x0 = g < 19 ? 16 : -56;
    // An empty balloon 40 wide: BANZAI's, OUCH's, CRASH's or BURN RUBBER's.
    showGroup(a, kSays[i].two ? (g < 19 ? 16 : 22) : (g < 19 ? 11 : 19));
    if(kSays[i].two) { fill(&a->c, x0 + 2, 3, x0 + 37, 13, 12); fill(&a->c, x0 + 1, 4, x0 + 38, 12, 12); }
    else fill(&a->c, x0 + 1, 3, x0 + 38, 7, 12);
    if(kSays[i].two) {
      say(a, x0, 3, kSays[i].one);
      say(a, x0, strchr(kSays[i].two, '\xC3') ? 10 : 9, kSays[i].two);
    } else say(a, x0, 3 + (strchr(kSays[i].one, '\xC3') != NULL), kSays[i].one);
    // Into the tiles of this one: all have them in the same places.
    keepGroup(a, g);
  }
  if(p->tiles != before) p->bad = true;
  save(a, P_MESSAGES);

  // PRESS START over the demo, and PAUSE: the letters top to bottom.
  static const struct { uint32_t at; int what; const char* text; } kBanners[2] = {
    {0xA0000, P_DEMO, "TECLESTART"}, {0xA0096, P_PAUSE, "PAUSA"},
  };
  for(int i = 0; i < 2; i++) {
    int n = md_lang_unpack(a->rom, kBanners[i].at, a->data, sizeof a->data), many = (int) strlen(kBanners[i].text);
    if(n < 14 || rd16(a->data + 12) < many * 2) { a->ok = false; return; }
    clear(&a->c);
    line(a, kTallFont, 0, 0, kBanners[i].text, 5, 11, 11);
    for(int k = 0; k < many * 2; k++) {
      putTile(p, 0, &a->c, k / 2 * 8, k % 2 * 8);
      memcpy(a->data + rd32(a->data + 8) + k * 32, p->tile[0], 32);
    }
    place(a, kBanners[i].what, md_lang_pack(a->data, n, a->cart + a->at));
  }
}

// VOLTA in the four tiles between the dashboard's edge and the lap's number, where LAP and a
// space were: letters narrower than the game's. A row per string.
static const char* const kVolta[5] = {
  "11.11..111..11...1111..111.....",
  "11.11.11.11.11....11..11.11....",
  "11.11.11.11.11....11..11.11....",
  ".111..11.11.11....11..11111....",
  "..1....111..1111..11..11.11....",
};

static void drawHud(Art* a) {
  Pic* p = &a->p;
  memset(p, 0, sizeof *p);
  clear(&a->c);
  for(int y = 0; y < 5; y++) for(int x = 0; x < 31; x++)
    if(kVolta[y][x] == '1') for(int r = 0; r < 3; r++) for(int k = -1; k <= 1; k++) {
      uint8_t* q = &AT(&a->c, x + 1 + k, y + r);
      if(*q == 0) *q = 5;
    }
  for(int y = 0; y < 5; y++) for(int x = 0; x < 31; x++) if(kVolta[y][x] == '1') {
    AT(&a->c, x + 1, y + 1) = 12;
    if(y == 4) for(int k = -1; k <= 1; k++) AT(&a->c, x + 1 + k, 7) = 5;
  }
  for(int i = 0; i < 4; i++) putTile(p, i, &a->c, i * 8, 0);
  memcpy(p->tile[4], a->rom + 0xA0F8E, 32);   // the bar between the laps
  clear(&a->c);
  line(a, kSmallFont, 0, 0, "º", 5, 12, 12);
  putTile(p, 5, &a->c, 0, 0);
  memset(p->tile[6], 0, 32);
  memcpy(a->cart + a->at, p->tile, 7 * 32);
  place(a, P_HUD, 7 * 32);

  // The small map's signs: 1ST, 2ND and 3RD are the third to fifth, 16 x 16.
  uint8_t* t = a->cart + a->at;
  memcpy(t, a->rom + 0xA400E, 0x380);
  memcpy(p->tile, t, 0x380);
  static const char* const kRing[7] = {"555555.", "55CC55.", "5C55C5.", "55CC55.", "555555.", "5CCCC5.", "555555."};
  for(int i = 2; i < 5; i++) {
    clear(&a->c);
    for(int k = 0; k < 4; k++) for(int q = 0; q < 64; q++)
      AT(&a->c, k / 2 * 8 + q % 8, k % 2 * 8 + q / 8) = tilePixel(p, i * 4 + k, q % 8, q / 8);
    fill(&a->c, i == 2 ? 8 : 7, 9, 15, 15, 0);
    if(i == 2) fill(&a->c, 7, 9, 7, 12, 0);
    for(int y = 0; y < 7; y++) for(int x = 0; x < 6; x++) AT(&a->c, 9 + x, 9 + y) = kRing[y][x] == 'C' ? 12 : 5;
    for(int k = 0; k < 4; k++) putTile(p, i * 4 + k, &a->c, k / 2 * 8, k % 2 * 8);
  }
  memcpy(t, p->tile, 0x380);
  place(a, P_MARKS, 0x380);
}

// ---------------------------------------------------------------------------
// The code's side

// The addresses in the code (lea) of what moved; `more` into it.
static const struct { uint32_t at, was; uint8_t what; uint16_t more; } kLeas[] = {
  {0x1EB58, 0xBACC8, P_OPTIONS, 0}, {0x244CE, 0xAC0C6, P_PASSWORD, 0}, {0x24AAA, 0xAC0C6, P_PASSWORD, 0},
  {0x23F36, 0xBC5B2, P_COUNTRY, 0}, {0x20C3A, 0xB71CE, P_FAILED, 0}, {0x20F6C, 0xB6B70, P_RESULTS, 0},
  {0x216D8, 0xB87D0, P_SETUP, 0}, {0x216E8, 0xB8D38, P_SETUP2, 0}, {0x1FEB8, 0xB4C0C, P_SHOP, 0},
  {0x1F756, 0xB3788, P_PREVIEW, 0}, {0x1F83E, 0xB38AA, P_SKY, 0}, {0x1F9E6, 0xB175C, P_PLATES, 0},
  {0x1E936, 0xA86A8, P_TITLE, 0}, {0x2210E, 0xA4958, P_END1, 0}, {0x22414, 0xA6426, P_END2, 0},
  {0x2275A, 0xA7C3E, P_END3, 0}, {0x02CE6, 0xA0000, P_DEMO, 0}, {0x02D14, 0xA0096, P_PAUSE, 0},
  {0x02DA0, 0xA0376, P_MESSAGES, 0}, {0x215B2, 0xBA928, P_NAME, 0},
  // ST, ND, RD and TH on the dashboard: the ring, and nothing.
  {0x0F7D2, 0xA0E8E, P_HUD, 0xA0}, {0x0F7D6, 0xA0EAE, P_HUD, 0xC0}, {0x0F7DA, 0xA0ECE, P_HUD, 0xA0},
  {0x0F7DE, 0xA0EEE, P_HUD, 0xC0}, {0x0F7E2, 0xA0F0E, P_HUD, 0xA0}, {0x0F7E6, 0xA0EEE, P_HUD, 0xC0},
  {0x0F7EA, 0xA0EAE, P_HUD, 0xA0}, {0x0F7EE, 0xA0F2E, P_HUD, 0xC0},
  {0x0F55A, 0xA410E, P_MARKS, 0x100}, {0x0F86E, 0xA400E, P_MARKS, 0}, {0x0F8AA, 0xA428E, P_MARKS, 0x280},
  {0x0F8E2, 0xA430E, P_MARKS, 0x300},
};

// Words of the code: numbers, and the loop that draws VOLTA.
static const struct { uint32_t at; uint16_t was, now; } kWords[] = {
  {0x0F99A, 0x0FAE, 0x0F6E},   // KPH's second letter: an M
  // "DIGITE A SENHA", and "SENHA" over "INVÁLIDA".
  {0x248CE, 0x30, 0x48}, {0x24936, 0x28, 0x26}, {0x24944, 0x26, 0x28}, {0x2492A, 0x54, 0x5C}, {0x24948, 0xFFFC, 0xFFF4},
  {0x24BF2, 0x40, 0x4C},
  // The course: DIST., shorter than LENGTH, and VOLTAS, longer than LAPS.
  {0x1F78A, 0x0E, 0x10}, {0x1F7BA, 0x5E46, 0x5C46},
  {0x1F7FA, 0x04, 0x06}, {0x1F806, 0x14, 0x12}, {0x1F82E, 0x5A46, 0x5E46},
};

// $FB9C: LAP and the bar, a lea and a call for each; here four tiles in a row and the bar.
enum { kLapCode = 0xFB9C, kLapSize = 52, kDrawTile = 0xFC2E };

static void lapCode(uint8_t* cart, uint32_t tiles) {
  uint8_t* o = cart + kLapCode;
  uint32_t at = kLapCode;
  wr16(o, 0x45F9); wr32(o + 2, tiles); at += 6;                     // lea tiles.l,a2
  for(int i = 0; i < 5; i++) {
    if(i == 4) { wr16(cart + at, 0xDA43); at += 2; }                // add.w d3,d5: the number's
    wr16(cart + at, 0x6100); wr16(cart + at + 2, kDrawTile - (at + 2)); at += 4;   // bsr.w
    if(i == 4) break;
    wr16(cart + at, 0xDA43); at += 2;                               // add.w d3,d5
    wr16(cart + at, 0xD4FC); wr16(cart + at + 2, 0x20); at += 4;    // adda.w #$20,a2
  }
}

bool md_lang_art_fits(const uint8_t* rom) {
  for(size_t i = 0; i < sizeof kLeas / sizeof kLeas[0]; i++) if(rd32(rom + kLeas[i].at) != kLeas[i].was) return false;
  for(size_t i = 0; i < sizeof kWords / sizeof kWords[0]; i++) if(rd16(rom + kWords[i].at) != kWords[i].was) return false;
  return rd16(rom + kLapCode) == 0x45F9 && rd32(rom + kLapCode + 2) == 0xA0FCE;
}

void md_lang_art_set(uint8_t* cart, const uint8_t* rom, uint32_t table, bool portuguese) {
  for(size_t i = 0; i < sizeof kLeas / sizeof kLeas[0]; i++)
    wr32(cart + kLeas[i].at, portuguese ? rd32(cart + table + kLeas[i].what * 4) + kLeas[i].more : rd32(rom + kLeas[i].at));
  for(size_t i = 0; i < sizeof kWords / sizeof kWords[0]; i++)
    wr16(cart + kWords[i].at, portuguese ? kWords[i].now : rd16(rom + kWords[i].at));
  if(portuguese) lapCode(cart, rd32(cart + table + P_HUD * 4));
  else memcpy(cart + kLapCode, rom + kLapCode, kLapSize);
}

uint32_t md_lang_art_init(uint8_t* cart, const uint8_t* rom, const uint8_t* small, const uint8_t* tall,
    uint32_t table, uint32_t at) {
  Art* a = calloc(1, sizeof *a);
  if(a == NULL) return 0;
  a->cart = cart; a->rom = rom; a->small = small; a->tall = tall; a->table = table;
  a->at = at + P_COUNT * 4;
  a->ok = md_lang_art_fits(rom);
  void (*const draw[])(Art*) = {
    cutWords, drawPlates, drawSetup, drawShop, drawOptions, drawTitles, drawPreview, drawTitle, drawEndings, drawMessages, drawHud,
  };
  for(size_t i = 0; i < sizeof draw / sizeof draw[0] && a->ok; i++) draw[i](a);
  uint32_t end = a->ok ? a->at : 0;
  free(a);
  return end;
}
