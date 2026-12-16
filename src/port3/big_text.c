// Top Gear 3000: text in the big proportional sprite font, 16x16 sprites (bank $00).
//
// $00:8704 turns a zero-ended string (A: its bank, X: its address) into sprites, one a
// character, from the place in Y (low byte across, high byte down) into the sprite buffer
// at $0900 + the next slot ($74), in the string's bank. Letters are glyphs 0-25, digits
// 26-35 and '_', '!', '.' (the list at $80:879B) 36-38; any other character is used as its
// own glyph number. Glyph g is the 16x16 block at tile (g * 2 & $0E) + (g * 4 & $FFE0) + $14,
// with the large-size bit set, and moves the place on by its width (the table at $80:87B8).
// A space moves on 6 pixels, a byte with bit 7 set is skipped. Used for the player's name
// on the setup screens ($00:C99D, $00:CA5F) and EXIT and the button letters on the
// controls screen ($00:CDD8..CE5A).
//
// All text bytes are read through text_byte() and every character is drawn by
// big_char(): the two places to change for other text.

#include <stddef.h>

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }
static void zb(const TgRegs* r, uint8_t o, uint8_t v) { g_ram[(uint16_t) (r->d + o)] = v; }

// One byte of the string.
static uint8_t text_byte(uint32_t bank, uint16_t x) { return tg_bus_read8(bank | x); }

// 8-bit ADC (carry clear) with the carry and overflow it leaves.
static uint8_t add8(TgRegs* r, uint8_t a, uint8_t b) {
  unsigned s = (unsigned) a + b;
  r->v = (~(a ^ b) & (a ^ s) & 0x80) != 0;
  r->c = s > 0xFF;
  return (uint8_t) s;
}

// Character c at the place in $16, into sprite slot *y of the buffer in bank. Returns
// whether a sprite was drawn.
static bool big_char(TgRegs* r, uint32_t bank, uint8_t c, uint16_t* y) {
  if(c == 0x20) {
    zb(r, 0x16, add8(r, (uint8_t) z(r, 0x16), 6));
    return false;
  }
  uint16_t code = c;
  if(c >= 0x30 && c < 0x3A) code = (uint16_t) (c - 0x16);
  else if(c >= 0x41 && c < 0x5B) code = (uint16_t) (c - 0x41);
  else {
    for(uint16_t i = 0x24; i < 0x27; i++)
      if(tg_bus_read8(0x808777u + i) == c) {
        code = i;
        break;
      }
  }
  zs(r, 0x18, (uint16_t) ((code << 1) & 0x0E));
  uint16_t tile = (uint16_t) ((z(r, 0x18) | ((code << 2) & 0xFFE0)) + z(r, 0x14));
  tg_bus_write16((bank | 0x0902) + *y, tile);
  tg_bus_write16((bank | 0x0900) + *y, z(r, 0x16));
  tg_bus_write16((bank | 0x0B01) + *y, 0x0100);
  zb(r, 0x16, add8(r, tg_bus_read8(0x8087B8u + code), (uint8_t) z(r, 0x16)));
  *y = (uint16_t) (*y + 4);
  return true;
}

// Portuguese (tg_port_lang 1): the string at bank:X (EXIT on the controls screen), or a
// default player name in RAM, as the translation says. None of them has an accent.
static const char* lang_text(uint32_t bank, uint16_t x) {
  if(tg_port_lang != 1) return NULL;
  const char* pt = tg3_lang_text(bank | x);
  if(pt != NULL) return pt;
  char name[16];
  int n = 0;
  while(n < (int) sizeof name - 1 && (name[n] = (char) text_byte(bank, (uint16_t) (x + n))) != 0) n++;
  name[n] = 0;
  return n < (int) sizeof name - 1 ? tg3_lang_name(name) : NULL;
}

void Tg3BigText(TgRegs* r) {
  uint32_t bank = (uint32_t) (r->a & 0xFF) << 16;
  uint8_t hi = (uint8_t) (r->a >> 8);  // B, until a character is drawn
  zs(r, 0x16, r->y);
  uint16_t y = z(r, 0x74), x = r->x;
  const char* pt = lang_text(bank, x);
  for(; pt != NULL && *pt != 0;) {
    uint8_t c, accent;
    pt = tg3_lang_next(pt, &c, &accent);
    if(big_char(r, bank, c, &y)) hi = 0x01;
  }
  while(pt != NULL && text_byte(bank, x) != 0) x++;
  for(; pt == NULL; x++) {
    uint8_t c = text_byte(bank, x);
    if(c == 0) break;
    if(c & 0x80) continue;
    if(big_char(r, bank, c, &y)) hi = 0x01;
  }
  zs(r, 0x74, y);
  r->y = z(r, 0x16);
  r->x = x;
  r->a = (uint16_t) (hi << 8);
  flags_nz16(r, r->y);
}
