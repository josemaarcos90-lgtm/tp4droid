// Top Gear 3000: text on the title and option screens' background (bank $0A).
//
// $0A:B83C puts one character (A) at column $3A, row $3C of the tilemap buffer at
// $7F:0000 as two tiles, one over the other, and moves the column on. With $0D7C set it
// uses the big font (tiles from $81:CCD9: letters and a 15-mark punctuation list at
// $8A:B8DA, digits in palette $3C00); otherwise the small one (tiles from $C9C4/$CA3A).

#include <stddef.h>
#include <string.h>

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

static uint32_t at(const TgRegs* r, uint16_t a) { return ((uint32_t) r->db << 16) | a; }
static uint16_t rd16(uint32_t a) { return (uint16_t) (tg_bus_read8(a) | tg_bus_read8(a + 1) << 8); }

void Tg3TitleChar(TgRegs* r) {
  uint16_t font = rd16(at(r, 0x0D7C));
  bool big = font != 0;
  // The flags come back as the font test left them (PHP after LDX).
  r->n = (font & 0x8000) != 0;
  r->z = font == 0;
  uint16_t ch = r->a & 0xFF;
  zs(r, 0x36, z(r, 0x3A));
  zs(r, 0x38, z(r, 0x3C));
  zs(r, 0x36, (uint16_t) (z(r, 0x36) << 1));
  uint16_t pos = (uint16_t) ((z(r, 0x38) << 6) + z(r, 0x36));
  uint16_t a;
  if(big) {
    uint16_t pal = 0x3800, code;
    if(ch >= 0x30 && ch < 0x3A) {
      code = (uint16_t) (ch - 0x16);
      pal = 0x3C00;
    } else if(ch >= 0x41 && ch < 0x5B) {
      code = (uint16_t) (ch - 0x41);
    } else if(ch == 0x20) {
      code = 0x33;
    } else {
      code = 0x24;
      while(tg_bus_read8(0x8AB8D6u + code) != (uint8_t) ch && code != 0x32) code++;
      if(tg_bus_read8(0x8AB8D6u + code) != (uint8_t) ch) code = 0x33;
    }
    zs(r, 0x42, pal);
    uint16_t idx = (uint16_t) (code << 2);
    tg_bus_write16(0x7F0000u + pos, (uint16_t) ((rd16(0x81CCD9u + idx) | pal) + 0x100));
    a = (uint16_t) ((rd16(0x81CCDBu + idx) | pal) + 0x100);
    tg_bus_write16(0x7F0040u + pos, a);
  } else {
    uint16_t y = (uint16_t) ((ch - 0x20) << 1);
    tg_bus_write16(0x7F0000u + pos, rd16(at(r, (uint16_t) (0xC9C4 + y))) | 0x3C00);
    a = rd16(at(r, (uint16_t) (0xCA3A + y))) | 0x3C00;
    tg_bus_write16(0x7F0040u + pos, a);
  }
  zs(r, 0x3A, (uint16_t) (z(r, 0x3A) + 1));
  r->a = a;
  r->x = pos;
}

// ---- Portuguese (tg_port_lang 1 only) ---------------------------------------------------
// The translation is drawn letter by letter through $0A:B83C, as the English is. An accented
// letter is the plain letter whose tilemap words are then pointed at tiles made here, in BG
// tiles $1F0-$1FB: blank and unused on the title, menu, options, password and VS screens
// (the font is at $100-$1B9; the text background's characters start at VRAM word 0).

enum { kAccentTile = 0x1F0 };

// The 8x16 letter at tilemap words top/bottom as pixels (flips applied).
static void letter_px(uint16_t top, uint16_t bottom, uint8_t px[128]) {
  uint16_t w[16];
  tg_port_vram_read((uint16_t) ((top & 0x3FF) * 16), w, 16);
  tg3_lang_tile_to_px(w, 4, px, top & 0x4000, top & 0x8000);
  tg_port_vram_read((uint16_t) ((bottom & 0x3FF) * 16), w, 16);
  tg3_lang_tile_to_px(w, 4, px + 64, bottom & 0x4000, bottom & 0x8000);
}

