// Top Gear 3000: the staff credits' lines (bank $0A).
//
// $0A:D9FD writes the next line of the credits list at $80 (data bank; $0A:FA26, set at
// $0A:D95C) into VRAM, centred on a 32-column row from the VRAM word address in $76.
// Leading control characters: '!' pauses the scroll for $40 frames ($84), '*n' sets the
// palette to n ($86 = n << 10). The line's length (the other characters) centres it: $7A
// = 16 - length / 2 columns in, and an even length shifts the row 4 px left ($0D2E =
// -4). $80 is left after the line's zero.
//
// Each character goes through $0A:DA9C: a space just moves on; anything else is glyph
// c - 'A' of the big font at $81:CCD9 (two words, top and bottom tile), written straight
// to VRAM at $76 and $76 + $20 with $86 | $2000.
//
// The line's bytes are read through text_byte() and every character is drawn by
// put_char(): the two places to change for other text.

#include <stddef.h>
#include <string.h>

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

// An address in the data bank (absolute addressing).
static uint32_t at(const TgRegs* r, uint16_t a) { return ((uint32_t) r->db << 16) | a; }
static uint16_t rd16(uint32_t a) { return (uint16_t) (tg_bus_read8(a & 0xFFFFFF) | tg_bus_read8((a + 1) & 0xFFFFFF) << 8); }

// One byte of the list: ($80),y.
static uint8_t text_byte(const TgRegs* r, uint16_t y) { return tg_bus_read8((at(r, z(r, 0x80)) + y) & 0xFFFFFF); }

// $0A:DA9C: character c at VRAM $76 (top) and $76 + $20 (bottom); $76 moves on.
static void put_char(TgRegs* r, uint8_t c) {
  if(c == 0x20) {
    r->c = true;  // CMP #$20
  } else {
    uint16_t x = (uint16_t) ((uint16_t) (c - 0x41) << 2);
    uint16_t pal = z(r, 0x86);
    uint16_t vadr = z(r, 0x76);
    tg_bus_write16(0x2116, vadr);
    tg_bus_write16(0x2118, rd16(0x81CCD9u + x) | pal | 0x2000);
    r->c = false;
    adc16(r, vadr, 0x20);
    tg_bus_write16(0x2116, (uint16_t) (vadr + 0x20));
    r->a = rd16(0x81CCDBu + x) | pal | 0x2000;
    tg_bus_write16(0x2118, r->a);
    r->x = x;
  }
  zs(r, 0x76, (uint16_t) (z(r, 0x76) + 1));
  flags_nz16(r, z(r, 0x76));
}

// ---- Portuguese (only when tg3_lang_text finds a translation, i.e. tg_port_lang == 1) ----
// A heading with a translation (keyed by the address of its first byte, the '*n' palette
// prefix kept in the Portuguese) is centred by the Portuguese length and drawn instead;
// $80 still ends past the English line's zero.
//
// The font: BG2 tiles $28-$B9 (4bpp, tile base 0), each letter a top and a bottom tile
// (flips in the font words), a fill (colour 1) with an outline (colour 3) one pixel all
// round. An accented capital gets a new top tile: the fill squashed to rows 4-7 (three
// repeated rows dropped) and the mark in rows 1-2, outlined again; Ç gets a new bottom
// tile with the hook under a shortened C. They go in tiles $C0-$CF: tiles $BA-$FF are blank
// and unused (BG2's tilemap and the sprites) all through the credits, after any ending.
enum { kAccFirst = 0xC0, kAccCount = 16 };
static uint16_t acc_key[kAccCount];
static int acc_used;

// The font's word for half (0 top, 1 bottom) of character c, made accented when needed.
static uint16_t glyph_word(uint8_t c, uint8_t accent, int half) {
  uint16_t word = rd16(0x81CCD9u + ((uint32_t) (uint16_t) (c - 0x41) << 2) + (uint32_t) half * 2);
  if(accent == TG3_PLAIN || c < 'A' || c > 'Z' || (half == 1) != (accent == TG3_CEDILLA)) return word;
  uint16_t key = (uint16_t) (c << 8 | accent);
  int i = 0;
  while(i < acc_used && acc_key[i] != key) i++;
  if(i == acc_used) {
    if(acc_used == kAccCount) return word;
    acc_key[acc_used++] = key;
  }
  uint16_t words[16];
  uint8_t px[64], m[64] = {0};
  tg_port_vram_read((uint16_t) ((word & 0x3FF) * 16), words, 16);
  tg3_lang_tile_to_px(words, 4, px, (word & 0x4000) != 0, (word & 0x8000) != 0);
  int top = 8, bottom = -1;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++)
      if(px[y * 8 + x] == 1) {
        m[y * 8 + x] = 1;
        if(y < top) top = y;
        if(y > bottom) bottom = y;
      }
  if(accent != TG3_CEDILLA) {
    // Drop the first repeated rows until the fill starts at row 4.
    while(top < 4 && top < bottom) {
      int y = top + 1;
      while(y <= bottom && memcmp(m + y * 8, m + (y - 1) * 8, 8) != 0) y++;
      if(y > bottom) y = top + 1;
      memmove(m + (top + 1) * 8, m + top * 8, (size_t) (y - top) * 8);
      memset(m + top * 8, 0, 8);
      top++;
    }
    // The mark in rows 1-2, a row clear of the fill for the outline (tg3_lang_accent puts
    // it right above the fill, so it marks a copy raised by a row).
    uint8_t t[64] = {0};
    memcpy(t, m + 8, 7 * 8);
    tg3_lang_accent(t, 8, 8, accent, 1, 0);
    memcpy(m, t, 3 * 8);
    // Acute and grave two pixels thick, as the font's strokes.
    if(accent == TG3_ACUTE || accent == TG3_GRAVE)
      for(int y = 0; y < 3; y++)
        for(int x = 6; x >= 0; x--)
          if(m[y * 8 + x]) m[y * 8 + x + 1] = 1;
  } else {
    tg3_lang_accent(m, 8, 8, accent, 1, 0);
  }
  uint8_t out[64];
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int k = y * 8 + x, edge = 0;
      for(int dy = -1; dy <= 1; dy++)
        for(int dx = -1; dx <= 1; dx++) {
          int yy = y + dy, xx = x + dx;
          if(yy >= 0 && yy < 8 && xx >= 0 && xx < 8 && m[yy * 8 + xx]) edge = 1;
        }
      out[k] = m[k] ? 1 : edge ? 3 : 0;
      // The edge row next to the other half keeps its outline.
      if(!m[k] && (accent == TG3_CEDILLA ? y == 0 : y == 7) && px[k] == 3) out[k] = 3;
    }
  tg3_lang_px_to_tile(out, 4, words);
  tg3_lang_put_tile((uint16_t) ((kAccFirst + i) * 16), words, 16);
  return (uint16_t) (kAccFirst + i);
}

