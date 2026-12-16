// Race HUD messages (bank $00): lap, position, low fuel and pit messages that blink in
// each player's view.

#include "port.h"
#include "variables.h"

#include <string.h>

// Per-player state, 18 bytes from RaceP1Messages / RaceP2Messages.
enum {
  kPending = 0x00,    // message queued by other code (added to pending_base)
  kLastPos = 0x02,    // position last announced
  kFuelWarned = 0x04, // $FFFF once the low fuel message has been shown
  kLastLap = 0x06,    // lap last announced
  kDelay = 0x08,      // frames before the message appears (counted down elsewhere)
  kCleared = 0x0A,    // set to the player's clear value when a message goes
  kId = 0x0C,         // message showing, or $FFFF
  kBlink = 0x0E,      // blink counter; bit 15 = message hidden
  kFlags = 0x10,      // from the $06:DB80 table: bit 15 blink, bit 14 stay, low bits times
};

typedef struct MessagePlayer {
  uint16_t vars;
  uint16_t fuel_low_id, fuel_empty_id;
  uint16_t lap_base, pos_base, pit_id, pending_base;
  uint16_t clear_value;
  uint16_t lap, position, shown_position, fuel, track_pos, pit_flags;
  uint16_t dp_flag;  // direct page word whose bit 15 skips the fuel and pit checks
} MessagePlayer;

static const MessagePlayer kPlayers[2] = {
  { RaceP1Messages, 0x1D, 0x1E, 0x14, 0x00, 0x7E, 0x1E, 0x0620,
    RaceP1Lap, RaceP1Position, RaceP1PositionShown, RaceP1Fuel, RaceP1TrackPos, RaceP1PitFlags, 0x40 },
  { RaceP2Messages, 0x5C, 0x5D, 0x53, 0x3F, 0x80, 0x5D, 0x0720,
    RaceP2Lap, RaceP2Position, RaceP2PositionShown, RaceP2Fuel, RaceP2TrackPos, RaceP2PitFlags, 0x53 },
};

// Message layouts: $06:DF16 points to a list of [VRAM address, word count, words...]
// ending with a zero address.
bool tg_race_message_draw(uint16_t id, bool clear);
uint16_t tg_race_message_list(uint16_t id);

static void draw_message(uint16_t id, bool clear) {
  if(tg_race_message_draw(id, clear)) return;
  uint16_t y = rom16(0x06DF16 + (uint16_t) (id * 2));
  for(;;) {
    uint16_t adr = tg_read16(0x060000 | y);
    if(adr == 0) return;
    tg_bus_write16(0x2116, adr);
    uint16_t count = tg_read16(0x060000 | (uint16_t) (y + 2));
    y += 4;
    do {
      tg_bus_write16(0x2118, clear ? 0 : tg_read16(0x060000 | y));
      y += 2;
    } while(--count);
  }
}

static uint16_t var(const MessagePlayer* p, int off) { return ram16((uint16_t) (p->vars + off)); }
static void set_var(const MessagePlayer* p, int off, uint16_t v) { ram16_set((uint16_t) (p->vars + off), v); }

static void start_message(const MessagePlayer* p, uint16_t id) {
  uint16_t x = (uint16_t) (id * 2);
  set_var(p, kBlink, 0);
  set_var(p, kFlags, rom16(0x06DB80 + x));
  set_var(p, kDelay, tg_race_message_list(id));
  (void) x;
}

// Subtracts $800 from a track position, wrapping by the word at $0200 (never needed in
// the recordings).
static uint16_t back_800(uint16_t a) {
  if(a < 0x800) return (uint16_t) (a - 0x800 + ram16(0x0200));
  return (uint16_t) (a - 0x800);
}

