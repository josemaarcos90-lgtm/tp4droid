// Top Gear 3000: the in-race messages (bank $02).
//
// $02:A134 and $02:B18B write message z:$3C / 2 (READY's player name, the countdown, GO!,
// the places, FINAL LAP, RECHARGE!, PAUSED, ...) into a 13-cell, two-row BG buffer: the
// top row at z:$18 and the bottom row $1A bytes on, in the data bank ($7E). Each cell is
// two tile words, the top and bottom halves of an 8x16 character.
//
// Both clear the 13 cells (both rows) with the blank tile, count the message's characters
// (a byte with bit 7 set is not a character: it sets the palette z:$3A = (c & 7) << 10),
// start (13 - n) & ~1 bytes in (cells are words, so that is half the free cells, rounded
// down) and draw each character: letters are glyphs c - 'A', digits c - $16, and a few
// signs have their own glyph. The glyph's top and bottom words, ORed with z:$3A, go into
// the cell. Messages come from the pointer table at $83:A006 (bank $83; ids $3D-$42 point
// at the players' names in low RAM).
//
// $02:A134 (reached through $02:A0C6, from the 4-player view: the attract demo's race) uses
// the tiles at $83:9F6A/$83:9FB8 (blank $83:9F52) and knows '!', '+' and space.
// $02:B18B (reached through $02:B11F, from the 1-player and 2-player races: buffers $7E:4E61
// and $7E:4E95) uses $83:A504/$83:A554 (blank $83:A5A4) and knows '!', '.', '+' and space.
//
// The message's bytes are read through race_msg_text() and every cell is written by
// race_cell(): the two places to change for other text.

#include "../port/port.h"

#include <string.h>

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

// An address in the data bank (absolute indexed: carries into the next bank).
static uint32_t at(const TgRegs* r, uint16_t a, uint16_t i) {
  return ((((uint32_t) r->db << 16) | a) + i) & 0xFFFFFF;
}
// A word at a long address (long indexed: carries into the next bank).
static uint16_t rd16(uint32_t a) {
  return (uint16_t) (tg_bus_read8(a & 0xFFFFFF) | tg_bus_read8((a + 1) & 0xFFFFFF) << 8);
}

enum { MSG_MAX = 1024 };

// The text of message id2 / 2 (id2 = z:$3C): its bytes up to the ending 0, which isn't
// copied, into buf. Returns how many, or -1 if there is no 0 within MSG_MAX bytes. *end
// gets the address (bank $83) of the ending 0, which the originals leave in X.
static int race_msg_text(uint16_t id2, uint8_t* buf, uint16_t* end) {
  uint16_t ptr = rd16(0x83A006u + id2);
  for(int n = 0; n < MSG_MAX; n++) {
    uint8_t c = tg_bus_read8((0x830000u + (uint16_t) (ptr + n)) & 0xFFFFFF);
    if(c == 0) {
      *end = (uint16_t) (ptr + n);
      return n;
    }
    buf[n] = c;
  }
  return -1;
}

// One cell: top word at y, bottom word at y + $1A, in the data bank.
static void race_cell(const TgRegs* r, uint16_t y, uint16_t top, uint16_t bottom) {
  tg_bus_write16(at(r, 0x0000, y), top);
  tg_bus_write16(at(r, 0x001A, y), bottom);
}

typedef struct RaceFont {
  uint32_t blank;           // the blank tile word
  uint32_t top, bottom;     // glyph tables (a word a glyph)
  uint8_t space, bang, plus, dot;  // glyphs of ' ', '!', '+', '.' (dot 0: none)
} RaceFont;

static const RaceFont kFont1 = { 0x839F52, 0x839F6A, 0x839FB8, 0x26, 0x24, 0x25, 0 };  // $02:A134
static const RaceFont kFont2 = { 0x83A5A4, 0x83A504, 0x83A554, 0x27, 0x24, 0x26, 0x25 };  // $02:B18B

static void race_lang(const TgRegs* r, const RaceFont* f, uint16_t id2, const uint8_t* text, int n);

