// Top Gear 3000: the teletype background text (bank $00): the intro story, the shop's item
// descriptions and the NEW DEVELOPMENT news.
//
// $00:B556 starts a script: X its address, A its bank, Y the tilemap offset of the window
// (into the buffer at $7F:0000). It resets the state: $CC/$CE the script pointer, $C8 the
// window, $CA the cursor (offset in the window), $C6/$E5 the speed accumulator and step
// ($0100: one character a frame), $CF..$DD the fade trail, $E1 the blink timer, $E3 the
// wait counter, $F6 the line count, $F8 the scene flag, $F9 the width to clear ($19).
// $00:B58D only points it at another script (the shop, when the item changes).
//
// $00:B59D runs each frame. Each $0100 of the accumulator is one step: the eight trail
// slots ($CF oldest .. $DD newest, $FFFF empty) move down one, each tile they hold moving
// on by $4C (the next of the font's four fading copies; one slot by $031C, back to the
// brightest), and the newest character's tile ($DF) replaces its cursor block. Then the
// next script byte: a character puts the cursor block ($284C) at the cursor and moves it
// on; control bytes ($B6BC): 80 new line, 81 home, 82 lo hi jump, 83 stop with a blinking
// cursor, 84 nn 00 wait nn steps with a blinking cursor, 85 clear the window (a row a step,
// bottom up) and go home, 86 set $F8 bit 0 (the intro's scene change).
//
// Every script byte is read through script_byte() and every character's tile comes from
// char_tile(): the two places to change for other text.

#include "../port/port.h"