static void update_player(TgRegs* r, const MessagePlayer* p) {
  uint16_t id = var(p, kId);
  bool fuel_message = id == p->fuel_low_id || id == p->fuel_empty_id;
  uint16_t lap = ram16(p->lap);
  bool keep_going = fuel_message && !(lap & 0x8000) && lap >= ram16(RaceLaps);
  if(!keep_going && var(p, kFlags) != 0) {
    // A message is up: wait out the delay, then blink it. Smooth motion (an enhancement)
    // runs three race updates to the original's one, so the blinking steps on every third.
    static unsigned ticks[2];
    if(tg_port_race_frames == 1 && ++ticks[p == &kPlayers[0] ? 0 : 1] % 3 != 0) return;
    if(var(p, kDelay) != 0) return;
    uint16_t blink = var(p, kBlink);
    if(blink == 0) {
      set_var(p, kBlink, 6);
      draw_message(var(p, kId), false);
    } else if(blink & 0x8000) {
      uint16_t next = (uint16_t) (blink - 1);
      if(!(next & 0x8000)) {
        if(var(p, kFlags) & 0x8000) draw_message(var(p, kId), false);
        next = 6;
      }
      set_var(p, kBlink, next);
    } else if(--blink != 0) {
      set_var(p, kBlink, blink);
    } else {
      uint16_t flags = var(p, kFlags);
      bool hide;
      if(flags & 0x4000) {
        hide = flags & 0x8000;
      } else if((flags & 0x3FFF) == 0) {
        draw_message(var(p, kId), true);
        set_var(p, kId, 0xFFFF);
        set_var(p, kFlags, 0);
        set_var(p, kPending, 0);
        set_var(p, kCleared, p->clear_value);
        return;
      } else {
        flags--;
        set_var(p, kFlags, flags);
        hide = flags & 0x8000;
      }
      if(hide) draw_message(var(p, kId), true);
      set_var(p, kBlink, 0x8007);
    }
    return;
  }

  if(!(id & 0x8000)) {
    draw_message(id, true);
    set_var(p, kDelay, 0);
    set_var(p, kCleared, p->clear_value);
    set_var(p, kId, 0xFFFF);
  }
  uint16_t diff = (uint16_t) (lap - var(p, kLastLap));
  if(diff != 0 && !(diff & 0x8000)) {
    set_var(p, kLastLap, lap);
    uint16_t left = (uint16_t) (ram16(RaceLaps) - lap - 1);
    if(left & 0x8000) {
      // Finished: announce the final position.
      uint16_t pos = ram16(p->shown_position);
      set_var(p, kLastPos, pos);
      uint16_t msg = (uint16_t) (pos + p->pos_base);
      set_var(p, kId, msg);
      set_var(p, kBlink, 0);
      set_var(p, kFlags, 0xC000);
      set_var(p, kDelay, tg_race_message_list(msg));
      return;
    }
    uint16_t msg = (uint16_t) (left + p->lap_base);
    set_var(p, kId, msg);
    start_message(p, msg);
    return;
  }
  uint16_t pos = ram16(p->position);
  if(pos != var(p, kLastPos)) {
    set_var(p, kLastPos, pos);
    uint16_t msg = (uint16_t) (pos + p->pos_base);
    set_var(p, kId, msg);
    start_message(p, msg);
    return;
  }
  if(!(var(p, kFuelWarned) & 0x8000)) {
    if(ram16(p->fuel) < 0x3000) {
      set_var(p, kFuelWarned, 0xFFFF);
      set_var(p, kId, p->fuel_low_id);
      start_message(p, p->fuel_low_id);
      return;
    }
  } else if(ram16((uint16_t) (r->d + p->dp_flag)) & 0x8000) {
    if(ram16(p->fuel) >= 0x3000) set_var(p, kFuelWarned, 0);  // never happens in the recordings
  } else if(ram16(p->fuel) == 0) {
    set_var(p, kId, p->fuel_empty_id);
    start_message(p, p->fuel_empty_id);
    return;
  } else {
    // Pit message once per pass through the $800 before RacePitEntry - $800.
    uint16_t tp = ram16(p->track_pos);
    uint16_t a = back_800(ram16(RacePitEntry));
    bool near = false;
    if(a >= tp) {
      a = back_800(a);
      near = a < tp;
    }
    if(!near) {
      ram16_set(p->pit_flags, ram16(p->pit_flags) & ~0x4000);
    } else {
      uint16_t flags = ram16(p->pit_flags);
      ram16_set(p->pit_flags, flags | 0x4000);
      if(!(flags & 0x4000)) {
        uint16_t msg = (ram16((uint16_t) (r->d + 0xDF)) & 0x8000) ? p->pit_id : (uint16_t) (p->pit_id + 1);
        set_var(p, kId, msg);
        start_message(p, msg);
        return;
      }
    }
  }
  uint16_t pending = var(p, kPending);
  if(pending != 0) {
    set_var(p, kPending, 0);
    uint16_t msg = (uint16_t) (pending + p->pending_base);
    set_var(p, kId, msg);
    start_message(p, msg);
  }
}

