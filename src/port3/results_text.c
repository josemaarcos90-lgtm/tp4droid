// Top Gear 3000: the race results' text (bank $00).
//
// The results screen ($00:E6C4..E71C) builds a list of text in RAM at $7F:2000 + $5E, then
// $00:EBF7 types it out as sprites, a few more characters each frame.
//
// $00:E8B5 copies one length-prefixed chunk ([len16] then len bytes; only the low byte of
// the length counts, 0 being 256) from $D419 + Y in the data bank ($81) to $7F:2000 + X.
// X and Y are left after it. $00:E8CE copies the player's name ($037E + z:$94, to its
// zero) and appends 00 01 00 14 (a new line 20 lines down). $00:E8F4 adds the place's
// ordinal (offsets at $D3C9) and POSITION (chunk $BE), or DID NOT FINISH (chunk $A8) when
// $03A8 + z:$94 is negative; $00:E911 the prize (offsets at $D3F1, entry $13 for a car
// that didn't finish).
//
// $00:EBF7 (A: the text's bank, X: the left edge, Y: the text) types the list. z:$C6 +=
// z:$E5 each frame and each whole $100 reveals one more character (z:$CC); the queue of
// 28 words at $7F:0000 + $5E (shifted on by one each frame, $FFFF = empty) holds the
// number of each newly revealed character, whose palette steps from the queue position.
// The text is drawn again from the start each time, up to z:$CC characters (z:$DF counts
// them): each character is two 8x8 sprites (the top and bottom words of the big font
// glyph at $81:CCD9: letters c - 'A', digits c - $16, the signs at $80:EDE7 from 36 on) at
// the pen z:$CA (moving on 8 px) into the sprite buffer at $81:0900 + z:$74. A space only
// moves the pen. A 00 byte starts a control (the jump table at $00:EDDB):
//   00 00     end (z:$C6 = 0: nothing more is revealed)
//   00 01 ww  new line: z:$C8 = z:$CA = z:$C8 + ww
//   00 02 nn  pause nn frames (z:$D1 counts them; the queue's last word is set empty)
//   00 03     no cursor ($8000 into z:$E1)
//   00 04 ww  pictures on: while z:$D3 is not 0, each pair of characters is instead one
//             16x16 sprite, tiles from the table at $81:D2E3 + z:$D3 (z:$D3 += 2)
//   00 05     pictures off
// Last comes the blinking cursor (z:$E1 counts $3B frames, shown while >= $1E; reset to $3B
// when the queue's 14th word is not empty), glyph $81:CDA1/$81:CDA3.
//
// Chunks are read through results_chunk() and the name through results_name(); in $00:EBF7
// the text is read through results_text_word() and every character is drawn by
// results_char(): the places to change for other text.

#include "../port/port.h"

#include <string.h>

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }
static void zb(const TgRegs* r, uint8_t o, uint8_t v) { g_ram[(uint16_t) (r->d + o)] = v; }

// An address in the data bank (absolute indexed: carries into the next bank).
static uint32_t at(const TgRegs* r, uint16_t a, uint16_t i) {
  return ((((uint32_t) r->db << 16) | a) + i) & 0xFFFFFF;
}
// Long addresses (long indexed: carries into the next bank).
static uint16_t rd16(uint32_t a) {
  return (uint16_t) (tg_bus_read8(a & 0xFFFFFF) | tg_bus_read8((a + 1) & 0xFFFFFF) << 8);
}
static void wr16(uint32_t a, uint16_t v) {
  tg_bus_write8(a & 0xFFFFFF, (uint8_t) v);
  tg_bus_write8((a + 1) & 0xFFFFFF, (uint8_t) (v >> 8));
}
// The list in bank $7F.
static uint16_t list16(uint16_t o, uint16_t x) { return rd16(0x7F0000u + o + x); }
static void list_set16(uint16_t o, uint16_t x, uint16_t v) { wr16(0x7F0000u + o + x, v); }

