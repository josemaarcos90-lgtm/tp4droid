// Top Gear 3000: the VS mode screens' 8x8 text (bank $0A).
//
// $0A:B730 draws one character with the 8x8 font at $0A:CB31 (a tile word per character,
// ASCII - $20). With $88 clear it is a tile (palette $3880) at column $3A, row $3C of the
// tilemap buffer at $7F:0000, and the column moves on. With $88 set it is a title object
// (the next slot from $8C, at x $3A, y $3C, palette $3E80) and $3A/$8A move on by the
// character's width (the table at $0A:B7AC, 7 px; a space is 7 px). $0A:B721 does the
// latter at x X, y Y (the single 'I' and 'T' of the name entry, $0A:AB6B-ABCB).
//
// $0A:B072 prints a zero-ended string (A, in the data bank) from there: the players' names,
// READY, the car letters "A B C D", the name entry's letter grid and "SPC DEL EXI".
// $0A:A9A7 prints a player's car stats when the choice changed: the record at
// $0A:CE63 + 2 * car (one byte before the text), 00 starting a new line, FF ending it.
//
// All text bytes are read through text_byte() and every character is drawn by
// vs_char(): the two places to change for other text.

#include <stddef.h>
#include <string.h>

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

// An address in the data bank (absolute indexed: carries into the next bank).
static uint32_t at(const TgRegs* r, uint16_t a, uint16_t i) {
  return ((((uint32_t) r->db << 16) | a) + i) & 0xFFFFFF;
}
static uint16_t rd16(uint32_t a) { return (uint16_t) (tg_bus_read8(a) | tg_bus_read8((a + 1) & 0xFFFFFF) << 8); }

// One byte of a string: ($ptr),y in the data bank.
static uint8_t text_byte(const TgRegs* r, uint16_t ptr, uint16_t y) { return tg_bus_read8(at(r, ptr, y)); }

// $0A:B730: character c (see above). It keeps X, Y and the flags; A is left with the tile
// word (background), or $8A after the move (object).
static void vs_char(TgRegs* r, uint8_t c) {
  uint16_t idx = (uint16_t) ((uint16_t) (c - 0x20) << 1);
  if(z(r, 0x88) == 0) {
    zs(r, 0x36, z(r, 0x3A));
    zs(r, 0x38, z(r, 0x3C));
    // $0A:B909: the buffer offset; $36 keeps the column doubled.
    zs(r, 0x36, (uint16_t) (z(r, 0x36) << 1));
    uint16_t pos = (uint16_t) ((z(r, 0x38) << 6) + z(r, 0x36));
    uint16_t tile = rd16(at(r, 0xCB31, idx)) | 0x3880;
    tg_bus_write16(0x7F0000u + pos, tile);
    zs(r, 0x3A, (uint16_t) (z(r, 0x3A) + 1));
    r->a = tile;
    return;
  }
  uint16_t step;
  if(c == 0x20) {
    step = 7;
  } else {
    uint16_t tile = rd16(at(r, 0xCB31, idx)) | 0x3E80;
    // $0A:A25D: the next object slot.
    uint16_t slot = z(r, 0x8C);
    zs(r, 0x8C, (uint16_t) (slot + 2));
    tg_bus_write16(at(r, 0x0600, slot), z(r, 0x3A));
    tg_bus_write16(at(r, 0x0700, slot), z(r, 0x3C));
    tg_bus_write16(at(r, 0x0500, slot), 0xFFFF);
    tg_bus_write16(at(r, 0x0800, slot), tile);
    step = rd16(at(r, 0xB7AC, idx));
  }
  // $3A and $8A move on; the carry out of the first sum goes into the second.
  uint32_t s = (uint32_t) z(r, 0x3A) + step;
  zs(r, 0x3A, (uint16_t) s);
  uint16_t a = (uint16_t) (z(r, 0x8A) + step + (s > 0xFFFF ? 1 : 0));
  zs(r, 0x8A, a);
  r->a = a;
}

// ---- Portuguese (tg_port_lang 1 only) ---------------------------------------------------
// The translation of a line (looked up by the address of its first character; a default
// player name by its content) is drawn letter by letter through vs_char(). An accented
// letter is the plain one whose tile (background) or object tile is then pointed at a tile
// made here: the letter squashed to six rows by dropping two rows that repeat the shape of
// the next, the mark in the two rows above (the cedilla in the two below). Those tiles are
// $1E0-$1EB: blank and unused on the VS screens (the font is $80-$BD; the background's
// characters start at VRAM word 0 and the objects' two name tables at words 0 and $1000, so a
// tile number means the same VRAM to both).