// How many pixels differ between rows a and b.
static int row_diff(const uint8_t* px, int a, int b) {
  int n = 0;
  for(int x = 0; x < 8; x++) n += px[a * 8 + x] != px[b * 8 + x];
  return n;
}

// Drops the row in rows from..to most like the next row (the first such going down; going
// up, the last), shifting the rows above it down (up: the rows below it up).
static void drop_row(uint8_t* px, int from, int to, bool up) {
  int best = up ? to : from;
  for(int y = from; y <= to; y++) {
    int d = row_diff(px, y, y + 1), b = row_diff(px, best, best + 1);
    if(d < b || (up && d == b)) best = y;
  }
  if(up) {
    memmove(px + best * 8, px + (best + 1) * 8, (size_t) ((15 - best) * 8));
    memset(px + 15 * 8, 0, 8);
  } else {
    memmove(px + 8, px, (size_t) (best * 8));
    memset(px, 0, 8);
  }
}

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

// A tilde over the squashed letter, wider than the shared one (which reads as a diaeresis
// at this size).
static void put_tilde(uint8_t* px, uint8_t ink, uint8_t outline) {
  static const char* const kMark[2] = { ".##..#", "#..##." };
  int top = 0;
  while(top < 8) {
    int x = 0;
    while(x < 8 && px[top * 8 + x] == 0) x++;
    if(x < 8) break;
    top++;
  }
  int y0 = top >= 3 ? top - 3 : 0;
  for(int r = 0; r < 2; r++)
    for(int i = 0; i < 6; i++)
      if(kMark[r][i] == '#') {
        px[(y0 + r) * 8 + 1 + i] = ink;
        if(px[(y0 + r + 1) * 8 + 1 + i] == 0) px[(y0 + r + 1) * 8 + 1 + i] = outline;
      }
}

// Gives the letter just drawn at buffer offset pos its accent. The marks are in the font's
// own colours: the small font's near white with its dark grey outline, the big font's body
// colour with its outline.
static void put_accent(uint16_t pos, uint8_t c, uint8_t accent, bool big) {
  int slot = accent_slot(c, accent);
  if(slot < 0) return;
  uint32_t at_top = 0x7F0000u + pos, at_bottom = 0x7F0040u + pos;
  uint16_t top = rd16(at_top), bottom = rd16(at_bottom);
  uint8_t px[128];
  letter_px(top, bottom, px);
  bool cedilla = accent == TG3_CEDILLA;
  uint8_t ink = big ? 1 : 9, outline = big ? 3 : 15;
  // Squash the letter (the rows most like their neighbours) to make room for the mark: three
  // rows above it in the top tile, or two under it in the bottom one for the cedilla.
  for(int n = 0; n < (cedilla ? 2 : 3); n++) drop_row(px, cedilla ? 8 : 1, cedilla ? 13 : 6, cedilla);
  if(accent == TG3_TILDE) put_tilde(px, ink, outline);
  else tg3_lang_accent(px, 8, 16, accent, ink, cedilla ? 0 : outline);
  uint16_t w[16], tile = (uint16_t) (kAccentTile + slot);
  tg3_lang_px_to_tile(px + (cedilla ? 64 : 0), 4, w);
  tg3_lang_put_tile((uint16_t) (tile * 16), w, 16);
  if(cedilla) tg_bus_write16(at_bottom, (uint16_t) ((bottom & 0x3C00) | tile));
  else tg_bus_write16(at_top, (uint16_t) ((top & 0x3C00) | tile));
}