// ---- Portuguese ---------------------------------------------------------------------------
// With tg_port_lang on, a chunk's text runs are replaced (control codes kept) by the Portuguese
// from tg3_lang_text, keyed by the address of the run's first character (CONGRATULATION, its
// final S after 00 05, POSITION, the ordinals, the prizes ...), and default names by
// tg3_lang_name, as the list is built in $7F:2000. The secret bonus text, typed straight from
// ROM, is translated into a C copy that $00:EBF7 reads instead. Accented capitals and "º" are
// byte codes $80+ (kSpecial) that only this file's $00:EBF7 knows: each is drawn like any
// character (two 8x8 sprites, so no extra OAM entries), with a new top tile (the letter
// squashed by three repeated rows, the mark above it) and, when the letter changes there
// (or for a cedilla, "º"), a new bottom tile. The new tiles are sprite tiles $140-$177 (the
// second name table, VRAM words $5400-$577F), blank and unused all through the results
// screens (the mode 7 car lives in $0000-$3FFF, the font and the other sprites elsewhere).

static const struct { uint8_t c, accent; } kSpecial[] = {
  {'A', TG3_ACUTE}, {'A', TG3_GRAVE}, {'A', TG3_CIRCUMFLEX}, {'A', TG3_TILDE}, {'E', TG3_ACUTE},
  {'E', TG3_CIRCUMFLEX}, {'I', TG3_ACUTE}, {'O', TG3_ACUTE}, {'O', TG3_CIRCUMFLEX}, {'O', TG3_TILDE},
  {'U', TG3_ACUTE}, {'C', TG3_CEDILLA}, {TG3_ORDINAL, TG3_PLAIN},
};
enum { SPECIAL = 0x80, NSPECIAL = sizeof kSpecial / sizeof kSpecial[0] };
enum { LANG_TILE0 = 0x140, LANG_TILES = 0x38 };

// UTF-8 Portuguese -> this font's bytes. Returns how many.
static int lang_encode(const char* s, uint8_t* out, int max) {
  int n = 0;
  while(*s && n < max) {
    uint8_t c, a;
    s = tg3_lang_next(s, &c, &a);
    if(c >= 'a' && c <= 'z') c = (uint8_t) (c - 0x20);
    uint8_t b = c;
    if(a != TG3_PLAIN || c == TG3_ORDINAL)
      for(int i = 0; i < NSPECIAL; i++)
        if(kSpecial[i].c == c && kSpecial[i].accent == a) b = (uint8_t) (SPECIAL + i);
    out[n++] = b;
  }
  return n;
}

// Text bytes (runs between controls) translated; the start of buf is at long address adr.
// Returns the new length, or -1 if no run has a translation.
static int lang_text(uint32_t adr, const uint8_t* buf, int n, uint8_t* out, int max) {
  int i = 0, m = 0, any = 0, pictures = -1;
  while(i < n) {
    if(buf[i] == 0) {
      int len = 2;
      if(i + 1 < n && (buf[i + 1] == 1 || buf[i + 1] == 2 || buf[i + 1] == 4)) len = 4;
      if(i + 1 < n && buf[i + 1] == 4) pictures = m;
      for(int k = 0; k < len && i < n && m < max; k++) out[m++] = buf[i++];
      continue;
    }
    int j = i;
    while(j < n && buf[j] != 0) j++;
    const char* pt = tg3_lang_text(adr + (uint32_t) i);
    if(pt) {
      any = 1;
      if(pictures >= 0) {
        // 00 04 ww draws the text as ready-made pictures of the English letters, two to a
        // 16x16 sprite: make it 00 05 00 05 (pictures off, twice: the same 4 bytes).
        out[pictures + 1] = 5;
        out[pictures + 2] = 0;
        out[pictures + 3] = 5;
        pictures = -1;
      }
      m += lang_encode(pt, out + m, max - m);
    } else {
      for(int k = i; k < j && m < max; k++) out[m++] = buf[k];
    }
    i = j;
  }
  return any ? m : -1;
}

static struct { uint8_t code, half; } lang_slot[LANG_TILES];
static int lang_slots, lang_next;

static uint16_t lang_vram(uint16_t tile) {
  uint16_t base = tg_port_obj_base();
  return (uint16_t) (tile < 0x100 ? base + tile * 16 : base + 0x1000 + (tile - 0x100) * 16);
}

static uint16_t lang_tile(uint8_t code, uint8_t half, const uint8_t px[64]) {
  int i;
  for(i = 0; i < lang_slots; i++)
    if(lang_slot[i].code == code && lang_slot[i].half == half) break;
  if(i == lang_slots) {
    if(lang_slots < LANG_TILES) i = lang_slots++;
    else i = lang_next++ % LANG_TILES;
    lang_slot[i].code = code, lang_slot[i].half = half;
  }
  uint16_t w[16];
  tg3_lang_px_to_tile(px, 4, w);
  tg3_lang_put_tile(lang_vram((uint16_t) (LANG_TILE0 + i)), w, 16);
  return (uint16_t) (LANG_TILE0 + i);
}