enum { kAccentTile = 0x1E0 };

static int accent_slot(uint8_t c, uint8_t accent) {
  static const char kSlots[][2] = {
    {'A', TG3_ACUTE}, {'A', TG3_TILDE}, {'A', TG3_CIRCUMFLEX}, {'A', TG3_GRAVE},
    {'E', TG3_ACUTE}, {'E', TG3_CIRCUMFLEX}, {'I', TG3_ACUTE}, {'O', TG3_ACUTE},
    {'O', TG3_CIRCUMFLEX}, {'O', TG3_TILDE}, {'U', TG3_ACUTE}, {'C', TG3_CEDILLA},
  };
  for(int i = 0; i < (int) (sizeof kSlots / sizeof kSlots[0]); i++)
    if(kSlots[i][0] == (char) c && kSlots[i][1] == (char) accent) return i;
  return -1;
}

// How many pixels differ between rows a and b.
static int shape_diff(const uint8_t* px, int a, int b) {
  int n = 0;
  for(int x = 0; x < 8; x++) n += px[a * 8 + x] != px[b * 8 + x];
  return n;
}

// The tile word w (its tile number) with letter c's accent: the same word pointing at the
// accented copy, made if needed.
static uint16_t accent_word(uint16_t w, uint8_t c, uint8_t accent, uint16_t mask) {
  int slot = accent_slot(c, accent);
  if(slot < 0) return w;
  uint16_t words[16];
  uint8_t px[64], out[64];
  tg_port_vram_read((uint16_t) ((w & mask) * 16), words, 16);
  tg3_lang_tile_to_px(words, 4, px, false, false);
  // Drop the two inner rows most like the row under them (the outline rows 0 and 7 stay).
  int rows = 8;
  for(int n = 0; n < 2; n++) {
    int best = 1;
    for(int y = 2; y < rows - 2; y++)
      if(shape_diff(px, y, y + 1) < shape_diff(px, best, best + 1)) best = y;
    memmove(px + best * 8, px + (best + 1) * 8, (size_t) ((rows - 1 - best) * 8));
    rows--;
  }
  bool cedilla = accent == TG3_CEDILLA;
  memset(out, 0, sizeof out);
  memcpy(out + (cedilla ? 0 : 16), px, 48);
  tg3_lang_accent(out, 8, 8, accent, 1, 0);
  tg3_lang_px_to_tile(out, 4, words);
  uint16_t tile = (uint16_t) (kAccentTile + slot);
  tg3_lang_put_tile((uint16_t) (tile * 16), words, 16);
  return (uint16_t) ((w & ~mask) | tile);
}

// vs_char() for a letter of a translation.
static void vs_lang_char(TgRegs* r, uint8_t c, uint8_t accent) {
  if(c == TG3_ORDINAL) c = 'O';
  bool object = z(r, 0x88) != 0;
  uint16_t pos = (uint16_t) ((z(r, 0x3C) << 6) + (z(r, 0x3A) << 1)), slot = z(r, 0x8C);
  vs_char(r, c);
  if(accent == TG3_PLAIN || c == ' ') return;
  if(object) {
    uint32_t a = at(r, 0x0800, slot);
    tg_bus_write16(a, accent_word(rd16(a), c, accent, 0x01FF));
  } else {
    tg_bus_write16(0x7F0000u + pos, accent_word(rd16(0x7F0000u + pos), c, accent, 0x03FF));
  }
}

// The Portuguese for the string at str (data bank), or NULL.
static const char* lang_text(const TgRegs* r, uint16_t str) {
  if(tg_port_lang != 1) return NULL;
  const char* pt = tg3_lang_text(at(r, str, 0));
  if(pt != NULL) return pt;
  char name[16];
  int n = 0;
  while(n < (int) sizeof name - 1 && (name[n] = (char) text_byte(r, str, (uint16_t) n)) != 0) n++;
  name[n] = 0;
  return n < (int) sizeof name - 1 ? tg3_lang_name(name) : NULL;
}

void Tg3VsChar(TgRegs* r) {
  vs_char(r, (uint8_t) r->a);
}

