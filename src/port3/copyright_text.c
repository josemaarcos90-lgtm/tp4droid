// Top Gear 3000: 8x8 background text of the copyright screen, the league table and the
// champion screen (bank $0A).
//
// $0A:C137 puts a zero-ended string (A, in the data bank) at column X, row Y of the tilemap
// buffer at $7F:0000 ($0A:C13F does the same from the column and row already in $3A/$3C);
// $80 in the string starts a new line at column 0. $0A:C15D draws the text the game built
// at $7F:7D00 (the league table rows, the champion's words) from $3A/$3C, $80 starting a
// new line at column 2, and then the league table's heading ($0A:C1C6).
//
// Each character goes through $0A:C278: one tile, A-Z, 0-9, '.', '!' and space, palette
// $3880 (+$0400 while $90 is set), one column on.
//
// All text bytes are read through text_byte() and every character is drawn by
// put_char(): the two places to change for other text.

#include <stddef.h>
#include <string.h>

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

// An address in the data bank (absolute addressing).
static uint32_t at(const TgRegs* r, uint16_t a) { return ((uint32_t) r->db << 16) | a; }
static uint16_t rd16(uint32_t a) { return (uint16_t) (tg_bus_read8(a) | tg_bus_read8(a + 1) << 8); }

// One byte of a string.
static uint8_t text_byte(uint32_t adr) { return tg_bus_read8(adr & 0xFFFFFF); }

// $0A:C2A2: the font's tile for a character.
static uint16_t glyph(uint16_t c) {
  if(c == 0x20) return 0x25;
  if(c == 0x2E) return 0x24;
  if(c == 0x21) return 0x26;
  if(c < 0x41) return (uint16_t) (c - 0x16);  // digits
  return (uint16_t) (c - 0x41);                // letters
}

// $0A:C278: character c at column $3A, row $3C of the tilemap buffer; $3A moves on. It
// keeps X, Y and the flags; A is left with the tile word. put_glyph() takes the font's
// tile instead of the character.
static void put_glyph(TgRegs* r, uint16_t g);
static void put_char(TgRegs* r, uint8_t c) { put_glyph(r, glyph(c)); }
static void put_glyph(TgRegs* r, uint16_t g) {
  zs(r, 0x36, z(r, 0x3A));
  zs(r, 0x38, z(r, 0x3C));
  // $0A:C2CC: the buffer offset; $36 keeps the column doubled.
  zs(r, 0x36, (uint16_t) (z(r, 0x36) << 1));
  uint16_t pos = (uint16_t) ((z(r, 0x38) << 6) + z(r, 0x36));
  uint16_t tile = g;
  if(z(r, 0x90) != 0) tile |= 0x0400;
  tile |= 0x3880;
  tg_bus_write16(0x7F0000u + pos, tile);
  zs(r, 0x3A, (uint16_t) (z(r, 0x3A) + 1));
  r->a = tile;
}

// ---- Portuguese (only when tg3_lang_text finds a translation, i.e. tg_port_lang == 1) ----
// The font is BG2 tiles $80-$A6 (4bpp, tile base 0), one colour per row (1 at the top to 7
// at the bottom: the palette makes the gradient), capitals in rows 0-6. An accented
// capital is the letter squashed to rows 2-6 (two repeated rows dropped) with the mark in
// rows 0-1, made in tiles $A8-$AF: on the copyright, league and champion screens tiles
// $A7-$FF are blank and no tilemap uses them (the heading's big font starts at $100, the
// stars use $3D; BG1's tile 0 is $200, so that area is avoided).
enum { kAccFirst = 0xA8, kAccCount = 8 };
static uint16_t acc_key[kAccCount];
static int acc_used;

static uint16_t accent_glyph(uint8_t c, uint8_t accent) {
  uint16_t g = glyph(c);
  if(accent == TG3_PLAIN || c < 'A' || c > 'Z') return g;
  uint16_t key = (uint16_t) (c << 8 | accent);
  int i = 0;
  while(i < acc_used && acc_key[i] != key) i++;
  if(i == acc_used) {
    if(acc_used == kAccCount) return g;
    acc_key[acc_used++] = key;
  }
  uint16_t words[16];
  uint8_t px[64], m[64] = {0};
  tg_port_vram_read((uint16_t) ((0x80 + g) * 16), words, 16);
  tg3_lang_tile_to_px(words, 4, px, false, false);
  int top = 8, bottom = -1;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++)
      if(px[y * 8 + x]) {
        m[y * 8 + x] = 1;
        if(y < top) top = y;
        if(y > bottom) bottom = y;
      }
  // Drop the first repeated rows until the letter starts at row 2.
  while(top < 2 && top < bottom) {
    int r = top + 1;
    while(r <= bottom && memcmp(m + r * 8, m + (r - 1) * 8, 8) != 0) r++;
    if(r > bottom) r = top + 1;
    memmove(m + (top + 1) * 8, m + top * 8, (size_t) (r - top) * 8);
    memset(m + top * 8, 0, 8);
    top++;
  }
  tg3_lang_accent(m, 8, 8, accent, 1, 0);
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) px[y * 8 + x] = m[y * 8 + x] ? (uint8_t) (y + 1) : 0;
  tg3_lang_px_to_tile(px, 4, words);
  tg3_lang_put_tile((uint16_t) ((kAccFirst + i) * 16), words, 16);
  return (uint16_t) (kAccFirst + i - 0x80);
}

