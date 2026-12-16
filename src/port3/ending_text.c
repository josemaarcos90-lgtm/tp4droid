// Top Gear 3000: the ending's text (bank $0A).
//
// $0A:D595 runs every other frame of the ending and types the next character of the
// script at $52 (data bank; easy $FC75, medium $FD69, hard $FEC7, set at $0A:D174..D180),
// unless $54 still counts down a pause. Control characters: '^' new line (column 2, next
// row), '#' a pause of 32 calls, '%' clears the text ($0A:B981) and goes back to row 1,
// '$' + word jumps to code in bank $0A (scene changes). Other characters go through
// $0A:D83F: one tile from the 8x8 font at $0A:CB31 (ASCII - $20), palette $3100, at column
// $36, row $38 of the tilemap buffer at $7F:0000; $0A:D884 puts the cursor sprite after it.
//
// The script bytes are read through text_byte() and every character is drawn by
// put_char(): the two places to change for other text.

#include <stddef.h>
#include <string.h>

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

// An address in the data bank (absolute addressing).
static uint32_t at(const TgRegs* r, uint16_t a) { return ((uint32_t) r->db << 16) | a; }
static uint16_t rd16(uint32_t a) { return (uint16_t) (tg_bus_read8(a) | tg_bus_read8(a + 1) << 8); }

// One byte of the script.
static uint8_t text_byte(uint32_t adr) { return tg_bus_read8(adr & 0xFFFFFF); }

// $0A:D884: the cursor sprite (slot 0) after the text, at column $36, row $38. Leaves A
// $3202 and the carry from shifting the row.
static void cursor(TgRegs* r) {
  tg_bus_write16(at(r, 0x0600), (uint16_t) (z(r, 0x36) << 3));
  uint16_t row = z(r, 0x38);
  tg_bus_write16(at(r, 0x0700), (uint16_t) ((row << 3) - 1));
  tg_bus_write16(at(r, 0x0800), 0x3202);
  r->c = (row & 0x2000) != 0;
  r->a = 0x3202;
  r->n = false;
  r->z = false;
}

// $0A:D83F: character c at column $36, row $38; $36 moves on. It keeps X, Y and the flags;
// A is left with $3202.
static void put_char(TgRegs* r, uint8_t c) {
  bool n = r->n, v = r->v, zf = r->z, cf = r->c;
  zs(r, 0x3A, z(r, 0x36));
  zs(r, 0x3C, z(r, 0x38));
  // $0A:D873: the buffer offset; $3A keeps the column doubled.
  zs(r, 0x3A, (uint16_t) (z(r, 0x3A) << 1));
  uint16_t pos = (uint16_t) ((z(r, 0x3C) << 6) + z(r, 0x3A));
  uint16_t idx = (uint16_t) ((uint16_t) (c - 0x20) << 1);
  uint16_t tile = rd16((at(r, 0xCB31) + idx) & 0xFFFFFF) | 0x3100;
  tg_bus_write16(0x7F0000u + pos, tile);
  zs(r, 0x36, (uint16_t) (z(r, 0x36) + 1));
  zs(r, 0x50, 0);
  tg_bus_write16(at(r, 0x0500), 0);
  cursor(r);
  r->n = n; r->v = v; r->z = zf; r->c = cf;
}

// ---- Portuguese (only when tg3_lang_text finds a translation, i.e. tg_port_lang == 1) ----
// $52 still walks the ROM script exactly as the original, so the new lines, pauses, clears
// and scene jumps keep their order. When it reaches the first letter of a line that has a
// translation, the steps until the line's end (the next control character) type the
// Portuguese instead: a line of N English letters and M Portuguese ones takes max(N, M)
// steps; $52 stays on the first letter for the first max - N of them, and a shorter
// translation leaves the last steps blank (the cursor waits, as at a short line's end).
//
// The font: BG3 tiles $100-$13D (2bpp, tile base 0), each letter a fill (colours 1-2) in
// rows 1-6 with a black outline (colour 3) around it. An accented capital is the fill
// squashed to rows 3-6 (repeated rows dropped) with the mark in rows 0-1 and the outline
// between (a cedilla: rows 1-5 and the hook in rows 6-7), outlined again. They go in tiles $120-$12F, blank
// and unused on every ending screen (the ship, the beam, the alien craft and the
// presence; these are also sprite tiles $90-$97 of OBJ table 0, which no sprite uses).
enum { kAccFirst = 0x120, kAccCount = 16 };
static uint16_t acc_key[kAccCount];
static int acc_used;