// $00:DA75. Once per race update, for each player: starts lap, position, fuel and pit
// messages and blinks or clears the one showing. Tables are in bank $06. Leaves 16-bit A
// and index; A, X, Y and N/V/Z/C are don't-care.
void RaceUpdateMessages(TgRegs* r) {
  update_player(r, &kPlayers[0]);
  update_player(r, &kPlayers[1]);
}

// ---- Portuguese messages (an enhancement, lang.c) ------------------------------------------
// A translated message is laid out here from its text, centred where the original is, and
// its letters are sent to VRAM by RaceUploadMessageTiles from the list kept here: the
// message's upload cursor holds $7E00 + the letter's number instead of a bank $06 address.
// A player's message has 16 tiles, so 8 different letters at most (digits have their own).

enum { kGlyphOrdinal = 0x100, kGlyphUAcute = 0x101 };

static struct {
  int count;
  uint16_t glyph[8];  // the font's letter number (bank $02), or a kGlyph* drawn here
} g_lang_up[2];

static bool second_player(uint16_t id) { return (id >= 0x3F && id < 0x7E) || id >= 0x80; }

// The ROM layout's first row and the doubled centre column of its runs.
static void rom_layout_place(uint16_t id, uint16_t* row, int* centre2) {
  uint16_t y = rom16(0x06DF16 + (uint16_t) (id * 2));
  int lo = 32, hi = 0;
  *row = 0;
  for(bool first = true;; first = false) {
    uint16_t adr = tg_read16(0x060000 | y);
    if(adr == 0) break;
    uint16_t count = tg_read16(0x060000 | (uint16_t) (y + 2));
    if(first) *row = adr & ~0x1F;
    if((adr & ~0x1F) == *row) {
      if((adr & 0x1F) < lo) lo = adr & 0x1F;
      if((adr & 0x1F) + count > hi) hi = (adr & 0x1F) + count;
    }
    y = (uint16_t) (y + 4 + count * 2);
  }
  *centre2 = lo + hi;
}

// A glyph's slot among the player's uploads (added if new); -1 when there's no room.
static int glyph_slot(int pl, uint16_t g) {
  for(int i = 0; i < g_lang_up[pl].count; i++) if(g_lang_up[pl].glyph[i] == g) return i;
  if(g_lang_up[pl].count == 8) return -1;
  g_lang_up[pl].glyph[g_lang_up[pl].count] = g;
  return g_lang_up[pl].count++;
}

// Lays out message id's translation: cell[i] the top tile word of each character (0 for a
// space), first the first cell's VRAM address. Fills the player's upload list. Returns the
// number of cells, 0 if the message isn't translated (or only its letters are: ordinals).
static int lang_layout(uint16_t id, uint16_t* first, uint16_t cell[24]) {
  const char* s = tg_lang_race_text(id);
  if(!s) return 0;
  int pl = second_player(id) ? 1 : 0;
  uint16_t base = pl ? 0x72 : 0x62;
  g_lang_up[pl].count = 0;
  if(strcmp(s, "º") == 0) {
    // Positions: the suffix's two letters become the ordinal sign and a blank.
    glyph_slot(pl, kGlyphOrdinal);
    glyph_slot(pl, 0x40);
    return 0;
  }
  int n = 0;
  while(*s && n < 24) {
    uint8_t c, a;
    s = tg_lang_next(s, &c, &a);
    if(c == ' ') {
      cell[n++] = 0;
      continue;
    }
    if(c >= '0' && c <= '9') {
      cell[n++] = (uint16_t) (0x2C4E + (c - '0') * 2);
      continue;
    }
    uint16_t g[2] = { c == '!' ? 0x5B : (uint16_t) c, 0 };
    int k = 1;
    if(c == '<') { g[0] = 0x5E; g[1] = 0x5F; k = 2; }
    if(c == '>') { g[0] = 0x5C; g[1] = 0x5D; k = 2; }
    if(c == 'U' && a) g[0] = kGlyphUAcute;
    for(int i = 0; i < k && n < 24; i++) {
      int slot = glyph_slot(pl, g[i]);
      cell[n++] = slot < 0 ? 0 : (uint16_t) (0x2C00 + base + slot * 2);
    }
  }
  uint16_t row;
  int centre2;
  rom_layout_place(id, &row, &centre2);
  int col = (centre2 - n) / 2;
  if(col < 0) col = 0;
  if(col + n > 32) col = 32 - n;
  *first = (uint16_t) (row + col);
  return n;
}