// The UTF-8 text s, one character (accented letters included) a column.
static void put_text(TgRegs* r, const char* s) {
  uint8_t c, a;
  while(*s) {
    s = tg3_lang_next(s, &c, &a);
    put_glyph(r, accent_glyph(c, a));
  }
}

// $0A:C13F: the zero-ended string at A (data bank) from column $3A, row $3C.
static void draw_string(TgRegs* r) {
  uint16_t str = r->a;
  zs(r, 0x48, str);
  uint32_t base = at(r, str);
  for(uint16_t y = 0;; y++) {
    uint8_t c = text_byte(base + y);
    r->y = y;
    r->a = c;
    r->n = false;
    r->z = c == 0;
    if(c == 0) return;
    r->c = c >= 0x80;  // CMP #$80
    if(c == 0x80) {
      zs(r, 0x3C, (uint16_t) (z(r, 0x3C) + 1));
      zs(r, 0x3A, 0);
    } else {
      put_char(r, c);
    }
  }
}

// $0A:C137: the zero-ended string at A (data bank) from column X, row Y (copyright screen).
void Tg3CopyrightLine(TgRegs* r) {
  const char* pt = tg3_lang_text(at(r, r->a));
  if(pt != NULL) {
    // The English was placed by hand (PRESENTS at column 12): keep the same centre.
    int en = 0;
    while(text_byte(at(r, (uint16_t) (r->a + en))) != 0) en++;
    int x = (2 * (int) r->x + en - tg3_lang_length(pt)) / 2;
    zs(r, 0x3A, (uint16_t) (x < 0 ? 0 : x));
    zs(r, 0x3C, r->y);
    zs(r, 0x48, r->a);
    put_text(r, pt);
    return;
  }
  zs(r, 0x3A, r->x);
  zs(r, 0x3C, r->y);
  draw_string(r);
}

// TitleLine ($0A:B6AA, title_text.c), called from $0A:C20A.
static void title_line(TgRegs* r) {
  const TgPortFunc* fn = tg_port_find(0x0AB6AA);
  if(fn != NULL) {
    fn->fn(r);
    if(!tg_port_take_declined()) return;
  }
  tg_call_jsr(r, 0xB6AA, 0xC20D, TG_MX_16);
}

// $0A:C1C6: the league table's heading, the string at X (data bank), in the big font,
// centred on row 3 over a bar, after loading its tiles into VRAM at $1000.
static void league_heading(TgRegs* r, uint16_t str) {
  uint32_t font = at(r, 0x0D7C);
  tg_bus_write16(font, (uint16_t) (rd16(font) + 1));
  zs(r, 0x3E, 0);
  zs(r, 0x40, 0x1F);
  zs(r, 0x68, 0);
  zs(r, 0x86, 1);
  zs(r, 0x3C, 3);
  tg_bus_write16(0x2116, 0x1000);
  for(uint16_t i = 0; i <= 0x60; i++) tg_bus_write16(0x2118, rd16(at(r, (uint16_t) (0xC8E4 + i * 2))));
  for(uint16_t i = 0; i < 0x1C; i++) tg_bus_write16(0x7F0184u + i * 2, 0x0502);
  r->a = str;
  r->x = 0x0184 + 0x1C * 2;
  r->y = 0;
  flags_nz16(r, str);
  title_line(r);
  // Rows 1-2: palette bits cleared.
  uint16_t a = 0;
  for(uint16_t x = 0x80; x < 0x180; x += 2) {
    a = rd16(0x7F0000u + x) & 0xE3FF;
    tg_bus_write16(0x7F0000u + x, a);
  }
  r->a = a;
  r->x = 0x0180;
  r->y = 0;
  r->n = false;
  r->z = true;
}

// The champion's words, copied by $0A:9950 from these ROM strings.
static const uint32_t kChampionLines[] = {0x0A9DBF, 0x0A9DD5};