static uint16_t z(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void zs(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

// The tilemap buffer at $7F:0000.
static uint16_t buf_get(uint16_t x) {
  return (uint16_t) (tg_bus_read8(0x7F0000u + x) | tg_bus_read8(0x7F0000u + x + 1) << 8);
}
static void buf_set(uint16_t x, uint16_t v) { tg_bus_write16(0x7F0000u + x, v); }

// The fade trail: slot i (0 oldest .. 7 newest) at $CF + 2i.
#define SLOT(i) ((uint8_t) (0xCF + 2 * (i)))

// LDA [$CC],Y: the script byte at offset from the pointer ($CE:$CC).
static int lang_read(uint32_t adr, uint8_t* b);

static uint8_t script_byte(TgRegs* r, int offset) {
  uint32_t adr = ((uint32_t) (z(r, 0xCE) & 0xFF) << 16 | z(r, 0xCC)) + (uint32_t) offset;
  uint8_t b;
  if(lang_read(adr, &b)) return b;
  return tg_bus_read8(adr & 0xFFFFFF);
}
static uint16_t script_word(TgRegs* r, int offset) {
  return (uint16_t) (script_byte(r, offset) | script_byte(r, offset + 1) << 8);
}

// $00:B661..B687: the font's tile code for a character other than space: a-z 1-26, A-Z
// 27-52, 0-9 53-62, the punctuation at $80:B7D9 (& # [ . + = { } ? ! - ~ ]) 63-75.
static uint16_t char_tile(uint8_t c) {
  for(uint16_t x = 0x3F; x != 0x4C; x++)
    if(tg_read8(0x80B79Au + x) == c) return x;
  if(c >= 0x61) return (uint8_t) (c - 0x60);  // SBC #$60, carry set
  if(c >= 0x41) return (uint8_t) (c - 0x26);  // SBC #$25, carry clear
  return (uint8_t) (c - 0xFB);                // SBC #$FA, carry clear (digits)
}

// ---- Portuguese ---------------------------------------------------------------------------
// With tg_port_lang on, $00:B556/B58D build a translated copy of the script: each text run
// (between control bytes) whose first character's address has a tg3_lang_text entry is
// replaced by the Portuguese, control bytes are kept (80 new line, 84 nn 00 wait, 85 clear,
// 86 the intro's scene flag, 83 stop). $CC/$CE then walk the copy as if it were at the
// script's address (script_byte reads the copy; nothing else reads $CC). A script with a jump
// (82, in none of the game's) is left in English.
// Accented letters are byte codes 1-31 (below space; not in the game's scripts), each with
// its own glyph in four copies, one for each of the font's fade levels (made from that copy
// of the plain letter, tg3_lang_accent). The fade trail moves a glyph's tile from copy to copy
// (fade() below) instead of adding $4C, so the copies can sit in any free tiles: on the intro
// (font at VRAM word $5000) tiles $157-$1FF, on the shop and NEW DEVELOPMENT screens (font at
// $0000) tiles $2A4-$2FB, blank and unreferenced by their tilemaps all through those screens.

enum { LANG_MAX = 2048, LANG_GLYPHS = 22 };

static struct {
  int active;
  uint32_t start;       // the script's address ($CE:$CC at the start)
  int len;
  uint8_t buf[LANG_MAX];
  int intro;            // the intro's screen (else the shop's)
} tt;

static struct { uint8_t c, accent; } lang_glyph[LANG_GLYPHS];
static int lang_glyphs;

static uint16_t lang_chr(void) { return tt.intro ? 0x5000 : 0x0000; }
static uint16_t lang_tile0(void) { return tt.intro ? 0x157 : 0x2A4; }

static uint8_t lang_code(uint8_t c, uint8_t accent) {
  for(int i = 0; i < lang_glyphs; i++)
    if(lang_glyph[i].c == c && lang_glyph[i].accent == accent) return (uint8_t) (i + 1);
  if(lang_glyphs == LANG_GLYPHS) return c;
  lang_glyph[lang_glyphs].c = c, lang_glyph[lang_glyphs].accent = accent;
  return (uint8_t) ++lang_glyphs;
}

static uint8_t rom8(uint32_t a) { return tg_bus_read8(a & 0xFFFFFF); }

static void lang_build(TgRegs* r) {
  tt.active = 0;
  if(tg_port_lang != 1) return;
  uint32_t start = (uint32_t) (z(r, 0xCE) & 0xFF) << 16 | z(r, 0xCC);
  int i = 0, m = 0, any = 0;
  for(;;) {
    if(i > 0x1000 || m > LANG_MAX - 4) return;
    uint8_t b = rom8(start + (uint32_t) i);
    if(b < 0x80) {
      int j = i;
      while(j < 0x1000 && rom8(start + (uint32_t) j) < 0x80) j++;
      const char* pt = tg3_lang_text(start + (uint32_t) i);
      if(pt) {
        any = 1;
        while(*pt && m < LANG_MAX - 4) {
          uint8_t c, a;
          pt = tg3_lang_next(pt, &c, &a);
          tt.buf[m++] = a == TG3_PLAIN ? c : lang_code(c, a);
        }
      } else {
        while(i < j && m < LANG_MAX - 4) tt.buf[m++] = rom8(start + (uint32_t) i++);
      }
      i = j;
      continue;
    }
    if(b == 0x82) return;
    int n = b == 0x84 ? 3 : 1;
    for(int k = 0; k < n; k++) tt.buf[m++] = rom8(start + (uint32_t) i++);
    if(b == 0x83) break;
  }
  if(!any) return;
  tt.start = start;
  tt.len = m;
  tt.active = 1;
}

// The glyph for code (1..lang_glyphs), its four copies written: returns copy 0's tile.
static uint16_t lang_glyph_tile(uint8_t code) {
  uint8_t c = lang_glyph[code - 1].c, accent = lang_glyph[code - 1].accent;
  uint16_t plain = char_tile(c), t0 = (uint16_t) (lang_tile0() + (code - 1) * 4);
  for(int k = 0; k < 4; k++) {
    uint16_t w[16];
    uint8_t px[64];
    tg_port_vram_read((uint16_t) (lang_chr() + (plain + k * 0x4C) * 16), w, 16);
    tg3_lang_tile_to_px(w, 4, px, false, false);
    // The ink: the letter's commonest colour.
    int count[16] = {0};
    for(int i = 0; i < 64; i++) count[px[i]]++;
    uint8_t ink = 1;
    for(int i = 1; i < 16; i++)
      if(count[i] > count[ink]) ink = (uint8_t) i;
    tg3_lang_accent(px, 8, 8, accent, ink, 0);
    tg3_lang_px_to_tile(px, 4, w);
    tg3_lang_put_tile((uint16_t) (lang_chr() + (t0 + k) * 16), w, 16);
  }
  return t0;
}

// Copy k of glyph j is tile lang_tile0() + 4j + k: the trail's +$4C moves it to the next
// copy, its +$31C (the fourth copy back to the first, a palette on) to copy 0.
static bool lang_fade(uint16_t w, uint16_t add, uint16_t* out) {
  if(tg_port_lang != 1 || !tt.active) return false;
  uint16_t t = w & 0x3FF, t0 = lang_tile0();
  if(t < t0 || t >= t0 + lang_glyphs * 4) return false;
  int k = (t - t0) & 3;
  if(add == 0x004C && k < 3) *out = (uint16_t) (w + 1);
  else if(add == 0x031C && k == 3) *out = (uint16_t) (((w & 0xFC00) + 0x0400) | (t - 3));
  else return false;
  return true;
}

// The translated script's byte at adr, while one is active.
static int lang_read(uint32_t adr, uint8_t* b) {
  if(!tt.active || tg_port_lang != 1) return 0;
  uint32_t pos = (adr - tt.start) & 0xFFFFFF;
  if(pos >= (uint32_t) tt.len) return 0;
  *b = tt.buf[pos];
  return 1;
}

// $00:B7BB: empties the trail slots $CF..$DB that hold $DD.
static void drop_newest(TgRegs* r) {
  uint16_t a = z(r, 0xDD);
  for(uint16_t x = 0x0E; x != 0; x -= 2)
    if(z(r, (uint8_t) (0xCD + x)) == a) zs(r, (uint8_t) (0xCD + x), 0xFFFF);
  r->a = a;
  r->x = 0;
  r->y = 0xFFFF;
}

// The trail slot's tile moves on by add (B5B6.., B5CE.., B5EA.., B601..).
static void fade(TgRegs* r, uint16_t x, uint16_t add) {
  r->x = x;
  if(x == 0xFFFF) return;
  uint16_t w;
  if(lang_fade(buf_get(x), add, &w)) {
    r->a = w;
    buf_set(x, w);
    return;
  }
  r->a = (uint16_t) (buf_get(x) + add);
  buf_set(x, r->a);
}

// $00:B5AD..B628: one step of the fade trail.
static void trail_step(TgRegs* r) {
  fade(r, z(r, SLOT(0)), 0x004C);
  for(int i = 1; i < 7; i++) {
    uint16_t x = z(r, SLOT(i));
    zs(r, SLOT(i - 1), x);
    fade(r, x, i == 3 ? 0x031C : 0x004C);
  }
  uint16_t x = z(r, SLOT(7));
  zs(r, SLOT(6), x);
  r->x = x;
  r->y = 0x000E;
  if(x != 0xFFFF) {
    r->a = z(r, 0xDF);
    buf_set(x, r->a);
    if(r->a == 0) {
      r->a = 0xFFFF;
      zs(r, SLOT(6), 0xFFFF);
    }
  }
}

// $00:B6A1: a character went out: the pointer and the cursor move on.
static void char_done(TgRegs* r) {
  uint16_t cc = (uint16_t) (z(r, 0xCC) + 1);
  zs(r, 0xCC, cc);
  if(cc == 0) zs(r, 0xCE, (uint16_t) (z(r, 0xCE) + 1));  // INC $CE, 16-bit
  zs(r, 0xCA, (uint16_t) (z(r, 0xCA) + 2));
  drop_newest(r);
  r->a = 0x0009;
  zs(r, 0xE1, 0x0009);
}

// $00:B645..B69F: character c at the cursor: the cursor block now, its tile ($DF) at the
// next step (a space: the blank $084C, then 0).
static void put_char(TgRegs* r, uint8_t c) {
  uint16_t pos = (uint16_t) (z(r, 0xC8) + z(r, 0xCA));
  r->x = pos;
  if(c == 0x20) {
    zs(r, 0xDF, 0);
    r->a = 0x084C;
  } else {
    uint16_t tile = tg_port_lang == 1 && tt.active && c >= 1 && c <= lang_glyphs ? lang_glyph_tile(c) : char_tile(c);
    r->y = tile;
    zs(r, 0xDF, (uint16_t) (tile | 0x2800));
    r->a = 0x284C;
  }
  buf_set(pos, r->a);
  zs(r, 0xDD, pos);
  char_done(r);
}

// $00:B6F2 / $00:B73F: the cursor blinks while the script waits: every 16 steps the block
// goes ($DF 0), 8 steps later it comes back.
static void blink(TgRegs* r) {
  uint16_t e1 = (uint16_t) (z(r, 0xE1) - 1);
  zs(r, 0xE1, e1);
  if(e1 == 0) {
    zs(r, 0xDF, 0);
    zs(r, 0xDD, (uint16_t) (z(r, 0xC8) + z(r, 0xCA)));
    zs(r, 0xE1, 0x0010);
    drop_newest(r);
  } else if(e1 == 0x0008) {
    uint16_t pos = (uint16_t) (z(r, 0xC8) + z(r, 0xCA));
    r->x = pos;
    zs(r, 0xDF, 0x284C);
    zs(r, 0xDD, pos);
    drop_newest(r);
  } else {
    r->a = 0xFFFF;
    zs(r, 0xDD, 0xFFFF);
  }
}

// $00:B63A: the pointer moves on by n bytes.
static void advance(TgRegs* r, uint16_t n) {
  uint32_t sum = (uint32_t) n + z(r, 0xCC);
  r->a = (uint16_t) sum;
  zs(r, 0xCC, r->a);
  if(sum > 0xFFFF) zs(r, 0xCE, (uint16_t) (z(r, 0xCE) + 1));  // INC $CE, 16-bit
}

// $00:B556: starts the script at A:X, window Y.
void Tg3TeletypeStart(TgRegs* r) {
  // Enhancement: a script other than the intro's story ($81:D750) opens the shop (or the
  // news before it), between a championship's races: the frontend keeps a checkpoint.
  if(!((r->a & 0xFF) == 0x81 && r->x == 0xD750)) tg_port_checkpoint_new = true;
  zs(r, 0xCC, r->x);
  g_ram[(uint16_t) (r->d + 0xCE)] = (uint8_t) r->a;
  zs(r, 0xC8, r->y);
  zs(r, 0xCA, 0);
  for(int i = 0; i < 8; i++) zs(r, SLOT(i), 0xFFFF);
  zs(r, 0xC6, 0);
  zs(r, 0xE3, 0);
  zs(r, 0xE5, 0x0100);
  zs(r, 0xE1, 0x0009);
  zs(r, 0xF6, 0);
  zs(r, 0xF8, 0);
  zs(r, 0xF9, 0x0019);
  if(tg_port_lang == 1) {
    tt.intro = (r->a & 0x7F) == 0x01 && r->x == 0xD750;
    lang_build(r);
  }
  r->a = 0x0019;
  r->n = false;
  r->z = false;
}

// $00:B58D: points it at the script at A:X.
void Tg3TeletypePoint(TgRegs* r) {
  zs(r, 0xCC, r->x);
  g_ram[(uint16_t) (r->d + 0xCE)] = (uint8_t) r->a;
  zs(r, 0xE3, 0);
  zs(r, 0xE1, 0x0009);
  if(tg_port_lang == 1) {
    tt.intro = 0;
    lang_build(r);
  }
  r->a = 0x0009;
  r->n = false;
  r->z = false;
}

// $00:B59D: one frame of the teletype.
void Tg3TeletypeStep(TgRegs* r) {
  zs(r, 0xC6, (uint16_t) (z(r, 0xC6) + z(r, 0xE5)));
  for(;;) {
    // $00:B5A4: a step for each $0100 of the accumulator.
    uint16_t c6 = z(r, 0xC6);
    uint16_t left = (uint16_t) (c6 - 0x0100);
    if(c6 < 0x0100) {
      r->a = left;
      r->c = false;
      r->n = (left & 0x8000) != 0;
      r->z = left == 0;
      r->v = ((c6 ^ 0x0100) & (c6 ^ left) & 0x8000) != 0;
      return;
    }
    zs(r, 0xC6, left);
    trail_step(r);
    // $00:B62A: script bytes until one ends the step.
    for(bool stepping = true; stepping;) {
      uint8_t b = script_byte(r, 0);
      r->a = (uint16_t) ((r->a & 0xFF00) | b);
      if(b < 0x80) {
        put_char(r, b);
        break;
      }
      r->a = r->x = (uint16_t) ((b << 1) & 0xFF);
      switch(b) {
      case 0x80:  // $00:B6CA: new line
        zs(r, 0xCA, (uint16_t) ((z(r, 0xCA) & 0xFFC0) + 0x40));
        zs(r, 0xF6, (uint16_t) (z(r, 0xF6) + 1));
        advance(r, 1);
        break;
      case 0x81:  // $00:B6DD: home
        zs(r, 0xCA, 0);
        advance(r, 1);
        break;
      case 0x82:  // $00:B6E5: jump (within the bank)
        r->y = 1;
        zs(r, 0xCC, script_word(r, 1));
        advance(r, 0);
        break;
      case 0x83:  // $00:B6F2: stop, the cursor blinking
        blink(r);
        stepping = false;
        break;
      case 0x84:  // $00:B72A: wait nn steps, the cursor blinking
        if(z(r, 0xE3) == 0) {
          r->y = 1;
          zs(r, 0xE3, script_word(r, 1));
        }
        zs(r, 0xE3, (uint16_t) (z(r, 0xE3) - 1));
        if(z(r, 0xE3) == 0) {
          advance(r, 3);
        } else {
          blink(r);
          stepping = false;
        }
        break;
      case 0x85: {  // $00:B777: clear the window's row, bottom up, then home
        for(int i = 0; i < 8; i++) zs(r, SLOT(i), 0xFFFF);
        uint16_t x = (uint16_t) ((z(r, 0xCA) & 0xFFC0) + z(r, 0xC8));
        uint16_t y = z(r, 0xF9);
        do {
          buf_set(x, 0);
          x += 2;
          y--;
        } while(y != 0);
        r->x = x;
        r->y = 0;
        uint16_t ca = z(r, 0xCA) & 0xFFC0;
        zs(r, 0xCA, ca);
        if(ca == 0) {
          advance(r, 1);
        } else {
          r->a = (uint16_t) (ca - 0x40);
          zs(r, 0xCA, r->a);
          zs(r, 0xF6, (uint16_t) (z(r, 0xF6) - 1));
          stepping = false;
        }
        break;
      }
      case 0x86:  // $00:B7CE: the scene flag
        zs(r, 0xF8, (uint16_t) (z(r, 0xF8) | 1));
        advance(r, 1);
        break;
      default:
        // Beyond the jump table: never in the game's scripts.
        stepping = false;
        break;
      }
    }
  }
}