static void put_char(TgRegs* r, uint8_t c, uint16_t site) {
  r->a = (uint16_t) ((r->a & 0xFF00) | c);
  const TgPortFunc* fn = tg_port_find(0x0AB83C);
  if(fn != NULL) {
    fn->fn(r);
    if(!tg_port_take_declined()) return;
  }
  tg_call_jsr(r, 0xB83C, (uint16_t) (site + 3), TG_MX_A8_I16);
}

// $0A:B6AA: a zero-ended string (A, in the data bank) centred between columns $3E and
// $40 on row $3C, or blanked with spaces while $68 is set. Unless $86 is set, it then
// marks row $3C's entry at $0D04 by whether the string's length is odd.
void Tg3TitleLine(TgRegs* r) {
  tg_port_checkpoint_fresh = true;  // (these screens never show during a championship)
  uint16_t x = r->x, str = r->a;
  if(z(r, 0x86) == 0 && ((uint16_t) (z(r, 0x3C) - 0x0A) & 0x8000)) {
    tg_port_decline();  // the original returns through the pushed Y here
    return;
  }
  uint16_t span = (uint16_t) (z(r, 0x40) - z(r, 0x3E));
  zs(r, 0x42, (uint16_t) (span >> 1));
  zs(r, 0x44, str);
  // The Portuguese, if any: its length centres the line, marks it odd and sizes the menu
  // cursor ($5A, read by $0A:A469).
  const char* pt = tg_port_lang == 1 ? tg3_lang_text(at(r, str)) : NULL;
  uint16_t len = 0;
  if(pt != NULL) len = (uint16_t) tg3_lang_length(pt);
  else while(tg_bus_read8(at(r, (uint16_t) (str + len))) != 0) len++;
  zs(r, 0x5A, len);
  zs(r, 0x46, (uint16_t) (len >> 1));
  uint16_t a = (uint16_t) (z(r, 0x42) - z(r, 0x46));
  uint32_t s = (uint32_t) a + z(r, 0x3E);
  uint16_t res = (uint16_t) s;
  r->c = s > 0xFFFF;
  r->v = (~(a ^ z(r, 0x3E)) & (a ^ res) & 0x8000) != 0;
  zs(r, 0x3A, (uint16_t) (res + 1));
  r->a = (uint16_t) (res + 1);
  for(uint16_t y = 0; pt != NULL; y++) {
    uint8_t c, accent;
    r->y = y;
    if(*pt == 0) {
      r->a = (r->a & 0xFF00);
      break;
    }
    pt = tg3_lang_next(pt, &c, &accent);
    if(g_ram[(uint16_t) (r->d + 0x68)] != 0) {
      put_char(r, 0x20, 0xB6E5);
      continue;
    }
    uint16_t pos = (uint16_t) ((z(r, 0x3C) << 6) + (z(r, 0x3A) << 1));
    put_char(r, c, 0xB6EF);
    if(accent != TG3_PLAIN) put_accent(pos, c, accent, rd16(at(r, 0x0D7C)) != 0);
  }
  for(uint16_t y = 0; pt == NULL; y++) {
    uint8_t c = tg_bus_read8(at(r, (uint16_t) (str + y)));
    r->y = y;
    if(c == 0) {
      r->a = (r->a & 0xFF00);
      break;
    }
    bool blank = g_ram[(uint16_t) (r->d + 0x68)] != 0;
    if(blank) put_char(r, 0x20, 0xB6E5);
    else put_char(r, c, 0xB6EF);
  }
  uint16_t flag = z(r, 0x86);
  r->a = flag;
  if(flag == 0) {
    uint16_t row = z(r, 0x3C);
    uint16_t d = (uint16_t) (row - 0x0A);
    r->c = row >= 0x0A;
    r->v = ((row ^ 0x0A) & (row ^ d) & 0x8000) != 0;
    r->a = (z(r, 0x5A) & 1) ? 4 : 0;
    tg_bus_write16(at(r, (uint16_t) (0x0D04 + d)), r->a);
  }
  r->x = x;
  r->n = (x & 0x8000) != 0;
  r->z = x == 0;
}