// $0A:B721: character A as a title object at x X, y Y. X is left 1 and N/Z clear.
void Tg3VsCharAt(TgRegs* r) {
  // The name entry's EXIT is "EXI" plus this T (y $48 or $B8); SAI + R reads SAIR.
  if(tg_port_lang == 1 && (uint8_t) r->a == 'T' && (r->y == 0x48 || r->y == 0xB8)) r->a = (uint16_t) ((r->a & 0xFF00) | 'R');
  zs(r, 0x3A, r->x);
  zs(r, 0x3C, r->y);
  r->x = 1;
  zs(r, 0x88, 1);
  r->n = false;
  r->z = false;
  vs_char(r, (uint8_t) r->a);
  zs(r, 0x88, 0);
}

// $0A:B072: the zero-ended string at A (data bank), each character through $0A:B730.
// It keeps X and Y; A is left with its low byte 0, N/Z as X.
static void vs_line(TgRegs* r) {
  uint16_t str = r->a;
  zs(r, 0x8A, 0);
  zs(r, 0x44, str);
  const char* pt = lang_text(r, str);
  if(pt != NULL) {
    while(*pt) {
      uint8_t c, accent;
      pt = tg3_lang_next(pt, &c, &accent);
      r->a = (uint16_t) ((r->a & 0xFF00) | c);
      vs_lang_char(r, c, accent);
    }
    r->a &= 0xFF00;
    flags_nz16(r, r->x);
    return;
  }
  for(uint16_t y = 0;; y++) {
    uint8_t c = text_byte(r, str, y);
    r->a = (uint16_t) ((r->a & 0xFF00) | c);
    if(c == 0) break;
    vs_char(r, c);
  }
  flags_nz16(r, r->x);
}

void Tg3VsLine(TgRegs* r) {
  vs_line(r);
}

// $0A:A9A7: player X / 2's car stats, if the car ($0DB4,X) is not the one shown ($0DAC,X).
// The area is cleared ($0A:AE46), the car letters printed at the player's place
// ($0A:AA92/$0A:AA9A + X), and the stats from the next row on.
void Tg3VsCarStats(TgRegs* r) {
  uint16_t x = r->x;
  uint16_t car = rd16(at(r, 0x0DB4, x));
  r->a = car;
  cmp16(r, car, rd16(at(r, 0x0DAC, x)));
  if(r->z) return;
  tg_bus_write16(at(r, 0x0DAC, x), car);
  uint16_t rec = rd16(at(r, 0xCE63, (uint16_t) (car << 1)));
  zs(r, 0x42, rec);
  uint16_t col = rd16(at(r, 0xAA92, x)), row = rd16(at(r, 0xAA9A, x));
  r->a = row;
  r->y = (uint16_t) (car << 1);
  r->c = (car & 0x8000) != 0;  // ASL A
  flags_nz16(r, row);
  tg_call_jsr(r, 0xAE46, 0xA9C4, TG_MX_16);
  // $0A:AA71: the car letters.
  r->x = x;
  zs(r, 0x3A, col);
  zs(r, 0x3C, row);
  r->a = 0xCE5B;
  vs_line(r);
  zs(r, 0x3C, (uint16_t) (row + 1));
  zs(r, 0x3A, col);
  r->a = col;
  bool line_start = true;
  for(uint16_t y = 0;; y++) {
    const char* pt = line_start ? lang_text(r, (uint16_t) (rec + y)) : NULL;
    line_start = false;
    if(pt != NULL) {
      // The line's translation, then on to its end in the record.
      while(*pt) {
        uint8_t c, accent;
        pt = tg3_lang_next(pt, &c, &accent);
        vs_lang_char(r, c, accent);
      }
      while(text_byte(r, rec, y) != 0 && text_byte(r, rec, y) != 0xFF) y++;
    }
    uint8_t c = text_byte(r, rec, y);
    r->a = (uint16_t) ((r->a & 0xFF00) | c);
    r->y = y;
    if(c == 0xFF) {
      r->n = false;
      r->z = true;
      r->c = true;
      return;
    }
    if(c == 0) {
      // A new line at the player's column.
      r->a = col;
      zs(r, 0x3A, col);
      zs(r, 0x3C, (uint16_t) (z(r, 0x3C) + 1));
      line_start = true;
      continue;
    }
    // CMP #$FF
    r->c = false;
    vs_char(r, c);
  }
}