static void race_text(TgRegs* r, const RaceFont* f) {
  uint8_t text[MSG_MAX];
  uint16_t end;
  int n = race_msg_text(z(r, 0x3C), text, &end);
  if(n < 0) {
    tg_port_decline();
    return;
  }
  uint16_t blank = rd16(f->blank), base = z(r, 0x18);
  for(uint16_t i = 0; i < 13; i++) race_cell(r, (uint16_t) (base + i * 2), blank, blank);
  // Count the characters down from 13.
  uint16_t free = 13;
  for(int i = 0; i < n; i++)
    if(!(text[i] & 0x80)) free--;
  // TYA, AND #$FFFE, CLC, ADC z:$18.
  r->c = false;
  uint16_t y = adc16(r, (uint16_t) (free & 0xFFFE), base);
  for(int i = 0; i < n; i++) {
    uint16_t c = text[i];
    if(c & 0x80) {
      // AND #7, ASL, ASL (clears the carry), XBA.
      zs(r, 0x3A, (uint16_t) ((c & 7) << 10));
      r->c = false;
      continue;
    }
    uint16_t g;
    if(c == 0x20) g = f->space;
    else if(c == 0x21) g = f->bang;
    else if(f->dot && c == 0x2E) g = f->dot;
    else if(c == 0x2B) g = f->plus;
    else if(c < 0x3A) {
      r->c = true;
      g = sbc16(r, c, 0x16);
    } else {
      r->c = true;  // from CMP #$3A
      g = sbc16(r, c, 0x41);
    }
    r->c = (g & 0x8000) != 0;  // ASL
    uint16_t gi = (uint16_t) (g << 1);
    race_cell(r, y, rd16(f->top + gi) | z(r, 0x3A), rd16(f->bottom + gi) | z(r, 0x3A));
    y = (uint16_t) (y + 2);
  }
  if(tg_port_lang == 1) race_lang(r, f, z(r, 0x3C), text, n);
  r->a = 0;
  r->x = end;
  r->y = y;
  r->n = false;
  r->z = true;
}

// ---- Portuguese --------------------------------------------------------------------------
// With tg_port_lang on, the message is drawn again over the original's cells (same blank, same
// centring rule, same palette word z:$3A), from tg3_lang_text (keyed by the message's address in
// bank $83) or, for the players' names, tg3_lang_name. Accented capitals and "º" are new 8x16
// glyphs in BG3 tiles $3F0-$3FF (2bpp, char base word $5000: words $6F80-$6FFF), which every
// race view leaves blank and unreferenced (BG2's 4bpp tiles end at $3BA, the sprites live below
// $3000). They are made from the font's own letter (read from VRAM) and written when the
// message is drawn; a tile slot keeps its glyph, so both players' messages can show at once.

enum { LANG_TILE0 = 0x3F0, LANG_TILES = 16, LANG_CHR = 0x5000 };

static struct { uint8_t c, accent, half; } lang_slot[LANG_TILES];
static int lang_slots, lang_next;

static uint16_t lang_tile(uint8_t c, uint8_t accent, uint8_t half, const uint16_t words[8]) {
  int i;
  for(i = 0; i < lang_slots; i++)
    if(lang_slot[i].c == c && lang_slot[i].accent == accent && lang_slot[i].half == half) break;
  if(i == lang_slots) {
    if(lang_slots < LANG_TILES) i = lang_slots++;
    else i = lang_next++ % LANG_TILES;
    lang_slot[i].c = c, lang_slot[i].accent = accent, lang_slot[i].half = half;
  }
  tg3_lang_put_tile((uint16_t) (LANG_CHR + (LANG_TILE0 + i) * 8), words, 8);
  return (uint16_t) (LANG_TILE0 + i);
}

// The 16 rows of a glyph (its two tile words, flips applied), colours 0-3.
static void lang_glyph_px(uint16_t top, uint16_t bottom, uint8_t px[128]) {
  uint16_t w[8];
  tg_port_vram_read((uint16_t) (LANG_CHR + (top & 0x3FF) * 8), w, 8);
  tg3_lang_tile_to_px(w, 2, px, top & 0x4000, top & 0x8000);
  tg_port_vram_read((uint16_t) (LANG_CHR + (bottom & 0x3FF) * 8), w, 8);
  tg3_lang_tile_to_px(w, 2, px + 64, bottom & 0x4000, bottom & 0x8000);
}

static uint16_t lang_glyph_index(const RaceFont* f, uint8_t c) {
  if(c == ' ') return f->space;
  if(c == '!') return f->bang;
  if(c == '+') return f->plus;
  if(f->dot && c == '.') return f->dot;
  if(c >= '0' && c <= '9') return (uint16_t) (c - 0x16);
  if(c >= 'A' && c <= 'Z') return (uint16_t) (c - 'A');
  return f->space;
}

// The letter's ink (3) and outline (1): the font's colours.
enum { INK = 3, OUTLINE = 1 };