// If the line at $7F:7D00 + x is one of them, draws the Portuguese (padded to the English
// length) and returns the English length; otherwise 0.
static size_t champion_line(TgRegs* r, uint16_t x) {
  for(size_t k = 0; k < sizeof kChampionLines / sizeof kChampionLines[0]; k++) {
    size_t n = 0;
    while(tg_bus_read8(kChampionLines[k] + n) != 0 && tg_bus_read8(kChampionLines[k] + n) == text_byte(0x7F7D00u + x + n)) n++;
    uint8_t end = text_byte(0x7F7D00u + x + n);
    if(tg_bus_read8(kChampionLines[k] + n) != 0 || (end != 0 && end != 0x80)) continue;
    const char* pt = tg3_lang_text(kChampionLines[k]);
    if(pt == NULL) return 0;
    put_text(r, pt);
    for(int i = tg3_lang_length(pt); i < (int) n; i++) put_char(r, ' ');
    return n;
  }
  return 0;
}

// If a default player name (PLAYER ONE.., PLAYER1/2) starts at $7F:7D00 + x as a whole
// word, draws its Portuguese and returns how many bytes it used: the name, plus as many of
// the spaces after it as the Portuguese is longer (so the points column stays put); a
// shorter one is padded with spaces. Otherwise 0.
static size_t default_name(TgRegs* r, uint16_t x) {
  static const char* const kNames[] = {"PLAYER THREE", "PLAYER FOUR", "PLAYER ONE", "PLAYER TWO",
                                       "PLAYER1", "PLAYER2"};
  if(x != 0) {
    uint8_t before = text_byte(0x7F7D00u + x - 1);
    if(before != ' ' && before != 0x80) return 0;
  }
  for(size_t k = 0; k < sizeof kNames / sizeof kNames[0]; k++) {
    size_t n = strlen(kNames[k]), i = 0;
    while(i < n && text_byte(0x7F7D00u + x + i) == (uint8_t) kNames[k][i]) i++;
    uint8_t end = text_byte(0x7F7D00u + x + n);
    if(i < n || (end != ' ' && end != 0x80 && end != 0)) continue;
    const char* pt = tg3_lang_name(kNames[k]);
    if(pt == NULL) return 0;
    put_text(r, pt);
    int extra = tg3_lang_length(pt) - (int) n;
    for(; extra < 0; extra++) put_char(r, ' ');
    while(extra > 0 && text_byte(0x7F7D00u + x + n) == ' ') n++, extra--;
    return n;
  }
  return 0;
}

// $0A:C15D: the text at $7F:7D00 (league table rows or the champion's words) from column
// $3A, row $3C, then the league table's heading.
void Tg3LeagueText(TgRegs* r) {
  for(uint16_t x = 0;; x++) {
    uint8_t c = text_byte(0x7F7D00u + x);
    r->x = x;
    if(c == 0) break;
    if(tg_port_lang == 1 && (x == 0 || text_byte(0x7F7D00u + x - 1) == 0x80)) {
      // A line the game copied from the ROM (the champion's words, centred by leading
      // spaces): the Portuguese, padded with spaces to the English length.
      size_t n = champion_line(r, x);
      if(n != 0) {
        x = (uint16_t) (x + n - 1);
        continue;
      }
    }
    if(tg_port_lang == 1 && c == 'P') {
      size_t n = default_name(r, x);
      if(n != 0) {
        x = (uint16_t) (x + n - 1);
        continue;
      }
    }
    if(tg_port_lang == 1 && c >= 0xC0) {
      // A UTF-8 letter in a player's name.
      char u[8] = {0};
      for(int i = 0; i < 7 && (i == 0 || (text_byte(0x7F7D00u + x + i) & 0xC0) == 0x80); i++)
        u[i] = (char) text_byte(0x7F7D00u + x + i);
      uint8_t ch, a;
      const char* e = tg3_lang_next(u, &ch, &a);
      put_glyph(r, accent_glyph(ch, a));
      x = (uint16_t) (x + (e - u) - 1);
      continue;
    }
    r->c = c >= 0x80;  // CMP #$80
    if(c == 0x80) {
      // A new line at column 2; from row 12 on, $90 off, and row 12 itself skipped.
      uint16_t row = (uint16_t) (z(r, 0x3C) + 1);
      zs(r, 0x3C, row);
      zs(r, 0x3A, 2);
      r->a = row;
      cmp16(r, row, 0x0C);
      if(!r->n) {
        zs(r, 0x90, 0);
        if(row == 0x0C) zs(r, 0x3C, (uint16_t) (row + 1));
      }
    } else {
      r->a = c;
      put_char(r, c);
    }
  }
  // BIT $1B37: SYSTEM or FINAL LEAGUE TABLE.
  uint16_t b = rd16(at(r, 0x1B37));
  r->v = (b & 0x4000) != 0;
  league_heading(r, (b & 0x8000) ? 0xC238 : 0xC224);
}