static void lang_tile_px(uint16_t word, uint8_t px[64]) {
  uint16_t w[16];
  tg_port_vram_read(lang_vram(word & 0x1FF), w, 16);
  tg3_lang_tile_to_px(w, 4, px, word & 0x4000, word & 0x8000);
}

// Colour ink (pixels next to it, where blank, become outline) for the mark's pixels.
static void lang_outline(uint8_t* px, int y0, int y1, uint8_t ink, uint8_t outline) {
  for(int y = y0; y < y1; y++)
    for(int x = 0; x < 8; x++) {
      if(px[y * 8 + x]) continue;
      for(int dy = -1; dy <= 1; dy++)
        for(int dx = -1; dx <= 1; dx++) {
          int x2 = x + dx, y2 = y + dy;
          if(x2 >= 0 && x2 < 8 && y2 >= y0 && y2 < y1 && px[y2 * 8 + x2] == ink) px[y * 8 + x] = outline;
        }
    }
}

// Drops k rows that repeat the row above them, searching rows from..to-1 (from the top down);
// the rows above the dropped ones move down (up: the rows below move up). Returns how many.
static int lang_squash(uint8_t px[128], int k, int from, int to, int up) {
  int done = 0;
  while(done < k) {
    int r = -1;
    for(int y = from + 1; y < to; y++)
      if(memcmp(px + y * 8, px + (y - 1) * 8, 8) == 0) {
        r = y;
        break;
      }
    if(r < 0) break;
    if(up) {
      memmove(px + r * 8, px + (r + 1) * 8, (size_t) (15 - r) * 8);
      memset(px + 15 * 8, 0, 8);
    } else {
      memmove(px + 8, px, (size_t) r * 8);
      memset(px, 0, 8);
      from++;
    }
    to--;
    done++;
  }
  return done;
}

// The glyph words (top, bottom) of special character code (SPECIAL + i), its tiles made.
static void lang_glyph(uint8_t code, uint16_t* top, uint16_t* bottom) {
  uint8_t c = kSpecial[code - SPECIAL].c, accent = kSpecial[code - SPECIAL].accent;
  uint8_t base = c == TG3_ORDINAL ? 'O' : c;
  uint16_t gi = (uint16_t) ((base - 0x41) << 2);
  uint16_t t0 = rd16(0x81CCD9u + gi), b0 = rd16(0x81CCDBu + gi);
  uint8_t orig[128], px[128];
  lang_tile_px(t0, orig);
  lang_tile_px(b0, orig + 64);
  // The font's outline is its top-left pixel; its ink, the letter's other colour.
  uint8_t outline = 3, ink = 1;
  for(int i = 0; i < 128; i++)
    if(orig[i]) {
      outline = orig[i];
      break;
    }
  for(int i = 0; i < 128; i++)
    if(orig[i] && orig[i] != outline) {
      ink = orig[i];
      break;
    }
  memset(px, 0, sizeof px);
  if(c == TG3_ORDINAL) {
    static const char* const kOrd[10] = {
      "........", ".333333.", ".311113.", ".313313.", ".313313.", ".313313.", ".311113.", ".333333.",
      ".311113.", ".333333.",
    };
    for(int y = 0; y < 10; y++)
      for(int x = 0; x < 8; x++)
        px[y * 8 + x] = kOrd[y][x] == '3' ? outline : kOrd[y][x] == '1' ? ink : 0;
  } else if(accent == TG3_CEDILLA) {
    memcpy(px, orig, sizeof px);
    if(lang_squash(px, 3, 8, 16, 1) == 3) {
      static const char* const kCed[2] = {"....11..", "...11..."};
      for(int y = 0; y < 2; y++)
        for(int x = 0; x < 8; x++)
          if(kCed[y][x] == '1') px[(14 + y) * 8 + x] = ink;
      lang_outline(px, 13, 16, ink, outline);
    }
  } else {
    memcpy(px, orig, sizeof px);
    if(lang_squash(px, 3, 0, 16, 0) == 3) {
      static const char* const kMarks[4][2] = {
        {"....11..", "...11..."},   // acute
        {"..11....", "...11..."},   // grave
        {"..1111..", ".11..11."},   // circumflex
        {"..11..1.", ".1..11.."},   // tilde
      };
      for(int y = 0; y < 2; y++)
        for(int x = 0; x < 8; x++)
          if(kMarks[accent - TG3_ACUTE][y][x] == '1') px[(y + 1) * 8 + x] = ink;
      lang_outline(px, 0, 3, ink, outline);
    }
  }
  *top = memcmp(px, orig, 64) ? lang_tile(code, 0, px) | 0x0100 : t0;
  *bottom = memcmp(px + 64, orig + 64, 64) || c == TG3_ORDINAL ? lang_tile(code, 1, px + 64) | 0x0100 : b0;
  (void) 0;
}