// Draws one translated letter into the cell at y.
static void lang_cell(const TgRegs* r, const RaceFont* f, uint16_t y, uint8_t c, uint8_t accent, uint16_t pal) {
  if(c == TG3_ORDINAL) {
    // A raised o over a bar, in the font's style.
    static const char* const kOrd[16] = {
      "........", ".111111.", ".133331.", ".131131.", ".131131.", ".131131.", ".133331.", ".111111.",
      ".133331.", ".111111.", "........", "........", "........", "........", "........", "........",
    };
    uint8_t px[128];
    for(int i = 0; i < 128; i++) px[i] = (uint8_t) (kOrd[i / 8][i % 8] == '.' ? 0 : kOrd[i / 8][i % 8] - '0');
    uint16_t w[8];
    tg3_lang_px_to_tile(px, 2, w);
    uint16_t t = lang_tile(c, accent, 0, w);
    tg3_lang_px_to_tile(px + 64, 2, w);
    uint16_t b = lang_tile(c, accent, 1, w);
    uint16_t attr = (uint16_t) (rd16(f->top) & 0x3C00);
    race_cell(r, y, (uint16_t) (t | attr | pal), (uint16_t) (b | attr | pal));
    return;
  }
  uint16_t g = lang_glyph_index(f, c);
  uint16_t top = rd16(f->top + g * 2), bottom = rd16(f->bottom + g * 2);
  if(accent == TG3_PLAIN) {
    race_cell(r, y, top | pal, bottom | pal);
    return;
  }
  uint8_t orig[128], out[128];
  lang_glyph_px(top, bottom, orig);
  // The font fills the whole 8x16 cell, outlined: drop three rows that repeat the row above
  // them (from the top down), then draw the mark in the three freed rows, outlined, so it sits
  // on the letter's top outline.
  uint8_t rows[16][8];
  int nrows = 16;
  memcpy(rows, orig, sizeof rows);
  for(int k = 0; k < 3; k++) {
    for(int y = 1; y < nrows; y++)
      if(memcmp(rows[y], rows[y - 1], 8) == 0) {
        memmove(rows[y], rows[y + 1], (size_t) (nrows - y - 1) * 8);
        nrows--;
        break;
      }
  }
  int drop = 16 - nrows;
  memset(out, 0, sizeof out);
  memcpy(out + drop * 8, rows, (size_t) nrows * 8);
  static const char* const kMarks[4][2] = {
    {"....33..", "...33..."},   // acute
    {"..33....", "...33..."},   // grave
    {"..3333..", ".33..33."},   // circumflex
    {"..33..3.", ".3..33.."},   // tilde
  };
  if(accent >= TG3_ACUTE && accent <= TG3_TILDE && drop == 3) {
    for(int y = 0; y < 2; y++)
      for(int x = 0; x < 8; x++)
        if(kMarks[accent - TG3_ACUTE][y][x] == '3') out[(y + 1) * 8 + x] = INK;
    for(int y = 0; y < 3; y++)
      for(int x = 0; x < 8; x++) {
        if(out[y * 8 + x]) continue;
        for(int dy = -1; dy <= 1; dy++)
          for(int dx = -1; dx <= 1; dx++) {
            int x2 = x + dx, y2 = y + dy;
            if(x2 >= 0 && x2 < 8 && y2 >= 0 && y2 < 3 && out[y2 * 8 + x2] == INK) out[y * 8 + x] = OUTLINE;
          }
      }
  } else {
    memcpy(out, orig, sizeof out);  // no room, or a cedilla (no race message needs one)
  }
  uint16_t w[8], attr = (uint16_t) (top & 0x3C00);
  tg3_lang_px_to_tile(out, 2, w);
  uint16_t t = (uint16_t) (lang_tile(c, accent, 0, w) | attr);
  uint16_t b = bottom;
  if(memcmp(out + 64, orig + 64, 64) != 0) {
    tg3_lang_px_to_tile(out + 64, 2, w);
    b = (uint16_t) (lang_tile(c, accent, 1, w) | (bottom & 0x3C00));
  }
  race_cell(r, y, t | pal, b | pal);
}

// The Portuguese for the message (text: its n bytes at bank $83 address ptr), or NULL.
static const char* lang_message(uint16_t id2, uint16_t ptr, const uint8_t* text, int n) {
  int i = 0;
  while(i < n && (text[i] & 0x80)) i++;
  uint16_t id = (uint16_t) (id2 >> 1);
  if(id >= 0x3D && id <= 0x42) {
    char name[64];
    int k = 0;
    for(int j = 0; j < n && k < 63; j++)
      if(!(text[j] & 0x80)) name[k++] = (char) text[j];
    name[k] = 0;
    return tg3_lang_name(name);
  }
  return tg3_lang_text(0x830000u | (uint16_t) (ptr + i));
}

static void race_lang(const TgRegs* r, const RaceFont* f, uint16_t id2, const uint8_t* text, int n) {
  const char* pt = lang_message(id2, rd16(0x83A006u + id2), text, n);
  if(!pt) return;
  uint16_t blank = rd16(f->blank), base = z(r, 0x18), pal = z(r, 0x3A);
  for(uint16_t i = 0; i < 13; i++) race_cell(r, (uint16_t) (base + i * 2), blank, blank);
  int len = tg3_lang_length(pt);
  if(len > 13) len = 13;
  uint16_t y = (uint16_t) (base + ((13 - len) & ~1));
  const char* s = pt;
  for(int i = 0; i < len; i++) {
    uint8_t c, a;
    s = tg3_lang_next(s, &c, &a);
    lang_cell(r, f, y, c, a, pal);
    y = (uint16_t) (y + 2);
  }
}

void Tg3RaceText(TgRegs* r) {
  race_text(r, &kFont1);
}

void Tg3RaceText2P(TgRegs* r) {
  race_text(r, &kFont2);
}