// The upload cursor for message id: its bank $06 list, or a translation's.
uint16_t tg_race_message_list(uint16_t id) {
  uint16_t first, cell[24];
  lang_layout(id, &first, cell);
  if(tg_lang_race_text(id)) return 0x7E00;
  return rom16(0x06DC84 + (uint16_t) (id * 2));
}

// Draws (or clears) a translated message; false if it isn't one.
bool tg_race_message_draw(uint16_t id, bool clear) {
  uint16_t first, cell[24];
  int pl = second_player(id) ? 1 : 0;
  int saved = g_lang_up[pl].count;
  uint16_t glyphs[8];
  memcpy(glyphs, g_lang_up[pl].glyph, sizeof(glyphs));
  int n = lang_layout(id, &first, cell);
  g_lang_up[pl].count = saved;  // only the layout is wanted here
  memcpy(g_lang_up[pl].glyph, glyphs, sizeof(glyphs));
  if(n == 0) return false;
  for(int i = 0; i < n; i++) {
    if(cell[i] == 0) continue;
    tg_bus_write16(0x2116, (uint16_t) (first + i));
    tg_bus_write16(0x2118, clear ? 0 : cell[i]);
    tg_bus_write16(0x2116, (uint16_t) (first + i + 0x20));
    tg_bus_write16(0x2118, clear ? 0 : (uint16_t) (cell[i] + 1));
  }
  return true;
}

static int hexpx(char c) { return c == '.' ? 0 : c >= 'a' ? c - 'a' + 10 : c - '0'; }

// One 8 x 16 letter (two 4-bit tiles, top then bottom) into VRAM at vram.
static void put_glyph(uint16_t vram, uint16_t g) {
  uint16_t w[32];
  if(g < 0x100) {
    for(int i = 0; i < 32; i++) w[i] = tg_read16(0x020000 | (uint16_t) (0xC049 + g * 64 + i * 2));
    tg_port_vram_write(vram, w, 32);
    return;
  }
  static const char* const kOrdinal[16] = {
    "........", "........", "........", ".aaaa...", "aaffffb.", "affbbffb", "affbaffb", "aeebaedb",
    ".addddbb", "...bbbb.", "........", "aaaaaa..", "addddddb", "..bbbbbb", "........", "........",
  };
  static const char* const kAccent[3] = { ".....aa.", "....affb", "....bbb." };
  uint8_t px[16][8];
  if(g == kGlyphUAcute) {
    for(int y = 0; y < 16; y++)
      for(int x = 0; x < 8; x++) {
        int t = y < 8 ? 0 : 1, yy = y & 7;
        uint32_t a = 0x020000 | (uint16_t) (0xC049 + 'U' * 64 + t * 32);
        int v = 0;
        for(int p = 0; p < 4; p++) v |= (tg_read8(a + (uint16_t) ((p / 2) * 16 + yy * 2 + (p & 1))) >> (7 - x) & 1) << p;
        px[y][x] = (uint8_t) (y < 3 ? hexpx(kAccent[y][x]) : v);
      }
  } else {
    for(int y = 0; y < 16; y++) for(int x = 0; x < 8; x++) px[y][x] = (uint8_t) hexpx(kOrdinal[y][x]);
  }
  memset(w, 0, sizeof(w));
  for(int y = 0; y < 16; y++) {
    int t = (y >> 3) * 16, yy = y & 7;
    for(int x = 0; x < 8; x++) {
      int v = px[y][x], b = 7 - x;
      w[t + yy] |= (uint16_t) ((v & 1) << b | (v >> 1 & 1) << (b + 8));
      w[t + 8 + yy] |= (uint16_t) ((v >> 2 & 1) << b | (v >> 3 & 1) << (b + 8));
    }
  }
  tg_port_vram_write(vram, w, 32);
}

// RaceUploadMessageTiles' step for a translation's cursor: one letter to vram, then the
// next cursor (0 when done).
uint16_t tg_race_message_block(bool second, uint16_t cursor, uint16_t vram) {
  int pl = second ? 1 : 0, k = cursor & 0xFF;
  if(k < g_lang_up[pl].count) put_glyph(vram, g_lang_up[pl].glyph[k]);
  k++;
  return k < g_lang_up[pl].count ? (uint16_t) (0x7E00 | k) : 0;
}