// The secret bonus text, typed from ROM: its translation (read by results_text_word while
// lang_active), keyed by the start address.
static uint8_t lang_rom[1024];
static uint32_t lang_rom_adr;
static int lang_rom_len, lang_active;

// ---- Building the list ----

// The chunk at $D419 + y (data bank): its length word into *len, its bytes (len & $FF, 0
// being 256) into buf. Returns how many.
static int results_chunk(const TgRegs* r, uint16_t y, uint16_t* len, uint8_t* buf) {
  *len = rd16(at(r, 0xD419, y));
  int n = (*len & 0xFF) ? (*len & 0xFF) : 256;
  for(int i = 0; i < n; i++) buf[i] = tg_bus_read8(at(r, 0xD419, (uint16_t) (y + 2 + i)));
  return n;
}

// $00:E8B5: copies chunk Y to $7F:2000 + X. X and Y are left after it, A with the length's
// high byte and the last byte copied; Z set, N clear (the count's DEC).
static void copy_chunk(TgRegs* r) {
  uint8_t buf[256];
  uint16_t len;
  int n = results_chunk(r, r->y, &len, buf);
  zs(r, 0x14, len);
  uint8_t pt[512];
  int m = tg_port_lang == 1 ? lang_text(at(r, 0xD419, (uint16_t) (r->y + 2)), buf, n, pt, (int) sizeof pt) : -1;
  if(m >= 0) {
    // Portuguese: the same chunk, its text translated.
    for(int i = 0; i < m; i++) tg_bus_write8(0x7F2000u + (uint16_t) (r->x + i), pt[i]);
    zb(r, 0x14, 0);
    r->x = (uint16_t) (r->x + m);
    r->y = (uint16_t) (r->y + 2 + n);
    r->a = (uint16_t) ((len & 0xFF00) | buf[n - 1]);
    r->n = false;
    r->z = true;
    return;
  }
  for(int i = 0; i < n; i++) tg_bus_write8(0x7F2000u + (uint16_t) (r->x + i), buf[i]);
  zb(r, 0x14, 0);
  r->x = (uint16_t) (r->x + n);
  r->y = (uint16_t) (r->y + 2 + n);
  r->a = (uint16_t) ((len & 0xFF00) | buf[n - 1]);
  r->n = false;
  r->z = true;
}

void Tg3ResultsChunk(TgRegs* r) {
  copy_chunk(r);
}

// The player's name: the bytes at $037E + y (data bank) up to its zero, into buf. Returns
// how many.
static int results_name(const TgRegs* r, uint16_t y, uint8_t* buf) {
  int n = 0;
  for(;;) {
    uint8_t c = tg_bus_read8(at(r, 0x037E, (uint16_t) (y + n)));
    if(c == 0) return n;
    buf[n++] = c;
    if(n == 0x10000) return -1;
  }
}

// $00:E8CE: the name of player z:$94 and a new line, to $7F:2000 + X. Y is left at the
// name's zero, A = $1400, N/Z from X.
void Tg3ResultsName(TgRegs* r) {
  static uint8_t buf[0x10000];
  uint16_t y = z(r, 0x94);
  int n = results_name(r, y, buf);
  if(n < 0) {
    tg_port_decline();
    return;
  }
  uint16_t x = r->x;
  const char* pt = NULL;
  if(tg_port_lang == 1 && n < 64) {
    char en[64];
    memcpy(en, buf, (size_t) n);
    en[n] = 0;
    pt = tg3_lang_name(en);
  }
  if(pt) {
    // Portuguese: the default name translated (y, the name's end, as the original leaves it).
    uint8_t out[64];
    int m = lang_encode(pt, out, (int) sizeof out);
    for(int i = 0; i < m; i++) tg_bus_write8((0x7F2000u + (uint16_t) (x + i)) & 0xFFFFFF, out[i]);
    x = (uint16_t) (x + m);
  } else {
    for(int i = 0; i < n; i++) tg_bus_write8((0x7F2000u + (uint16_t) (x + i)) & 0xFFFFFF, buf[i]);
    x = (uint16_t) (x + n);
  }
  wr16(0x7F2000u + x, 0x0100);
  wr16(0x7F2002u + x, 0x1400);
  r->x = (uint16_t) (x + 4);
  r->y = (uint16_t) (y + n);
  r->a = 0x1400;
  flags_nz16(r, r->x);
}