// put_char() for a letter of the Portuguese.
static void put_letter(TgRegs* r, uint8_t c, uint8_t accent) {
  if(c == 0x20) {
    put_char(r, c);
    return;
  }
  uint16_t pal = z(r, 0x86);
  uint16_t vadr = z(r, 0x76);
  tg_bus_write16(0x2116, vadr);
  tg_bus_write16(0x2118, glyph_word(c, accent, 0) | pal | 0x2000);
  tg_bus_write16(0x2116, (uint16_t) (vadr + 0x20));
  tg_bus_write16(0x2118, glyph_word(c, accent, 1) | pal | 0x2000);
  zs(r, 0x76, (uint16_t) (vadr + 1));
}

// The Portuguese pt (its '*n' prefix skipped) for the English line at $80, the English
// prefix already passed.
static void lang_line(TgRegs* r, const char* pt) {
  while(*pt == '*' && pt[1] != 0) pt += 2;
  while(*pt == '!') pt++;
  int n = tg3_lang_length(pt);
  tg_bus_write16(at(r, 0x0D2E), (n & 1) ? 0 : 0xFFFC);
  zs(r, 0x7E, (uint16_t) (n >> 1));
  uint16_t col = (uint16_t) (z(r, 0x7A) - z(r, 0x7E));
  zs(r, 0x7A, col);
  zs(r, 0x76, (uint16_t) (col + z(r, 0x76)));
  uint8_t c, a;
  while(*pt) {
    pt = tg3_lang_next(pt, &c, &a);
    put_letter(r, c, a);
  }
  uint16_t y = 0;
  while(text_byte(r, y) != 0) y++;
  zs(r, 0x80, (uint16_t) (z(r, 0x80) + y + 1));
  r->a = 0;
  r->y = 0;
  flags_nz16(r, z(r, 0x80));
}

// $0A:D9FD: the next line of the credits.
void Tg3CreditsLine(TgRegs* r) {
  const char* pt = tg3_lang_text(at(r, z(r, 0x80)));
  zs(r, 0x7A, 0x10);
  // The length, past the leading control characters.
  uint16_t y = 0;
  for(;;) {
    uint8_t c = text_byte(r, y);
    if(c == 0) break;
    if(c == '!') {
      zs(r, 0x84, 0x40);
      zs(r, 0x80, (uint16_t) (z(r, 0x80) + 1));
    } else if(c == '*') {
      zs(r, 0x80, (uint16_t) (z(r, 0x80) + 1));
      uint16_t n = (uint16_t) (text_byte(r, y) - 0x30);
      zs(r, 0x86, (uint16_t) (n << 10));
      zs(r, 0x80, (uint16_t) (z(r, 0x80) + 1));
    } else {
      y++;
    }
  }
  if(pt != NULL) {
    lang_line(r, pt);
    return;
  }
  tg_bus_write16(at(r, 0x0D2E), (y & 1) ? 0 : 0xFFFC);
  zs(r, 0x7E, (uint16_t) (y >> 1));
  r->c = true;
  uint16_t col = sbc16(r, z(r, 0x7A), z(r, 0x7E));
  zs(r, 0x7A, col);
  r->c = false;
  zs(r, 0x76, adc16(r, col, z(r, 0x76)));
  // The characters.
  r->y = 0;
  for(;;) {
    uint8_t c = text_byte(r, 0);
    if(c == 0) break;
    put_char(r, c);
    zs(r, 0x80, (uint16_t) (z(r, 0x80) + 1));
  }
  zs(r, 0x80, (uint16_t) (z(r, 0x80) + 1));
  r->a = 0;
  flags_nz16(r, z(r, 0x80));
}