// The tilemap word of character c with an accent.
static uint16_t glyph_word(const TgRegs* r, uint8_t c, uint8_t accent) {
  if(c < 0x20 || c >= 0x60) c = ' ';
  uint16_t word = rd16((at(r, 0xCB31) + (uint16_t) ((c - 0x20) << 1)) & 0xFFFFFF) | 0x3100;
  if(accent == TG3_PLAIN || c < 'A' || c > 'Z') return word;
  uint16_t key = (uint16_t) (c << 8 | accent);
  int i = 0;
  while(i < acc_used && acc_key[i] != key) i++;
  if(i == acc_used) {
    if(acc_used == kAccCount) return word;
    acc_key[acc_used++] = key;
  }
  uint16_t words[8];
  uint8_t px[64], m[64] = {0};
  tg_port_vram_read((uint16_t) ((word & 0x3FF) * 8), words, 8);
  tg3_lang_tile_to_px(words, 2, px, false, false);
  int top = 8, bottom = -1;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++)
      if(px[y * 8 + x] == 1 || px[y * 8 + x] == 2) {
        m[y * 8 + x] = 1;
        if(y < top) top = y;
        if(y > bottom) bottom = y;
      }
  if(accent != TG3_CEDILLA) {
    // Drop the first repeated rows until the fill starts at row 3.
    while(top < 3 && top < bottom) {
      int y = top + 1;
      while(y <= bottom && memcmp(m + y * 8, m + (y - 1) * 8, 8) != 0) y++;
      if(y > bottom) y = top + 1;
      memmove(m + (top + 1) * 8, m + top * 8, (size_t) (y - top) * 8);
      memset(m + top * 8, 0, 8);
      top++;
    }
    // The mark in rows 0-1, a row clear of the fill for the outline (tg3_lang_accent puts
    // it right above the fill, so it marks a copy raised by a row).
    uint8_t t[64] = {0};
    memcpy(t, m + 8, 7 * 8);
    tg3_lang_accent(t, 8, 8, accent, 1, 0);
    memcpy(m, t, 2 * 8);
  } else {
    tg3_lang_accent(m, 8, 8, accent, 1, 0);
  }
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int k = y * 8 + x;
      if(m[k]) px[k] = 1;
      else
        px[k] = (x > 0 && m[k - 1]) || (x < 7 && m[k + 1]) || (y > 0 && m[k - 8]) || (y < 7 && m[k + 8]) ? 3 : 0;
    }
  tg3_lang_px_to_tile(px, 2, words);
  tg3_lang_put_tile((uint16_t) ((kAccFirst + i) * 8), words, 8);
  return (uint16_t) (0x3100 | ((kAccFirst + i) & 0xFF));
}

static struct {
  bool on;
  uint16_t start, n;  // the English line: its first letter's address and length
  const char* pt;     // the Portuguese, not yet typed
  int m, k;           // its length; the step
} line;

static bool is_control(uint8_t c) { return c == 0 || c == '^' || c == '#' || c == '%' || c == '$' || c >= 0x80; }

// A step of the Portuguese at $52 = p; false if the original should take it.
static bool lang_step(TgRegs* r, uint16_t p) {
  if(line.on && (p < line.start || p >= line.start + line.n)) line.on = false;
  if(!line.on) {
    const char* pt = tg3_lang_text(at(r, p));
    if(pt == NULL || is_control(text_byte(at(r, p)))) return false;
    uint16_t n = 0;
    while(!is_control(text_byte(at(r, (uint16_t) (p + n))))) n++;
    line.on = true;
    line.start = p;
    line.n = n;
    line.pt = pt;
    line.m = tg3_lang_length(pt);
    line.k = 0;
  }
  int total = line.m > line.n ? line.m : line.n;
  if(line.k >= total - line.n) zs(r, 0x52, (uint16_t) (p + 1));
  if(*line.pt != 0) {
    uint8_t c, a;
    line.pt = tg3_lang_next(line.pt, &c, &a);
    uint16_t word = glyph_word(r, c, a);
    put_char(r, ' ');
    tg_bus_write16(0x7F0000u + (uint16_t) ((z(r, 0x3C) << 6) + z(r, 0x3A)), word);
  }
  line.k++;
  if(line.k >= total) line.on = false;
  r->y = 0;
  return true;
}

// $0A:D595: one step of the ending's text.
void Tg3EndingText(TgRegs* r) {
  tg_port_checkpoint_over = true;  // the championship is over: nothing left to carry on
  uint16_t wait = z(r, 0x54);
  if(wait != 0) {
    zs(r, 0x54, (uint16_t) (wait - 1));
    r->a = wait;
    flags_nz16(r, (uint16_t) (wait - 1));
    return;
  }
  uint16_t p = z(r, 0x52);
  if(tg_port_lang == 1 && lang_step(r, p)) return;
  uint8_t c = text_byte(at(r, p));
  if(c == '$') {
    // A jump to scene code, which returns to our caller over many frames: left to the
    // original.
    tg_port_decline();
    return;
  }
  zs(r, 0x52, (uint16_t) (p + 1));
  r->y = 0;
  r->a = c;
  switch(c) {
    case '^':  // new line
      r->c = true;
      cursor(r);
      r->a = 2;
      zs(r, 0x36, 2);
      zs(r, 0x38, (uint16_t) (z(r, 0x38) + 1));
      flags_nz16(r, z(r, 0x38));
      break;
    case '#':  // a pause
      r->c = true;
      cursor(r);
      r->a = 0x20;
      zs(r, 0x54, 0x20);
      r->n = false;
      r->z = false;
      break;
    case '%':  // clear
      r->c = true;
      r->z = true;
      r->n = false;
      tg_call_jsr(r, 0xB981, 0xD5E0, TG_MX_16);
      zs(r, 0x36, 2);
      zs(r, 0x38, 1);
      cursor(r);
      break;
    default:
      // The flags as the last CMP (#$24) left them.
      cmp16(r, c, 0x24);
      put_char(r, c);
      break;
  }
}