// $00:E8F4: the place (or DID NOT FINISH) of player z:$94.
void Tg3ResultsPlace(TgRegs* r) {
  uint16_t a = rd16(at(r, 0x03A8, z(r, 0x94)));
  if(a & 0x8000) {
    r->y = 0x00A8;
    copy_chunk(r);
    return;
  }
  r->c = false;  // ASL
  r->y = rd16(at(r, 0xD3C9, (uint16_t) (a << 1)));
  copy_chunk(r);
  r->y = 0x00BE;
  copy_chunk(r);
}

// $00:E911: the prize of player z:$94.
void Tg3ResultsPrize(TgRegs* r) {
  uint16_t a = rd16(at(r, 0x03A8, z(r, 0x94)));
  if(a & 0x8000) a = 0x13;
  r->c = false;  // ASL
  r->y = rd16(at(r, 0xD3F1, (uint16_t) (a << 1)));
  copy_chunk(r);
}

// ---- Typing it out: $00:EBF7 ----

// The text word at y (data bank): a character in the low byte, or a control (low byte 0,
// code in the high byte) and its argument after it.
static uint16_t results_text_word(const TgRegs* r, uint16_t y) {
  if(lang_active) {
    int i = (uint16_t) (y - (uint16_t) lang_rom_adr);
    return (uint16_t) ((i < lang_rom_len ? lang_rom[i] : 0) | (i + 1 < lang_rom_len ? lang_rom[i + 1] : 0) << 8);
  }
  return rd16(at(r, 0x0000, y));
}

// One sprite pair at the next slot of the buffer at $81:0900 + z:$74: top and bottom tiles
// at the pen (z:$CA, 8 lines apart). z:$74 moves on 8 bytes. Leaves X = the old z:$74.
static uint16_t results_sprites(TgRegs* r, uint16_t top, uint16_t bottom) {
  uint16_t x = z(r, 0x74);
  wr16(0x810902u + x, top);
  wr16(0x810906u + x, bottom);
  uint16_t pen = z(r, 0xCA);
  wr16(0x810900u + x, pen);
  r->c = false;
  wr16(0x810904u + x, adc16(r, pen, 0x0800));
  wr16(0x810B01u + x, 0);
  wr16(0x810B05u + x, 0);
  r->c = false;
  zs(r, 0x74, adc16(r, x, 8));
  return x;
}

// $00:ECDA: character c with the palette in z:$16, then the pen moves on 8 px. *x is the
// CPU's X (changed when sprites are written).
static void results_char(TgRegs* r, uint8_t c, uint16_t* x) {
  uint16_t g;
  if(c >= 0x30 && c < 0x3A) {
    r->c = false;
    g = sbc16(r, c, 0x15);  // the carry is clear: c - $16
  } else if(c >= 0x41 && c < 0x5B) {
    r->c = false;
    g = sbc16(r, c, 0x40);  // c - 'A'
  } else if(c == 0x20) {
    goto advance;
  } else if(tg_port_lang == 1 && c >= SPECIAL && c < SPECIAL + NSPECIAL) {
    // Portuguese: an accented capital or "º" (lang_glyph), drawn like any character.
    uint16_t top, bottom, pal = z(r, 0x16);
    lang_glyph(c, &top, &bottom);
    zs(r, 0x14, (uint16_t) ((kSpecial[c - SPECIAL].c == TG3_ORDINAL ? 'O' : kSpecial[c - SPECIAL].c) - 0x41) << 2);
    *x = results_sprites(r, top | pal, bottom | pal);
    goto advance;
  } else {
    // $00:ED04: the signs at $80:EDE7 are glyphs $24-$32; anything else is $33.
    g = 0x24;
    while(tg_bus_read8(0x80EDC3u + g) != c && ++g != 0x33) {}
  }
  {
    r->c = (g & 0x4000) != 0;  // ASL, ASL
    uint16_t gi = (uint16_t) (g << 2);
    zs(r, 0x14, gi);
    uint16_t pal = z(r, 0x16);
    *x = results_sprites(r, rd16(0x81CCD9u + gi) | pal, rd16(0x81CCDBu + gi) | pal);
  }
advance:
  r->c = false;
  zs(r, 0xCA, adc16(r, z(r, 0xCA), 8));
}

void Tg3ResultsType(TgRegs* r) {
  uint8_t db = r->db;
  r->db = (uint8_t) r->a;
  uint16_t y = r->y, x, a;
  lang_active = 0;
  if(tg_port_lang == 1 && r->db != 0x7F) {
    // Portuguese: text typed straight from ROM (the secret bonuses), up to its 00 00.
    uint32_t adr = at(r, 0x0000, y);
    if(adr != lang_rom_adr || lang_rom_len <= 0) {
      uint8_t src[512];
      int n = 0;
      while(n < (int) sizeof src - 1) {
        src[n] = tg_bus_read8((adr + (uint32_t) n) & 0xFFFFFF);
        if(src[n] == 0 && n + 1 < (int) sizeof src) {
          uint8_t code = tg_bus_read8((adr + (uint32_t) n + 1) & 0xFFFFFF);
          int len = code == 1 || code == 2 || code == 4 ? 4 : 2;
          for(int k = 1; k < len && n + k < (int) sizeof src; k++) src[n + k] = tg_bus_read8((adr + (uint32_t) (n + k)) & 0xFFFFFF);
          n += len;
          if(code == 0) break;
          continue;
        }
        n++;
      }
      lang_rom_adr = adr;
      lang_rom_len = lang_text(adr, src, n, lang_rom, (int) sizeof lang_rom);
    }
    lang_active = lang_rom_len > 0;
  }
  zs(r, 0xC8, r->x);
  zs(r, 0xCA, r->x);
  r->c = false;
  zs(r, 0xC6, adc16(r, z(r, 0xC6), z(r, 0xE5)));
  zs(r, 0xD3, 0);
  // The queue moves on one word; the new last word is empty, or the number of the
  // character revealed this frame.
  x = z(r, 0x5E);
  for(int i = 0; i < 0x1B; i++, x += 2) list_set16(0x0000, x, list16(0x0002, x));
  list_set16(0x0000, x, 0xFFFF);
  a = z(r, 0xC6);
  for(;;) {
    r->c = true;
    a = sbc16(r, a, 0x0100);
    if(!r->c) break;
    zs(r, 0xC6, a);
    list_set16(0x0000, x, z(r, 0xCC));
    zs(r, 0xCC, (uint16_t) (z(r, 0xCC) + 1));
  }
  zs(r, 0xDF, 0);
  // z:$CF: the first queue entry in use (0 if none).
  x = z(r, 0x5E);
  for(int i = 0x1C;; x += 2) {
    if(list16(0x0000, x) != 0xFFFF) break;
    if(--i == 0) {
      x = 0;
      break;
    }
  }
  zs(r, 0xCF, x);
  r->c = z(r, 0xDF) >= z(r, 0xCC);
  if(z(r, 0xDF) == z(r, 0xCC)) goto finish;

  for(;;) {
    // $00:EC5D
    uint16_t w = results_text_word(r, y);
    if(!(w & 0xFF)) {
      uint8_t code = (uint8_t) (w >> 8);
      y++;
      x = (uint16_t) (code << 1);
      r->c = false;  // XBA, ASL
      switch(code) {
      case 0:  // end
        y = (uint16_t) (y - 2);
        zs(r, 0xC6, 0);
        goto step;
      case 1:  // new line
        r->c = false;
        a = adc16(r, results_text_word(r, (uint16_t) (y + 1)), z(r, 0xC8));
        zs(r, 0xCA, a);
        zs(r, 0xC8, a);
        y = (uint16_t) (y + 3);
        continue;
      case 2: {  // pause
        uint16_t cc = z(r, 0xCC);
        a = (uint16_t) (z(r, 0xDF) + 1);
        r->c = a >= cc;
        if(a != cc) {
          a++;
          r->c = a >= cc;
          if(a != cc) {
            y = (uint16_t) (y + 3);
            continue;
          }
          zs(r, 0xCC, (uint16_t) (cc - 1));
        }
        if(z(r, 0xD1) == 0) zs(r, 0xD1, results_text_word(r, (uint16_t) (y + 1)));
        zs(r, 0xD1, (uint16_t) (z(r, 0xD1) - 1));
        if(z(r, 0xD1) == 0) {
          zs(r, 0xCC, (uint16_t) (z(r, 0xCC) + 1));
          y = (uint16_t) (y + 3);
          continue;
        }
        x = z(r, 0x5E);
        list_set16(0x0036, x, 0xFFFF);
        goto finish;
      }
      case 3:  // no cursor
        zs(r, 0xE1, z(r, 0xE1) | 0x8000);
        y++;
        continue;
      case 4:  // pictures on
        zs(r, 0xD3, results_text_word(r, (uint16_t) (y + 1)));
        y = (uint16_t) (y + 3);
        continue;
      case 5:  // pictures off
        zs(r, 0xD3, 0);
        y++;
        continue;
      default:  // not in the game's text (the jump table has 6 entries)
        goto finish;
      }
    }
    if(z(r, 0xD3) != 0) {
      // $00:EC71: a picture for two characters, unless the next is newly revealed.
      x = z(r, 0xCF);
      a = (uint16_t) (z(r, 0xDF) + 1);
      r->c = a >= list16(0x0000, x);
      if(!r->c) {
        x = z(r, 0xD3);
        uint16_t tile = rd16(0x81D2E3u + x);
        x = (uint16_t) (x + 2);
        zs(r, 0xD3, x);
        x = z(r, 0x74);
        wr16(0x810902u + x, tile);
        uint16_t pen = z(r, 0xCA);
        wr16(0x810900u + x, pen);
        r->c = false;
        zs(r, 0xCA, adc16(r, pen, 0x10));
        wr16(0x810B01u + x, 0x0100);
        x = (uint16_t) (x + 4);
        zs(r, 0x74, x);
        zs(r, 0xDF, (uint16_t) (z(r, 0xDF) + 2));
        y = (uint16_t) (y + 2);
        continue;
      }
    }
    // $00:ECAE: the palette; a character newly revealed gets one from its queue place.
    zs(r, 0x16, 0x3200);
    x = z(r, 0xCF);
    if(z(r, 0xDF) == list16(0x0000, x)) {
      r->c = true;
      a = sbc16(r, x, z(r, 0x5E));
      a = (uint16_t) ((a >> 2) << 8 & 0x0E00);
      r->c = false;
      zs(r, 0x16, adc16(r, a, 0x3200));
      for(uint32_t i = 0; i < 0x10000; i++) {
        x = (uint16_t) (x + 2);
        if(list16(0x0000, x) != 0xFFFF) break;
      }
      zs(r, 0xCF, x);
    }
    results_char(r, (uint8_t) w, &x);
  step:
    // $00:ED5F
    y++;
    zs(r, 0xDF, (uint16_t) (z(r, 0xDF) + 1));
    r->c = z(r, 0xDF) >= z(r, 0xCC);
    if(z(r, 0xDF) == z(r, 0xCC)) break;
  }

finish:
  // $00:ED6B: the cursor.
  a = z(r, 0xE1);
  if(!(a & 0x8000)) {
    x = z(r, 0x5E);
    uint16_t q = list16(0x001A, x);
    r->c = q == 0xFFFF;
    if(q != 0xFFFF) zs(r, 0xE1, 0x003B);
    a = z(r, 0xE1);
    r->c = a >= 0x1E;
    if(r->c) {
      a = sbc16(r, a, 0x20);
      if(a & 0x8000) a = 0;
      r->c = a & 1;  // LSR
      a = (uint16_t) (((a >> 1) & 0x0E) << 8);
      r->c = false;
      uint16_t pal = adc16(r, a, 0x3200);
      zs(r, 0x16, pal);
      r->c = false;
      uint16_t top = adc16(r, pal, rd16(0x81CDA1));
      r->c = false;
      uint16_t bottom = adc16(r, rd16(0x81CDA3), pal);
      x = results_sprites(r, top, bottom);
    }
    a = (uint16_t) (z(r, 0xE1) - 1);
    if(a & 0x8000) a = 0x003B;
    zs(r, 0xE1, a);
  }
  r->db = db;
  r->a = a;
  r->x = x;
  r->y = y;
  r->n = (db & 0x80) != 0;  // PLB
  r->z = db == 0;
}
