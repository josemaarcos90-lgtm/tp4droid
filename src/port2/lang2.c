// Top Gear 2 in Portuguese (an enhancement, like Top Gear's lang.c).
//
// The ROM isn't changed (its hash identifies the game for RetroAchievements). The text
// routines, all in C, look up each run of text by the ROM address of its first letter and
// draw the translation instead; text the game builds in RAM (the default names, the course
// length) is matched by its content.
//
// No font has accents. An accented letter is drawn into a spare sprite tile, made from the
// letter itself: rows that repeat the one above are dropped to make room for the accent
// (or, for the cedilla, below the letter).

#include "../port/port.h"

#include <stdio.h>
#include <string.h>

enum { kNone, kAcute, kCircumflex, kTilde, kCedilla };

// ---- UTF-8 --------------------------------------------------------------------------------

// The next letter of s: the plain letter in c, its accent in accent. "º" gives c = 1.
const char* tg2_lang_next(const char* s, uint8_t* c, uint8_t* accent) {
  static const struct { const char* utf8; char base; uint8_t accent; } kTable[] = {
    {"Á", 'A', kAcute}, {"À", 'A', kAcute}, {"Â", 'A', kCircumflex}, {"Ã", 'A', kTilde},
    {"É", 'E', kAcute}, {"Ê", 'E', kCircumflex}, {"Í", 'I', kAcute}, {"Ó", 'O', kAcute},
    {"Ô", 'O', kCircumflex}, {"Õ", 'O', kTilde}, {"Ú", 'U', kAcute}, {"Ç", 'C', kCedilla},
    {"á", 'a', kAcute}, {"à", 'a', kAcute}, {"â", 'a', kCircumflex}, {"ã", 'a', kTilde},
    {"é", 'e', kAcute}, {"ê", 'e', kCircumflex}, {"í", 'i', kAcute}, {"ó", 'o', kAcute},
    {"ô", 'o', kCircumflex}, {"õ", 'o', kTilde}, {"ú", 'u', kAcute}, {"ç", 'c', kCedilla},
    {"º", 1, kNone},
  };
  *accent = kNone;
  if((uint8_t) *s < 0x80) {
    *c = (uint8_t) *s;
    return s + 1;
  }
  for(size_t i = 0; i < sizeof kTable / sizeof kTable[0]; i++) {
    size_t n = strlen(kTable[i].utf8);
    if(strncmp(s, kTable[i].utf8, n) == 0) {
      *c = (uint8_t) kTable[i].base;
      *accent = kTable[i].accent;
      return s + n;
    }
  }
  *c = ' ';
  s++;
  while(((uint8_t) *s & 0xC0) == 0x80) s++;
  return s;
}

// ---- Tiles --------------------------------------------------------------------------------

typedef uint8_t Px[8][8];

static void encode(const Px p, uint16_t w[16]) {
  memset(w, 0, 32);
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int v = p[y][x], b = 7 - x;
      w[y] |= (uint16_t) ((v & 1) << b | (v >> 1 & 1) << (b + 8));
      w[8 + y] |= (uint16_t) ((v >> 2 & 1) << b | (v >> 3 & 1) << (b + 8));
    }
}

// The spare sprite tiles of the first name table, blank on every menu screen.
static const uint8_t kSpare[] = { 0xEB, 0xEC, 0xED, 0xEE, 0xF6, 0xF7, 0xFA };
enum { kSpares = sizeof kSpare };

static struct {
  uint32_t key;
  uint16_t data[16];
} g_slot[kSpares];
static uint32_t g_frame = 0xFFFFFFFF;
static uint16_t g_base;
static int g_used;

// A made letter's tile (0: none left this frame). The same letter drawn twice in a frame
// shares its tile; each frame the tiles are handed out afresh, in drawing order.
static int g_next_base = -1;

// The sprites' name table of a screen whose text is drawn before its registers are set (-1:
// the one in use).
void tg2_lang_obj_base(int base) { g_next_base = base; }

static uint8_t spare_tile(uint32_t key, const uint16_t data[16]) {
  uint16_t base = g_next_base >= 0 ? (uint16_t) g_next_base : tg_port_obj_base();
  if(tg_port_frame() != g_frame || base != g_base) {
    g_frame = tg_port_frame();
    g_base = base;
    g_used = 0;
  }
  for(int i = 0; i < g_used; i++) if(g_slot[i].key == key) return kSpare[i];
  if(g_used == kSpares) return 0;
  int i = g_used++;
  g_slot[i].key = key;
  memcpy(g_slot[i].data, data, 32);
  uint16_t adr = (uint16_t) (base + kSpare[i] * 16);
  uint16_t old[16];
  tg_port_vram_read(adr, old, 16);
  if(memcmp(old, data, 32) != 0) tg_port_vram_write(adr, data, 16);
  return kSpare[i];
}

// The accents, drawn as their own sprite over the letter (the cedilla under it): the small
// font's at the bottom of their tile, the big font's (two colours) over three rows.
static const char* const kMarks[2][4][8] = {
  {  // small: acute, circumflex, tilde, cedilla (at the top: the sprite goes under the letter)
    {"........", "........", "........", "........", "........", "........", "....22..", "...22..."},
    {"........", "........", "........", "........", "........", "........", "...22...", "..2..2.."},
    {"........", "........", "........", "........", "........", "........", "..22.2..", ".2.22..."},
    {"...22...", "....2...", "..22....", "........", "........", "........", "........", "........"},
  },
  {  // big
    {"........", "........", "........", "........", ".....44.", "....43..", "...33...", "........"},
    {"........", "........", "........", "........", "...44...", "..4334..", ".33..33.", "........"},
    {"........", "........", "........", "........", "..44..4.", ".4334433", ".3..33..", "........"},
    {"...33...", "....33..", "..333...", "........", "........", "........", "........", "........"},
  },
};

// The tile of an accent's sprite (0: none left this frame).
uint8_t tg2_lang_mark_tile(bool big, uint8_t accent) {
  if(accent < kAcute || accent > kCedilla) return 0;
  const char* const* art = kMarks[big ? 1 : 0][accent - 1];
  Px p;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) p[y][x] = art[y][x] == '.' ? 0 : (uint8_t) (art[y][x] - '0');
  uint16_t w[16];
  encode(p, w);
  return spare_tile((uint32_t) (big ? 0x100 : 0) | accent, w);
}

// The ordinal sign ("1º") in the small font's colours.
uint8_t tg2_lang_ordinal_tile(void) {
  static const char* const kArt[8] = {
    "..222...", ".2...2..", ".2...2..", "..222...", "........", ".22222..", "........", "........",
  };
  Px p;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) p[y][x] = kArt[y][x] == '.' ? 0 : (uint8_t) (kArt[y][x] - '0');
  uint16_t w[16];
  encode(p, w);
  return spare_tile(0xFF0000, w);
}

// ---- Text ---------------------------------------------------------------------------------

typedef struct {
  uint32_t adr;  // bank (without bit 7) << 16 | address of the English run's first letter
  const char* pt;
} Text;

static const Text kTexts[] = {
  // Opening
  {0x1DB176, "APRESENTA"},
  // Title menu (the lines after the first are one shared tail)
  {0x1FDA97, "1 JOGADOR"}, {0x1FDAA3, "2 JOGADORES"}, {0x1FDAB2, "JOGAR"},
  {0x1FDABC, "CONTINUAR PAÍS"}, {0x1FDAD1, "OPÇÕES"}, {0x1FDADD, "CONTINUAR JOGO"},
  // Title settings
  {0x1FCC1F, "MÚSICA"}, {0x1FCC29, "DIFICULDADE"},
  {0x1FCBE5, "AMADOR"}, {0x1FCBEF, "PROFISSIONAL"}, {0x1FCBFE, "CAMPEONATO"},
  {0x1FCC11, "SIM"}, {0x1FCC16, "NÃO"},
  // Passwords
  {0x188001, "DIGITE A SENHA"}, {0x1EF7F8, "fim"}, {0x1DA87A, "SENHA INVÁLIDA"},
  {0x188012, "SENHA"},
  // Practice: choosing a country, and the countries (also on the course preview)
  {0x1FDAED, "ESCOLHA O PAÍS"},
  {0x1FDB32, "AUSTRALÁSIA"}, {0x1FDB40, "REINO UNIDO"}, {0x1FDB4A, "CANADÁ"},
  {0x1FDB53, "EGITO"}, {0x1FDB5B, "FRANÇA"}, {0x1FDB64, "ALEMANHA"}, {0x1FDB6E, "GRÉCIA"},
  {0x1FDB77, "ÍNDIA"}, {0x1FDB7F, "IRLANDA"}, {0x1FDB89, "ITÁLIA"}, {0x1FDB91, "JAPÃO"},
  {0x1FDB99, "ESCANDINÁVIA"}, {0x1FDBA7, "AMÉRICA DO SUL"}, {0x1FDBB7, "ESPANHA"},
  {0x1FDBBF, "SUÍÇA"}, {0x1FDBCD, "ESTADOS UNIDOS"},
  // Race menu, gears, control type
  {0x1FA5F6, "CORRIDA"}, {0x1FA5FF, "PILOTO"}, {0x1FA60A, "CÂMBIO"}, {0x1FA614, "CONTROLE"},
  {0x1FA620, "UNIDADE"},
  {0x1E8102, "MANUAL"}, {0x1E810D, "AUTOMÁTICO"},
  {0x1E8201, "TIPO"},
  // Shop
  {0x1FAEA5, "Motor"}, {0x1FAEAE, "Pneus chuva"}, {0x1FAEBA, "Pneus secos"},
  {0x1FAED3, "Câmbio"}, {0x1FAEDD, "Nitro"}, {0x1FAEE5, "Tanque"},
  {0x1FAEF0, "Prot. lateral"}, {0x1FAEFD, "Prot. traseira"}, {0x1FAF0A, "Prot. frontal"},
  {0x1FAEC6, "Pintura"},
  // Race result: the place's suffix, the points
  {0x1CFB7E, "º"}, {0x1CFB85, "º"}, {0x1CFB8C, "º"}, {0x1CFBF1, "º"},
  {0x1CFC82, "10 PONTOS  $10"}, {0x1CFC6E, "6 PONTOS  $6"}, {0x1CFC5A, "4 PONTOS  $4"},
  {0x1CFC46, "3 PONTOS  $3"}, {0x1CFC32, "2 PONTOS  $2"}, {0x1CFC1F, "1 PONTO  $1"},
  // Credits' headings (the narrow font; the names stay)
  {0x189365, "EQUIPE DE PROGRAMAÇÃO"}, {0x18939E, "ARTISTA PRINCIPAL"}, {0x1893BB, "HORIZONTES"},
  {0x1893D0, "OUTRAS ARTES"}, {0x18940F, "PROGRAMAÇÃO DE SOM"}, {0x189436, "MÚSICA E EFEITOS"},
  {0x189467, "PROGRAMAÇÃO DE APOIO"}, {0x189490, "DESIGN DAS PISTAS"},
  {0x1894BD, "CONTROLE DE QUALIDADE"}, {0x189510, "PRODUTOR"},
};

static const char* by_content(uint32_t adr, char* buf, int size) {
  char en[64];
  int n = 0;
  for(; n < (int) sizeof en - 1; n++) {
    uint8_t c = tg_read8((adr & 0xFF0000) | (uint16_t) (adr + n));
    if(c < 0x20 || c >= 0x80) break;
    en[n] = (char) c;
  }
  en[n] = 0;
  // The default names, alone or at the start of a results line ("PLAYER 1.....2'40"89 10").
  if(strncmp(en, "PLAYER ", 7) == 0 && (en[7] == '1' || en[7] == '2') && (en[8] == 0 || en[8] == '.')) {
    snprintf(buf, (size_t) size, "PILOTO %s", en + 7);
    return buf;
  }
  // The course preview: "Length 1.3 miles" and "Laps 5", with the digits put in.
  if(strncmp(en, "Length ", 7) == 0 && n >= 10) {
    snprintf(buf, (size_t) size, "Distância %c.%c milhas", en[7], en[9]);
    return buf;
  }
  if(strncmp(en, "Laps ", 5) == 0) {
    snprintf(buf, (size_t) size, "Voltas %s", en + 5);
    return buf;
  }
  return NULL;
}

// The translation of the run of text starting at adr (a 24-bit address), or NULL.
const char* tg2_lang_segment(uint32_t adr, uint32_t bank, char* buf, int size) {
  (void) bank;
  if(tg_port_lang != 1) return NULL;
  uint8_t b = (uint8_t) (adr >> 16);
  uint16_t a = (uint16_t) adr;
  if((b & 0x7F) < 0x40 && a < 0x8000) return by_content(adr, buf, size);  // work RAM
  if(b == 0x7E || b == 0x7F) return by_content(adr, buf, size);
  uint32_t key = (uint32_t) (b & 0x7F) << 16 | a;
  for(size_t i = 0; i < sizeof kTexts / sizeof kTexts[0]; i++)
    if(kTexts[i].adr == key) return kTexts[i].pt;
  return NULL;
}

// ---- Race notices -------------------------------------------------------------------------
// Twelve 8 x 16 cells from the font at $82:CBF6 (outlined capitals on rows 2-14), sent to
// VRAM as notice_tiles sends them: each cell's top tile, then its bottom one. A text of
// more than twelve letters is drawn with the letters' outlines shared (7 pixels apart).

typedef uint8_t Cell[16][8];

static void notice_glyph(uint8_t c, Cell g) {
  uint32_t a = 0x82CBF6 + (uint32_t) ((c - 0x1E) & 0xFF) * 64;
  for(int t = 0; t < 2; t++)
    for(int y = 0; y < 8; y++) {
      uint8_t p0 = tg_read8(a + t * 32 + y * 2), p1 = tg_read8(a + t * 32 + y * 2 + 1);
      uint8_t p2 = tg_read8(a + t * 32 + 16 + y * 2), p3 = tg_read8(a + t * 32 + 16 + y * 2 + 1);
      for(int x = 0; x < 8; x++) {
        int b = 7 - x;
        g[t * 8 + y][x] = (uint8_t) ((p0 >> b & 1) | (p1 >> b & 1) << 1 | (p2 >> b & 1) << 2 | (p3 >> b & 1) << 3);
      }
    }
}

static const char* const kOrdinal[16] = {
  "........", "........", "..cccc..", ".cbbbbc.", ".cbccbc.", ".cbccbc.", ".cbbbbc.", "..cccc..",
  ".cccccc.", ".cbbbbc.", ".cccccc.", "........", "........", "........", "........", "........",
};
static const char* const kNoticeMarks[4][2] = {
  {"....ccc.", "...cbc.."}, {"..cccc..", ".cbccbc."}, {".cc.ccc.", "cbbcbc.."}, {"", ""},
};

static const char* notice_text(uint16_t id, char* buf, int size) {
  if(id >= 0x0F && id <= 0x22) {
    snprintf(buf, (size_t) size, "%dº", id - 0x0E);
    return buf;
  }
  if(id >= 0x28 && id <= 0x2F) {
    snprintf(buf, (size_t) size, "MAIS %d VOLTAS", id - 0x26);
    return buf;
  }
  switch(id) {
  case 0x23: return "FIM DA PROVA";
  case 0x24: return "PERDA TOTAL";
  case 0x25: return "PANE SECA";
  case 0x26: return "RESERVA";
  case 0x27: return "ÚLTIMA VOLTA";
  case 0x30: return "VAI!";
  case 0x36: return "DANO NO CARRO";
  case 0x37: return "APERTE START";
  case 0x34: case 0x35: {
    char en[13];
    uint16_t at = id == 0x34 ? 0x01E4 : 0x01F0;
    int n = 0;
    for(int i = 0; i < 12; i++) {
      char c = (char) g_ram[(uint16_t) (at + i)];
      if(c != ' ' || n) en[n++] = c;
    }
    while(n && en[n - 1] == ' ') n--;
    en[n] = 0;
    if(strcmp(en, "PLAYER 1") == 0) return "PILOTO 1";
    if(strcmp(en, "PLAYER 2") == 0) return "PILOTO 2";
    return NULL;
  }
  }
  return NULL;
}

bool tg2_lang_notice(uint16_t id, uint16_t vadr) {
  char buf[24];
  if(tg_port_lang != 1) return false;
  const char* s = notice_text(id, buf, sizeof buf);
  if(!s) return false;
  // Measure, then draw centred on the 96 x 16 strip.
  int letters = 0, spaces = 0;
  for(const char* p = s; *p;) {
    uint8_t c, a;
    p = tg2_lang_next(p, &c, &a);
    if(c == ' ') spaces++; else letters++;
  }
  int pitch = letters + spaces <= 12 ? 8 : 7, space = pitch == 8 ? 8 : 4;
  int width = letters * pitch + spaces * space + (pitch == 7 ? 1 : 0);
  static uint8_t strip[16][96];
  memset(strip, 0, sizeof strip);
  int x = (96 - width) / 2;
  if(pitch == 8) x &= ~7;  // whole cells, as the English
  if(x < 0) x = 0;
  for(const char* p = s; *p;) {
    uint8_t c, a;
    p = tg2_lang_next(p, &c, &a);
    if(c == ' ') { x += space; continue; }
    Cell g;
    if(c == 1) {
      for(int y = 0; y < 16; y++)
        for(int i = 0; i < 8; i++) g[y][i] = kOrdinal[y][i] == '.' ? 0 : (uint8_t) (kOrdinal[y][i] == 'c' ? 0xC : 0xB);
    } else {
      notice_glyph(c, g);
    }
    if(a >= kAcute && a <= kTilde)
      for(int y = 0; y < 2; y++)
        for(int i = 0; i < 8 && kNoticeMarks[a - 1][y][i]; i++)
          if(kNoticeMarks[a - 1][y][i] != '.') g[y][i] = kNoticeMarks[a - 1][y][i] == 'c' ? 0xC : 0xB;
    for(int y = 0; y < 16; y++)
      for(int i = 0; i < 8; i++)
        if(g[y][i] && x + i >= 0 && x + i < 96) strip[y][x + i] = g[y][i];
    x += pitch;
  }
  for(int cell = 0; cell < 12; cell++)
    for(int t = 0; t < 2; t++) {
      Px p;
      for(int y = 0; y < 8; y++) memcpy(p[y], &strip[t * 8 + y][cell * 8], 8);
      uint16_t w[16];
      encode(p, w);
      tg_port_vram_write((uint16_t) (vadr + cell * 0x20 + t * 0x10), w, 16);
    }
  return true;
}

// ---- Pictures -----------------------------------------------------------------------------
// Words drawn as BG pictures are redrawn in C: the screen's map cells over the words are read
// back from VRAM into a pixel canvas, the English is cleared, the Portuguese drawn in letters
// taken from the game's own pictures (or drawn here in the same style), and the changed cells
// get new tiles from a range the screen leaves free.

static Px g_tmp;

static void decode(const uint16_t w[16], Px p) {
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int b = 7 - x;
      p[y][x] = (uint8_t) ((w[y] >> b & 1) | (w[y] >> (b + 8) & 1) << 1 | (w[8 + y] >> b & 1) << 2 |
                           (w[8 + y] >> (b + 8) & 1) << 3);
    }
}

// The game's unpacker ($01:DE85, decomp.c), into a buffer of ours: for pictures that aren't
// on the screen. Returns the length unpacked.
static uint8_t g_unpacked[0x6000];

static int unpack(uint32_t src) {
  uint8_t* o = g_unpacked;
  const int max = (int) sizeof g_unpacked;
  int n = 0;
  uint32_t y = 0;
#define IN(i) tg_read8((src + (i)) & 0xFFFFFF)
#define OUT(i) ((i) >= 0 && (i) < max ? o[(i)] : 0)
#define PUT(v) do { if(n < max) o[n] = (uint8_t) (v); n++; } while(0)
  for(;;) {
    uint8_t c = IN(y);
    y++;
    if(c == 0) break;
    int k = (c & 0x0F) + 1;
    if(c < 0x40) {
      for(int i = 0; i < c; i++) PUT(IN(y++));
    } else if(c < 0x50) {
      uint8_t last = OUT(n - 1), step = (uint8_t) (last - OUT(n - 2)), v = last;
      for(int i = 0; i < k + 2; i++) PUT(v = (uint8_t) (v + step));
    } else if(c < 0x60) {
      uint16_t last = (uint16_t) (OUT(n - 2) | OUT(n - 1) << 8), prev = (uint16_t) (OUT(n - 4) | OUT(n - 3) << 8);
      uint16_t step = (uint16_t) (last - prev), v = last;
      for(int i = 0; i < k + 1; i++) {
        v = (uint16_t) (v + step);
        PUT(v);
        PUT(v >> 8);
      }
    } else if(c < 0x70) {
      uint8_t v = OUT(n - 1);
      for(int i = 0; i < k + 2; i++) PUT(v);
    } else if(c < 0x80) {
      uint8_t lo = OUT(n - 2), hi = OUT(n - 1);
      for(int i = 0; i < k + 1; i++) {
        PUT(lo);
        PUT(hi);
      }
    } else {
      int from, len;
      if(c < 0xC0) {
        from = n - (c & 0x3F) - 3;
        len = 3;
      } else if(c < 0xE0) {
        uint16_t v = (uint16_t) (c << 8 | IN(y));
        y++;
        from = n - (v & 0x03FF) - 3;
        len = ((c & 0x1C) >> 2) + 4;
      } else {
        uint16_t v = (uint16_t) (c << 8 | IN(y));
        len = IN(y + 1) + 5;
        y += 2;
        from = n - (v & 0x1FFF) - 3;
      }
      for(int i = 0; i < len; i++) PUT(OUT(from + i));
    }
  }
#undef IN
#undef OUT
#undef PUT
  return n < max ? n : max;
}

// A private copy of some of VRAM, for pictures unpacked here.
static uint16_t g_shadow[0x8000];

static void shadow_unpack(uint32_t src, uint16_t vadr, int skip, int len) {
  int n = unpack(src);
  if(len < 0 || skip + len > n) len = n - skip;
  for(int i = 0; i + 1 < len; i += 2)
    g_shadow[(vadr + i / 2) & 0x7FFF] = (uint16_t) (g_unpacked[skip + i] | g_unpacked[skip + i + 1] << 8);
}

// A pixel (colour 0-15) of a 4bpp BG at (x, y): map 32 cells wide (rows 32+ in the next
// $400 words), tiles at base; from VRAM or the shadow copy.
static uint8_t bg_pixel(const uint16_t* vram, uint16_t map, uint16_t base, int x, int y) {
  int cx = x >> 3, cy = y >> 3;
  uint16_t e;
  uint16_t adr = (uint16_t) (map + (cy >> 5) * 0x400 + (cy & 31) * 32 + cx);
  if(vram) e = vram[adr & 0x7FFF];
  else tg_port_vram_read(adr, &e, 1);
  int tx = x & 7, ty = y & 7;
  if(e & 0x4000) tx = 7 - tx;
  if(e & 0x8000) ty = 7 - ty;
  uint16_t ta = (uint16_t) (base + (e & 0x3FF) * 16);
  uint16_t lo, hi;
  if(vram) {
    lo = vram[(ta + ty) & 0x7FFF];
    hi = vram[(ta + 8 + ty) & 0x7FFF];
  } else {
    tg_port_vram_read((uint16_t) (ta + ty), &lo, 1);
    tg_port_vram_read((uint16_t) (ta + 8 + ty), &hi, 1);
  }
  int b = 7 - tx;
  return (uint8_t) ((lo >> b & 1) | (lo >> (b + 8) & 1) << 1 | (hi >> b & 1) << 2 | (hi >> (b + 8) & 1) << 3);
}

// ---- The canvas: map cells of a BG, as pixels ----

enum { kCanW = 32, kCanH = 6 };
typedef struct {
  uint16_t map, base;     // VRAM word addresses: the map (32 wide), the tiles (4bpp)
  int cx, cy, w, h;       // the cells
  uint16_t ent[kCanH][kCanW];
  uint8_t pal[kCanH][kCanW];
  uint8_t px[kCanH * 8][kCanW * 8], old[kCanH * 8][kCanW * 8];
} Canvas;
static Canvas g_can;

static uint16_t can_adr(const Canvas* c, int x, int y) {
  int cy = c->cy + y;
  return (uint16_t) (c->map + (cy >> 5) * 0x400 + (cy & 31) * 32 + c->cx + x);
}

static Canvas* canvas_read(uint16_t map, uint16_t base, int cx, int cy, int w, int h) {
  Canvas* c = &g_can;
  memset(c, 0, sizeof *c);
  c->map = map; c->base = base; c->cx = cx; c->cy = cy; c->w = w; c->h = h;
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++) {
      uint16_t e;
      tg_port_vram_read(can_adr(c, x, y), &e, 1);
      c->ent[y][x] = e;
      c->pal[y][x] = (uint8_t) (e >> 10 & 7);
      uint16_t t[16];
      tg_port_vram_read((uint16_t) (base + (e & 0x3FF) * 16), t, 16);
      decode(t, g_tmp);
      for(int py = 0; py < 8; py++)
        for(int px = 0; px < 8; px++)
          c->px[y * 8 + py][x * 8 + px] = g_tmp[e & 0x8000 ? 7 - py : py][e & 0x4000 ? 7 - px : px];
    }
  memcpy(c->old, c->px, sizeof c->px);
  return c;
}

// The changed cells get new tiles: first the tiles only they used (no other cell of the
// map's rows 0 to reuse_rows - 1 shows them; 0: none), then from first on (below end).
// Cells alike share one.
static uint16_t g_next_tile;  // the next free tile of canvas_write_reuse (callers set it)

static void canvas_write_reuse(Canvas* c, uint16_t first, uint16_t end, int reuse_rows) {
  if(g_next_tile < first) g_next_tile = first;
  static uint16_t made[kCanH * kCanW][16];
  uint16_t made_tile[kCanH * kCanW];
  bool changed[kCanH][kCanW];
  uint16_t pool[kCanH * kCanW];
  int nmade = 0, npool = 0, used = 0;
  for(int y = 0; y < c->h; y++)
    for(int x = 0; x < c->w; x++) {
      changed[y][x] = false;
      for(int py = 0; py < 8 && !changed[y][x]; py++)
        if(memcmp(&c->px[y * 8 + py][x * 8], &c->old[y * 8 + py][x * 8], 8) != 0) changed[y][x] = true;
    }
  if(reuse_rows > 0) {
    static uint16_t m[64 * 32];
    for(int r = 0; r < reuse_rows; r++)
      tg_port_vram_read((uint16_t) (c->map + (r >> 5) * 0x400 + (r & 31) * 32), &m[r * 32], 32);
    for(int y = 0; y < c->h; y++)
      for(int x = 0; x < c->w; x++) {
        if(!changed[y][x]) continue;
        uint16_t t = c->ent[y][x] & 0x3FF;
        bool mine = true;
        for(int k = 0; k < npool && mine; k++) if(pool[k] == t) mine = false;
        for(int r = 0; r < reuse_rows && mine; r++)
          for(int i = 0; i < 32 && mine; i++) {
            if((m[r * 32 + i] & 0x3FF) != t) continue;
            int cy = r - c->cy, cx = i - c->cx;
            if(cy < 0 || cx < 0 || cy >= c->h || cx >= c->w || !changed[cy][cx]) mine = false;
          }
        if(mine) pool[npool++] = t;
      }
  }
  uint16_t next = g_next_tile;
  for(int y = 0; y < c->h; y++)
    for(int x = 0; x < c->w; x++) {
      if(!changed[y][x]) continue;
      for(int py = 0; py < 8; py++) memcpy(g_tmp[py], &c->px[y * 8 + py][x * 8], 8);
      uint16_t w[16];
      encode(g_tmp, w);
      int i = 0;
      while(i < nmade && memcmp(made[i], w, 32) != 0) i++;
      if(i == nmade) {
        uint16_t t;
        if(used < npool) t = pool[used++];
        else if(next < end) t = next++;
        else continue;  // out of tiles: leave the cell
        memcpy(made[i], w, 32);
        made_tile[i] = t;
        nmade++;
        tg_port_vram_write((uint16_t) (c->base + t * 16), w, 16);
      }
      uint16_t e = (uint16_t) ((c->ent[y][x] & 0x2000) | c->pal[y][x] << 10 | made_tile[i]);
      tg_port_vram_write(can_adr(c, x, y), &e, 1);
    }
  g_next_tile = next;
}

static void canvas_write(Canvas* c, uint16_t first, uint16_t end) {
  g_next_tile = first;
  canvas_write_reuse(c, first, end, 0);
}

static void canvas_clear(Canvas* c, int x0, int y0, int x1, int y1) {
  for(int y = y0; y < y1; y++)
    for(int x = x0; x < x1; x++)
      if(x >= 0 && y >= 0 && x < c->w * 8 && y < c->h * 8) c->px[y][x] = 0;
}

static void canvas_dot(Canvas* c, int x, int y, uint8_t v, int pal) {
  if(x < 0 || y < 0 || x >= c->w * 8 || y >= c->h * 8) return;
  c->px[y][x] = v;
  if(pal >= 0) c->pal[y >> 3][x >> 3] = (uint8_t) pal;
}

// Art: '.' clear, '0'-'9' / 'a'-'f' a colour.
static void canvas_art(Canvas* c, int x, int y, const char* const* rows, int n, int pal) {
  for(int r = 0; r < n; r++)
    for(int i = 0; rows[r][i]; i++)
      if(rows[r][i] != '.') {
        char ch = rows[r][i];
        canvas_dot(c, x + i, y + r, (uint8_t) (ch <= '9' ? ch - '0' : ch - 'a' + 10), pal);
      }
}

// ---- A font of letters taken from pictures ----

typedef struct {
  uint8_t w;
  uint8_t px[16][12];
} Glyph;

typedef struct {
  char c;
  uint8_t w;
  uint16_t x, y;
} GlyphAt;

static void take_glyphs(Glyph* font, const GlyphAt* at, int n, uint16_t map, uint16_t base, int h) {
  for(int i = 0; i < n; i++) {
    Glyph* g = &font[(uint8_t) at[i].c];
    g->w = at[i].w;
    for(int y = 0; y < h; y++)
      for(int x = 0; x < at[i].w && x < 12; x++) g->px[y][x] = bg_pixel(g_shadow, map, base, at[i].x + x, at[i].y + y);
  }
}

// The results and standings titles: 7 x 16 capitals, colours 1-7 by row.
static Glyph g_title[128];
static bool g_title_ready;

static const GlyphAt kTitleStandings[] = {
  // "RACE RESULTS", "CHAMPIONSHIP TABLE", "time  pts" ($9D:B343, tiles $9C:A1B0 / $9C:F2CD)
  {'R', 7, 80, 8}, {'A', 7, 88, 8}, {'C', 7, 96, 8}, {'E', 7, 104, 8}, {'S', 7, 136, 8},
  {'U', 7, 144, 8}, {'L', 7, 152, 8}, {'T', 8, 160, 8},
  {'H', 7, 67, 264}, {'M', 11, 83, 264}, {'P', 7, 95, 264}, {'I', 2, 103, 264},
  {'O', 7, 106, 264}, {'N', 8, 114, 264}, {'B', 7, 175, 264},
  {'t', 5, 180, 24}, {'i', 2, 186, 24}, {'m', 7, 189, 24}, {'e', 7, 197, 24}, {'p', 7, 223, 24},
  {'s', 7, 237, 24},
};
static const GlyphAt kTitleBanner[] = {
  // "YOU HAVE QUALIFIED!" (the one-player map at $98:AA55 + $E00, tiles $98:952F)
  {'Y', 8, 59, 168}, {'V', 7, 108, 168}, {'D', 7, 186, 168}, {'F', 7, 167, 168}, {'!', 2, 194, 168},
};
static const char* const kTitleO[7] = {  // a lowercase o, from the e and p
  ".22222.", "2277722", "22...22", "22...22", "44...44", "7444447", ".77777.",
};

static void title_font(void) {
  if(g_title_ready) return;
  memset(g_title, 0, sizeof g_title);
  memset(g_shadow, 0, sizeof g_shadow);
  shadow_unpack(0x98952F, 0x1000, 0, -1);
  shadow_unpack(0x98AA55, 0x0000, 0xE00, 0x700);
  take_glyphs(g_title, kTitleBanner, sizeof kTitleBanner / sizeof kTitleBanner[0], 0x0000, 0x1000, 16);
  memset(g_shadow, 0, sizeof g_shadow);
  shadow_unpack(0x9CA1B0, 0x1000, 0, -1);
  shadow_unpack(0x9CF2CD, 0x1640, 0, -1);
  shadow_unpack(0x9DB343, 0x0000, 0, -1);
  take_glyphs(g_title, kTitleStandings, sizeof kTitleStandings / sizeof kTitleStandings[0], 0x0000, 0x1000, 16);
  Glyph* o = &g_title['o'];
  o->w = 7;
  for(int y = 0; y < 7; y++)
    for(int x = 0; x < 7; x++) o->px[7 + y][x] = kTitleO[y][x] == '.' ? 0 : (uint8_t) (kTitleO[y][x] - '0');
  g_title_ready = true;
}

static const char* const kTitleMarks[4][3] = {
  {"....33.", "...33..", "......."},   // acute, over the letter
  {"..333..", ".33.33.", "......."},   // circumflex
  {".333..3", "3...333", "......."},   // tilde
  {"...5...", "....55.", "..555.."},   // cedilla, under it
};

static int text_width(const Glyph* font, const char* s, int space) {
  int w = 0;
  while(*s) {
    uint8_t c, a;
    s = tg2_lang_next(s, &c, &a);
    w += c == ' ' ? space : font[c & 0x7F].w + 1;
  }
  return w > 0 ? w - 1 : 0;
}

// Draws s from (x, y) (the letters' top), in palette pal; returns the end.
static int title_draw(Canvas* c, int x, int y, const char* s, int pal) {
  title_font();
  while(*s) {
    uint8_t ch, a;
    s = tg2_lang_next(s, &ch, &a);
    if(ch == ' ') { x += 8; continue; }
    const Glyph* g = &g_title[ch & 0x7F];
    for(int gy = 0; gy < 16; gy++)
      for(int gx = 0; gx < g->w; gx++)
        if(g->px[gy][gx]) canvas_dot(c, x + gx, y + gy, g->px[gy][gx], pal);
    if(a >= kAcute && a <= kCedilla) {
      int my = a == kCedilla ? y + 16 : y - 3;
      canvas_art(c, x + (g->w - 7) / 2, my, kTitleMarks[a - 1], 3, pal);
    }
    x += g->w + 1;
  }
  return x;
}

static int title_width(const char* s) {
  title_font();
  return text_width(g_title, s, 8);
}

// Results ($1F:EB7C): the banner under the places (map rows 20-23, text on rows 21-22).
void tg2_lang_results(bool failed) {
  if(tg_port_lang != 1) return;
  Canvas* c = canvas_read(0x0000, 0x1000, 0, 20, 32, 3);
  int l = failed ? 42 : 50, r = failed ? 214 : 198;  // the box's inside
  canvas_clear(c, l, 8, r, 24);
  const char* s = failed ? "NÃO CLASSIFICADO" : "CLASSIFICADO!";
  title_draw(c, (l + r - title_width(s)) / 2, 8, s, 0);
  canvas_write(c, 0x300, 0x400);
}

// Standings ($1F:DED5): the race's results title and the table's, both on BG1.
void tg2_lang_standings(void) {
  if(tg_port_lang != 1) return;
  Canvas* c = canvas_read(0x0000, 0x1000, 0, 0, 32, 5);
  canvas_clear(c, 0, 8, 256, 24);
  const char* s = "RESULTADO DA PROVA";
  title_draw(c, (256 - title_width(s)) / 2, 8, s, 0);
  canvas_clear(c, 176, 24, 216, 40);  // "time" (the "pts" stays)
  title_draw(c, 192 - title_width("tempo") / 2, 24, "tempo", 0);
  canvas_write(c, 0x300, 0x340);
  c = canvas_read(0x0000, 0x1000, 0, 32, 32, 4);
  canvas_clear(c, 0, 8, 256, 24);
  s = "CLASSIFICAÇÃO";
  title_draw(c, (256 - title_width(s)) / 2, 8, s, 0);
  canvas_write(c, 0x340, 0x380);
}

// ---- The narrow font (credits, standings) ----
// An accented capital: the letter squashed by the rows that repeat the one above (from the
// bottom up), the accent on the freed rows (the cedilla under it), in the letter's colour.

static const char* const kNarrowMarks[4][2] = {
  {"....11..", "...11..."}, {"...11...", "..1..1.."}, {"..11.1..", ".1.11..."}, {"...11...", "..11...."},
};

const uint8_t* tg2_lang_narrow_glyph(const uint8_t* plain, uint8_t accent) {
  static uint8_t out[32];
  memcpy(out, plain, 32);
  if(accent < kAcute || accent > kCedilla) return out;
  uint16_t w[16];
  for(int i = 0; i < 16; i++) w[i] = (uint16_t) (plain[i * 2] | plain[i * 2 + 1] << 8);
  Px p, q;
  decode(w, p);
  int count[16] = {0}, colour = 1;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) count[p[y][x]]++;
  for(int v = 2; v < 16; v++) if(count[v] > count[colour]) colour = v;
  bool below = accent == kCedilla;
  int need = below ? 1 : 2, rows = 8;
  bool keep[8];
  for(int y = 0; y < 8; y++) keep[y] = true;
  for(int y = 7; y >= 1 && 8 - rows < need; y--)
    if(memcmp(p[y], p[y - 1], 8) == 0) { keep[y] = false; rows--; }
  memset(q, 0, sizeof q);
  int at = below ? 0 : 8 - rows;
  for(int y = 0; y < 8; y++) if(keep[y]) memcpy(q[at++], p[y], 8);
  const char* const* m = kNarrowMarks[accent - 1];
  for(int r = 0; r < 2; r++) {
    int y = below ? 6 + r : r;
    if(below && r == 0) continue;  // the cedilla: one row under the letter
    const char* row = m[below ? 1 : r];
    if(!below && rows > 6) y = r == 0 ? -1 : 0;  // no room: only the accent's lower row
    if(y < 0) continue;
    for(int x = 0; x < 8; x++) if(row[x] != '.') q[y][x] = (uint8_t) colour;
  }
  encode(q, w);
  for(int i = 0; i < 16; i++) {
    out[i * 2] = (uint8_t) w[i];
    out[i * 2 + 1] = (uint8_t) (w[i] >> 8);
  }
  return out;
}

// ---- Pause (race NMI, port2/nmi.c) ----
// "PAUSED" is a 7-tile picture ($94:F44B -> tiles $2B7-$2BD): its P, A, U, S and the A
// again make "PAUSA". "PRESS L+R TO QUIT" is one letter per tile ($94:F62B -> tiles
// $324-$32F: blank P R E S L + T O Q U I) laid out by map rows: they become "L+R / PARA /
// SAIR", with an A drawn over the E.

static const char* const kPauseA[8] = {
  ".111111.", "11333311", "13311331", "13333331", "12211221", "12211221", "11111111", ".111.111",
};

void tg2_lang_pause(void) {
  if(tg_port_lang != 1) return;
  // PAUSA: the strip's columns 4-35 (P A U S) and 12-19 (A), moved 4 right to centre it.
  uint8_t strip[8][56], out[8][56];
  for(int t = 0; t < 7; t++) {
    uint16_t w[16];
    for(int i = 0; i < 16; i++) w[i] = tg_read16(0x94F44B + (uint32_t) (t * 32 + i * 2));
    decode(w, g_tmp);
    for(int y = 0; y < 8; y++) memcpy(&strip[y][t * 8], g_tmp[y], 8);
  }
  memset(out, 0, sizeof out);
  for(int y = 0; y < 8; y++) {
    memcpy(&out[y][8], &strip[y][4], 32);
    memcpy(&out[y][40], &strip[y][12], 8);
  }
  for(int t = 0; t < 7; t++) {
    for(int y = 0; y < 8; y++) memcpy(g_tmp[y], &out[y][t * 8], 8);
    uint16_t w[16];
    encode(g_tmp, w);
    tg_port_vram_write((uint16_t) (0x2B70 + t * 16), w, 16);
  }
  // The A, over the E.
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) g_tmp[y][x] = kPauseA[y][x] == '.' ? 0 : (uint8_t) (kPauseA[y][x] - '0');
  uint16_t w[16];
  encode(g_tmp, w);
  tg_port_vram_write(0x3270, w, 16);
  // The map: each run of those tiles in the dashboard's map rows, by the line it shows.
  static const struct { uint16_t tile; const char* pt; } kLines[] = {
    {0x325, "L+R"}, {0x329, "PARA"}, {0x32D, "SAIR"},
  };
  static const char kLetters[] = "PRASL+I";
  static const uint16_t kTiles[] = {0x325, 0x326, 0x327, 0x328, 0x329, 0x32A, 0x32F};
  for(int row = 0; row < 32; row++) {
    uint16_t m[32];
    tg_port_vram_read((uint16_t) (0x7800 + row * 32), m, 32);
    bool changed = false;
    for(int x = 0; x < 32;) {
      if((m[x] & 0x3FF) < 0x324 || (m[x] & 0x3FF) > 0x32F) { x++; continue; }
      int end = x;
      while(end < 32 && (m[end] & 0x3FF) >= 0x324 && (m[end] & 0x3FF) <= 0x32F) end++;
      const char* pt = NULL;
      for(int i = x; i < end && !pt; i++)
        for(size_t k = 0; k < 3; k++)
          if((m[i] & 0x3FF) == kLines[k].tile) pt = kLines[k].pt;
      if(pt) {
        int n = (int) strlen(pt), at = x + (end - x - n) / 2;
        uint16_t hi = m[x] & 0xFC00;
        for(int i = x; i < end; i++) m[i] = (uint16_t) (hi | 0x324);
        for(int i = 0; i < n && at + i < end; i++)
          m[at + i] = (uint16_t) (hi | kTiles[strchr(kLetters, pt[i]) - kLetters]);
        changed = true;
      }
      x = end;
    }
    if(changed) tg_port_vram_write((uint16_t) (0x7800 + row * 32), m, 32);
  }
}

// ---- The race dashboard (BG1: map $7800, tiles from $0000) ----
// The place's suffix (ST/ND/RD/TH, 8 x 8 letters under the digits' bottom row) becomes a
// "º" over it, and "LAP" (letters on rows 4-11 of two cells) becomes "VOLTA", reaching two
// cells further left. The new letters, in the HUD letters' style, go to free tiles $35A-$360.
// The map is patched in VRAM after each vblank's updates (the place is written by the game).

static const char* const kHudArt2[7][8] = {
  {".11111..", "1133311.", "131.131.", "1133311.", ".11111..", "1111111.", "1222221.", "1111111."},  // º
  {"11111111", "13311331", "13311331", "11333311", ".112211.", "..1221..", "..1111..", "...111.."},  // V
  {".111111.", "11333311", "13311331", "13311331", "12211221", "11222211", ".1111111", "..11111."},  // O
  {"11111111", "13333331", "11133111", ".1133111", "..1221..", "..1221..", "..1111..", "...111.."},  // T
};
enum { kHudFirst = 0x35A };

static void hud_tiles(void) {
  for(int k = 0; k < 7; k++) {
    // k 0: º; 1-6: V, O, T as top and bottom halves (the letter on rows 4-11).
    memset(g_tmp, 0, sizeof g_tmp);
    const char* const* art = kHudArt2[k == 0 ? 0 : 1 + (k - 1) / 2];
    for(int y = 0; y < 8; y++) {
      int src = k == 0 ? y : ((k - 1) & 1) ? y + 4 : y - 4;
      if(src < 0 || src > 7) continue;
      for(int x = 0; x < 8; x++) g_tmp[y][x] = art[src][x] == '.' ? 0 : (uint8_t) (art[src][x] - '0');
    }
    uint16_t w[16], old[16];
    encode(g_tmp, w);
    uint16_t adr = (uint16_t) ((kHudFirst + k) * 16);
    tg_port_vram_read(adr, old, 16);
    if(memcmp(old, w, 32) != 0) tg_port_vram_write(adr, w, 16);
  }
}

// The leader's label on the dashboard's map, "1ST" (a 16 x 16 sprite, tile $C2): "1º". The
// suffix is the sprite's lower right tile and one column of the lower left one, left as they
// are unless the tile is the game's own.
static void map_first(void) {
  static const char* const kArt[8] = {
    ".1111...", "11aa11..", "1a11a1..", "1a11a1..", "11aa11..", "111111..", "1aaaa1..", "111111..",
  };
  uint16_t base = tg_port_obj_base(), w[16];
  uint16_t right = (uint16_t) (base + 0xD3 * 16), left = (uint16_t) (base + 0xD2 * 16);
  tg_port_vram_read(right, w, 16);
  uint32_t sum = 0;
  for(int i = 0; i < 16; i++) sum = sum * 31 + w[i];
  if(sum != 0x239b411dU) return;
  Px p;
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) p[y][x] = kArt[y][x] == '.' ? 0 : kArt[y][x] == 'a' ? 10 : 1;
  encode(p, w);
  tg_port_vram_write(right, w, 16);
  tg_port_vram_read(left, w, 16);
  for(int y = 0; y < 5; y++) {  // the S's edge, above the foot of the 1
    w[y] &= 0xFEFE;
    w[8 + y] &= 0xFEFE;
  }
  tg_port_vram_write(left, w, 16);
}

void tg2_lang_hud(void) {
  if(tg_port_lang != 1) return;
  hud_tiles();
  map_first();
  static uint16_t m[32][32];
  tg_port_vram_read(0x7800, &m[0][0], 32 * 32);
  bool changed[32] = {false};
  for(int r = 0; r < 32; r++)
    for(int c = 0; c < 31; c++) {
      uint16_t a = m[r][c] & 0x3FF, b = m[r][c + 1] & 0x3FF;
      uint16_t hi = m[r][c] & 0xFC00;
      bool suffix = (a == 0x2AB && b == 0x2AC) || (a == 0x2AD && b == 0x2AE) || (a == 0x2AF && b == 0x2AE) ||
                    (a == 0x2AC && b == 0x2B0);
      if(suffix) {
        m[r][c] = m[r][c + 1] = (uint16_t) (hi | 0x2A8);
        if(r > 0 && (m[r - 1][c] & 0x3FF) == 0x2A8) {
          m[r - 1][c] = (uint16_t) ((m[r - 1][c] & 0xFC00) | kHudFirst);
          changed[r - 1] = true;
        } else {
          m[r][c] = (uint16_t) (hi | kHudFirst);
        }
        changed[r] = true;
      }
      if(r < 31 && c >= 2 && c < 30 && a == 0x2CB && b == 0x2CC && (m[r][c + 2] & 0x3FF) == 0x2CD &&
         (m[r + 1][c] & 0x3FF) == 0x2D7) {
        bool room = true;
        for(int i = c - 2; i < c; i++)
          if((m[r][i] & 0x3FF) != 0x2A8 || (m[r + 1][i] & 0x3FF) != 0x2A8) room = false;
        // VOLTA from two cells left, or VLT in LAP's place.
        static const uint16_t kTop[5] = {kHudFirst + 1, kHudFirst + 3, 0x2CB, kHudFirst + 5, 0x2CC};
        static const uint16_t kBottom[5] = {kHudFirst + 2, kHudFirst + 4, 0x2D7, kHudFirst + 6, 0x2D8};
        static const int kShort[3] = {0, 2, 3};
        for(int i = 0; i < (room ? 5 : 3); i++) {
          int k = room ? i : kShort[i], at = room ? c - 2 + i : c + i;
          m[r][at] = (uint16_t) ((m[r][c] & 0xFC00) | kTop[k]);
          m[r + 1][at] = (uint16_t) ((m[r + 1][c] & 0xFC00) | kBottom[k]);
        }
        changed[r] = changed[r + 1] = true;
      }
    }
  for(int r = 0; r < 32; r++)
    if(changed[r]) tg_port_vram_write((uint16_t) (0x7800 + r * 32), m[r], 32);
}

// ---- The congratulations ($1F:E542 / $1F:E6EF) ----
// The words are on BG2 (map $0400, tiles from $1000): big slanted letters 13 rows high (a
// colour per row, 1-8, and the outline 9) and small upright ones (8 rows; yellow or blue).
// The big letters are taken from the three pictures ($9D:E75F, tiles $9D:B855), each
// straightened (a row moves a pixel right every two rows up) and split by its strokes.

enum { kBigH = 13, kStripW = 300, kStripX = 20 };

typedef struct {
  char c;
  uint8_t src;    // 0: the amateur level's map, 1: the champion's
  uint8_t y;      // the line's first row
  uint8_t minx;   // the letter's leftmost stroke, straightened (x - (12 - row) / 2)
} BigAt;

static const BigAt kBigAt[] = {
  {'C', 0, 21, 38}, {'O', 0, 21, 49}, {'N', 0, 21, 62}, {'G', 0, 21, 73}, {'R', 0, 21, 85},
  {'A', 0, 21, 96}, {'T', 0, 21, 107}, {'U', 0, 21, 116}, {'L', 0, 21, 127}, {'I', 0, 21, 154},
  {'S', 0, 21, 183}, {'!', 0, 21, 198},
  {'E', 0, 127, 87}, {'D', 0, 127, 126}, {'V', 0, 127, 154},
  {'Y', 1, 166, 61}, {'H', 1, 166, 162}, {'W', 1, 183, 73}, {'M', 1, 183, 134}, {'P', 1, 183, 150},
};

static Glyph g_big[128];
static bool g_big_ready;
static uint8_t g_strip[kBigH][kStripW];
static uint8_t g_owner[kBigH][kStripW];

// The line at y of the shadow's BG2, straightened, into g_strip; its strokes (colours 1-8,
// joined at corners) numbered in g_owner by their leftmost column + 1.
static void big_strip(int y) {
  memset(g_strip, 0, sizeof g_strip);
  memset(g_owner, 0, sizeof g_owner);
  for(int r = 0; r < kBigH; r++)
    for(int x = 0; x < 256; x++) {
      int X = x - (kBigH - 1 - r) / 2 + kStripX;
      if(X >= 0 && X < kStripW) g_strip[r][X] = bg_pixel(g_shadow, 0x0400, 0x1000, x, y + r);
    }
  static int stack[kBigH * kStripW];
  static uint8_t seen[kBigH][kStripW];
  memset(seen, 0, sizeof seen);
  for(int r = 0; r < kBigH; r++)
    for(int x = 0; x < kStripW; x++) {
      uint8_t v = g_strip[r][x];
      if(!v || v == 9 || seen[r][x]) continue;
      int n = 0, minx = x;
      stack[n++] = r * kStripW + x;
      seen[r][x] = 1;
      static int members[kBigH * kStripW];
      int nm = 0;
      while(n) {
        int p = stack[--n], pr = p / kStripW, px = p % kStripW;
        members[nm++] = p;
        if(px < minx) minx = px;
        for(int dr = -1; dr <= 1; dr++)
          for(int dx = -1; dx <= 1; dx++) {
            int qr = pr + dr, qx = px + dx;
            if(qr < 0 || qr >= kBigH || qx < 0 || qx >= kStripW || seen[qr][qx]) continue;
            uint8_t w = g_strip[qr][qx];
            if(!w || w == 9) continue;
            seen[qr][qx] = 1;
            stack[n++] = qr * kStripW + qx;
          }
      }
      int id = minx - kStripX + 1;
      for(int i = 0; i < nm; i++) g_owner[members[i] / kStripW][members[i] % kStripW] = (uint8_t) (id > 255 ? 255 : id);
    }
  // The outline (9) goes with the stroke above it, or the one on its left.
  for(int r = 0; r < kBigH; r++)
    for(int x = 0; x < kStripW; x++) {
      if(g_strip[r][x] != 9) continue;
      uint8_t o = 0;
      for(int k = 1; k <= 2 && !o && x - k >= 0; k++)
        if(g_strip[r][x - k] != 9) o = g_owner[r][x - k];
      if(!o && r > 0) o = g_owner[r - 1][x];
      if(!o && r > 0 && x > 0) o = g_owner[r - 1][x - 1];
      g_owner[r][x] = o;
    }
}

static void big_take(const BigAt* at) {
  Glyph* g = &g_big[(uint8_t) at->c];
  memset(g, 0, sizeof *g);
  int maxx = -1;
  for(int r = 0; r < kBigH; r++)
    for(int x = 0; x < kStripW; x++)
      if(g_owner[r][x] == at->minx + 1 && g_strip[r][x] != 9 && x - kStripX > maxx) maxx = x - kStripX;
  if(maxx < 0) return;
  g->w = (uint8_t) (maxx - at->minx + 1);
  for(int r = 0; r < kBigH; r++)
    for(int i = 0; i < 12; i++) {
      int x = at->minx + kStripX + i;
      if(x < kStripW && g_owner[r][x] == at->minx + 1) g->px[r][i] = g_strip[r][x];
    }
}

static void big_font(void) {
  if(g_big_ready) return;
  memset(g_big, 0, sizeof g_big);
  memset(g_shadow, 0, sizeof g_shadow);
  shadow_unpack(0x9DEE8F, 0x1000, 0, -1);
  shadow_unpack(0x9DB855, 0x2000, 0, -1);
  for(int src = 0; src < 2; src++) {
    shadow_unpack(0x9DE75F, 0x0400, src ? 0x2100 : 0x0800, 0x0700);
    int y = -1;
    for(size_t i = 0; i < sizeof kBigAt / sizeof kBigAt[0]; i++) {
      if(kBigAt[i].src != src) continue;
      if(kBigAt[i].y != y) big_strip(y = kBigAt[i].y);
      big_take(&kBigAt[i]);
    }
  }
  // B: P's bowl over D's.
  Glyph b = g_big['P'];
  for(int r = 6; r < kBigH; r++) memcpy(b.px[r], g_big['D'].px[r], 12);
  if(g_big['D'].w > b.w) b.w = g_big['D'].w;
  g_big['B'] = b;
  g_big_ready = true;
}

static const char* const kBigMarks[3][3] = {
  {".....88:", "....77:.", "...66:.."},   // acute
  {"...88:..", "..77:77:", ".66:..66:"},  // circumflex
  {"..88..7:", ".7:77:7:", ".6:.66:."},   // tilde
};

static int big_width(const char* s) {
  big_font();
  int w = 0;
  while(*s) {
    uint8_t c, a;
    s = tg2_lang_next(s, &c, &a);
    w += c == ' ' ? 12 : g_big[c & 0x7F].w + 2;
  }
  return w > 2 ? w - 2 : 0;
}

// Draws s straightened from X (the first row's left is X + 6), the letters' top at y.
static void big_draw(Canvas* c, int X, int y, const char* s, int pal) {
  big_font();
  while(*s) {
    uint8_t ch, a;
    s = tg2_lang_next(s, &ch, &a);
    if(ch == ' ') { X += 12; continue; }
    const Glyph* g = &g_big[ch & 0x7F];
    for(int r = 0; r < kBigH; r++)
      for(int i = 0; i < 12; i++)
        if(g->px[r][i]) canvas_dot(c, X + i + (kBigH - 1 - r) / 2, y + r, g->px[r][i], pal);
    if(a >= kAcute && a <= kTilde)
      for(int r = 0; r < 3; r++)
        for(int i = 0; kBigMarks[a - 1][r][i]; i++) {
          char m = kBigMarks[a - 1][r][i];
          int rr = r - 4;
          if(m != '.') canvas_dot(c, X + (g->w - 8) / 2 + i + (kBigH - 1 - rr) / 2, y + rr, m == ':' ? 9 : (uint8_t) (m - '0'), pal);
        }
    X += g->w + 2;
  }
}

// The small letters, as shapes: 1 the letter's colour, 2 its highlight.
static Glyph g_small[128];
static bool g_small_ready;

static void small_take(int src_off, int y, int x0, int x1, const char* en) {
  memset(g_shadow + 0x400, 0, 0x400 * 2);
  shadow_unpack(0x9DE75F, 0x0400, src_off, 0x0700);
  static const uint8_t kYellow[8] = {2, 2, 2, 2, 3, 4, 5, 8};
  int x = x0;
  for(const char* p = en; *p; p++) {
    if(*p == ' ') continue;
    while(x < x1) {  // the next letter's first column
      bool any = false;
      for(int r = 0; r < 8; r++) if(bg_pixel(g_shadow, 0x0400, 0x1000, x, y + r)) any = true;
      if(any) break;
      x++;
    }
    int start = x;
    for(;; x++) {
      bool any = false;
      for(int r = 0; r < 8; r++) if(bg_pixel(g_shadow, 0x0400, 0x1000, x, y + r)) any = true;
      if(!any || x >= x1) break;
    }
    Glyph* g = &g_small[(uint8_t) *p];
    if(g->w) continue;  // the first one found
    g->w = (uint8_t) (x - start);
    bool blue = false;  // blue letters have colour 9 (yellow ones 2-5, 7, 8)
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w && i < 12; i++)
        if(bg_pixel(g_shadow, 0x0400, 0x1000, start + i, y + r) == 9) blue = true;
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w && i < 12; i++) {
        uint8_t v = bg_pixel(g_shadow, 0x0400, 0x1000, start + i, y + r);
        if(!v) continue;
        bool base = blue ? (v == 9 || r == 7) : v == kYellow[r];
        g->px[r][i] = base ? 1 : 2;
      }
  }
}

static const char* const kSmallG[8] = {
  ".11111.", "1122211", "11...22", "11.....", "11.1111", "11...11", "2111112", ".22222.",
};

static void small_font(void) {
  if(g_small_ready) return;
  memset(g_small, 0, sizeof g_small);
  memset(g_shadow, 0, sizeof g_shadow);
  shadow_unpack(0x9DEE8F, 0x1000, 0, -1);
  shadow_unpack(0x9DB855, 0x2000, 0, -1);
  small_take(0x0800, 168, 90, 160, "NOW TRY");
  small_take(0x0800, 184, 50, 200, "PROFESSIONAL LEVEL");
  small_take(0x0F00, 200, 50, 200, "CHAMPIONSHIP LEVEL");
  Glyph* g = &g_small['G'];
  g->w = 7;
  for(int r = 0; r < 8; r++)
    for(int i = 0; i < 7; i++) g->px[r][i] = kSmallG[r][i] == '.' ? 0 : (uint8_t) (kSmallG[r][i] - '0');
  g_small_ready = true;
}

static int small_width(const char* s) {
  small_font();
  int w = 0;
  while(*s) {
    uint8_t c, a;
    s = tg2_lang_next(s, &c, &a);
    w += c == ' ' ? 8 : g_small[c & 0x7F].w + 1;
  }
  return w > 0 ? w - 1 : 0;
}

// s in the small letters from x at y; '|' switches between yellow and blue.
static void small_draw(Canvas* c, int x, int y, const char* s, bool blue, int pal) {
  small_font();
  while(*s) {
    uint8_t ch, a;
    s = tg2_lang_next(s, &ch, &a);
    if(ch == '|') { blue = !blue; continue; }
    if(ch == ' ') { x += 8; continue; }
    const Glyph* g = &g_small[ch & 0x7F];
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w; i++) {
        uint8_t v = g->px[r][i];
        if(!v) continue;
        uint8_t col = blue ? (v == 2 || r == 7 ? 7 : 9) : (v == 2 ? (r < 4 ? 7 : 8) : (uint8_t) (r == 7 ? 8 : (r < 4 ? 2 : 3 + (r - 4 > 2 ? 2 : r - 4))));
        canvas_dot(c, x + i, y + r, col, pal);
      }
    if(a == kAcute) {
      int mx = x + (g->w - 4) / 2;
      canvas_dot(c, mx + 2, y - 3, blue ? 9 : 2, pal);
      canvas_dot(c, mx + 3, y - 3, blue ? 9 : 2, pal);
      canvas_dot(c, mx + 1, y - 2, blue ? 9 : 2, pal);
      canvas_dot(c, mx + 2, y - 2, blue ? 9 : 2, pal);
    }
    x += g->w + 1;
  }
}

static int small_width_plain(const char* s) {
  char buf[64];
  int n = 0;
  for(; *s && n < 63; s++) if(*s != '|') buf[n++] = *s;
  buf[n] = 0;
  return small_width(buf);
}

// The palette of the cells with pixels in a canvas's rectangle (cells, in the map).
static int canvas_pal_at(const Canvas* c, int x0, int y0, int x1, int y1) {
  for(int y = y0; y < y1; y++)
    for(int x = x0; x < x1; x++)
      if(c->px[y][x]) return c->pal[y >> 3][x >> 3];
  return 0;
}

// level: 0 the amateur level's end, 1 professional, 2 the champion's.
void tg2_lang_ending(int level) {
  if(tg_port_lang != 1) return;
  g_next_tile = 0;
  // The title.
  Canvas* c = canvas_read(0x0400, 0x1000, 0, 1, 32, 4);
  int pal = canvas_pal_at(c, 0, 20, 256, 32);
  canvas_clear(c, 0, 13, 256, 32);
  const char* s = "PARABÉNS!!";
  big_draw(c, 128 - (big_width(s) + 6) / 2, 20, s, pal);
  canvas_write_reuse(c, 0x3B0, 0x400, 28);
  if(level == 2) {
    c = canvas_read(0x0400, 0x1000, 0, 19, 32, 6);  // rows 19-24: y 152-199
    pal = canvas_pal_at(c, 0, 14, 256, 26);
    canvas_clear(c, 0, 4, 256, 48);
    s = "VOCÊ É O";
    big_draw(c, 128 - (big_width(s) + 6) / 2, 14, s, pal);
    s = "NOVO CAMPEÃO";
    big_draw(c, 128 - (big_width(s) + 6) / 2, 31, s, pal);
    canvas_write_reuse(c, 0x3B0, 0x400, 28);
    return;
  }
  // GREAT DRIVE (rows 15-17 or 19-21), then the small lines under it.
  int row = level == 0 ? 15 : 19, top = level == 0 ? 7 : 6;
  c = canvas_read(0x0400, 0x1000, 0, row, 32, 3);
  pal = canvas_pal_at(c, 0, top, 256, top + kBigH);
  canvas_clear(c, 0, 4, 256, 24);
  s = "ÓTIMA CORRIDA";
  big_draw(c, 128 - (big_width(s) + 6) / 2, top, s, pal);
  canvas_write_reuse(c, 0x3B0, 0x400, 28);
  int line = level == 0 ? 21 : 23;
  c = canvas_read(0x0400, 0x1000, 0, line, 32, 3);
  pal = canvas_pal_at(c, 0, 0, 256, 24);
  canvas_clear(c, 0, 0, 256, 24);
  s = "AGORA TENTE O";
  small_draw(c, 128 - small_width(s) / 2, 0, s, false, pal);
  s = level == 0 ? "NÍVEL |PROFISSIONAL" : "NÍVEL |CAMPEONATO";
  small_draw(c, 128 - small_width_plain(s) / 2, 16, s, false, pal);
  canvas_write_reuse(c, 0x3B0, 0x400, 28);
}

// ---- The control type screen ($1F:8E11) ----
// The five types' pictures ($9D:93A4, unpacked at $7F:($60) + $984, $380 bytes each) label
// the pad's buttons in 7 x 8 letters across tiles ($9D:8B72, tile $100 at VRAM ($6A) +
// $1000). The labels are redrawn one letter to a tile, so the letters' tiles serve every
// type; the tiles come from the labels' old ones.

typedef struct {
  uint8_t type, r0, r1, c0, c1;  // the English: rows r0-r1, cells c0-c1
  uint8_t row, col;              // the Portuguese's first cell
  const char* pt;
} CtlLabel;

static const CtlLabel kCtlLabels[] = {
  {0, 1, 2, 12, 15, 2, 12, "REDUZ"}, {0, 1, 2, 18, 21, 2, 18, "SOBE"}, {0, 2, 2, 23, 27, 2, 23, "ACELERA"},
  {0, 5, 5, 8, 11, 5, 7, "ESQ."}, {0, 9, 9, 8, 12, 9, 8, "DIR."}, {0, 9, 9, 26, 30, 9, 26, "FREIO"},
  {1, 1, 2, 12, 15, 2, 12, "REDUZ"}, {1, 1, 2, 18, 21, 2, 18, "SOBE"}, {1, 2, 2, 23, 27, 2, 23, "ACELERA"},
  {1, 5, 5, 8, 11, 5, 7, "ESQ."}, {1, 9, 9, 8, 12, 9, 8, "DIR."}, {1, 6, 6, 26, 30, 6, 26, "FREIO"},
  {2, 2, 2, 12, 16, 2, 12, "FREIO"}, {2, 2, 2, 18, 22, 2, 18, "ACELERA"}, {2, 2, 3, 26, 29, 3, 26, "SOBE"},
  {2, 5, 6, 26, 29, 6, 26, "REDUZ"}, {2, 5, 5, 8, 11, 5, 7, "ESQ."}, {2, 9, 9, 8, 12, 9, 8, "DIR."},
  {3, 2, 2, 12, 15, 2, 12, "ESQ."}, {3, 2, 2, 17, 21, 2, 17, "FREIO"}, {3, 2, 2, 23, 27, 2, 23, "DIR."},
  {3, 5, 6, 8, 11, 5, 8, "SOBE"}, {3, 8, 9, 8, 11, 8, 7, "REDUZ"}, {3, 9, 9, 26, 30, 9, 26, "ACEL."},
  {4, 1, 1, 22, 26, 1, 22, "FREIO"}, {4, 3, 4, 26, 29, 3, 26, "REDUZ"}, {4, 6, 7, 26, 29, 7, 26, "SOBE"},
  {4, 5, 5, 8, 11, 5, 7, "ESQ."}, {4, 9, 9, 8, 12, 9, 8, "DIR."}, {4, 9, 9, 26, 30, 9, 26, "ACEL."},
};

static const struct { char c; const char* art[8]; } kCtlArt[] = {
  {'S', {".22222.", "2277777", "22.....", "722222.", ".777722", "44...44", "7444447", ".77777."}},
  {'Z', {"2222222", "7777722", "...227.", "..227..", ".227...", "447....", "4444444", "7777777"}},
  {'Q', {".22222.", "2277722", "22...22", "22...22", "22.2.22", "44.7444", "7444447", ".777777"}},
  {'.', {"..", "..", "..", "..", "..", "44", "44", "77"}},
};

static uint16_t g_ctl_maps, g_ctl_base;

static uint16_t ctl_entry(int type, int row, int col) {
  return ram16(0x10000u + (uint16_t) (g_ctl_maps + type * 0x380 + (row * 32 + col) * 2));
}

static void ctl_set(int type, int row, int col, uint16_t e) {
  ram16_set(0x10000u + (uint16_t) (g_ctl_maps + type * 0x380 + (row * 32 + col) * 2), e);
}

static void ctl_cell(uint16_t e, Px p) {
  uint16_t w[16];
  tg_port_vram_read((uint16_t) (g_ctl_base + (e & 0x3FF) * 16), w, 16);
  decode(w, g_tmp);
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) p[y][x] = g_tmp[e & 0x8000 ? 7 - y : y][e & 0x4000 ? 7 - x : x];
}

static Glyph g_ctl[128];

static void ctl_take(int type, int row, int x0, int x1, const char* en) {
  int x = x0;
  Px cells[32];
  for(int c = 0; c < 32; c++) ctl_cell(ctl_entry(type, row, c), cells[c]);
#define CPX(xx, yy) cells[(xx) >> 3][yy][(xx) & 7]
  for(const char* p = en; *p; p++) {
    if(*p == ' ') continue;
    while(x < x1) {
      bool any = false;
      for(int r = 0; r < 8; r++) if(CPX(x, r)) any = true;
      if(any) break;
      x++;
    }
    int start = x;
    for(; x < x1; x++) {
      bool any = false;
      for(int r = 0; r < 8; r++) if(CPX(x, r)) any = true;
      if(!any) break;
    }
    Glyph* g = &g_ctl[(uint8_t) *p];
    if(g->w) continue;
    g->w = (uint8_t) (x - start);
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w && i < 12; i++) g->px[r][i] = CPX(start + i, r);
  }
#undef CPX
}

void tg2_lang_control(uint16_t screens, uint16_t base) {
  if(tg_port_lang != 1) return;
  g_ctl_maps = (uint16_t) (screens + 0x0984);
  g_ctl_base = base;
  memset(g_ctl, 0, sizeof g_ctl);
  ctl_take(0, 1, 96, 176, "DOWN UP");
  ctl_take(0, 2, 96, 232, "GEAR GEAR ACCEL");
  ctl_take(3, 2, 96, 232, "LEFT BRAKE RIGHT");
  for(size_t k = 0; k < sizeof kCtlArt / sizeof kCtlArt[0]; k++) {
    Glyph* g = &g_ctl[(uint8_t) kCtlArt[k].c];
    g->w = (uint8_t) strlen(kCtlArt[k].art[0]);
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w; i++) g->px[r][i] = kCtlArt[k].art[r][i] == '.' ? 0 : (uint8_t) (kCtlArt[k].art[r][i] - '0');
  }
  // The cells the labels touch, and their new pixels.
  enum { kMax = 400 };
  static struct { uint8_t type, row, col; Px p; } cell[kMax];
  int n = 0;
  static bool hit[5][14][32];
  memset(hit, 0, sizeof hit);
  for(size_t k = 0; k < sizeof kCtlLabels / sizeof kCtlLabels[0]; k++) {
    const CtlLabel* l = &kCtlLabels[k];
    int len = 0;
    for(const char* p = l->pt; *p; p++) len++;
    for(int r = l->r0; r <= l->r1; r++)
      for(int c = l->c0; c <= l->c1; c++) hit[l->type][r][c] = true;
    for(int c = l->col; c < l->col + len && c < 32; c++) hit[l->type][l->row][c] = true;
  }
  for(int t = 0; t < 5; t++)
    for(int r = 0; r < 14; r++)
      for(int c = 0; c < 32; c++) {
        if(!hit[t][r][c] || n == kMax) continue;
        cell[n].type = (uint8_t) t; cell[n].row = (uint8_t) r; cell[n].col = (uint8_t) c;
        ctl_cell(ctl_entry(t, r, c), cell[n].p);
        for(int y = 0; y < 8; y++)
          for(int x = 0; x < 8; x++) if(cell[n].p[y][x] != 8) cell[n].p[y][x] = 0;  // the lines stay
        n++;
      }
  for(size_t k = 0; k < sizeof kCtlLabels / sizeof kCtlLabels[0]; k++) {
    const CtlLabel* l = &kCtlLabels[k];
    int c = l->col;
    for(const char* p = l->pt; *p; p++, c++) {
      const Glyph* g = &g_ctl[(uint8_t) *p];
      int off = g->w >= 7 ? 1 : (8 - g->w) / 2;
      for(int i = 0; i < n; i++) {
        if(cell[i].type != l->type || cell[i].row != l->row || cell[i].col != c) continue;
        for(int y = 0; y < 8; y++)
          for(int x = 0; x < g->w && x + off < 8; x++) if(g->px[y][x]) cell[i].p[y][x + off] = g->px[y][x];
      }
    }
  }
  // The tiles only those cells used.
  static uint16_t pool[kMax];
  int npool = 0;
  for(int i = 0; i < n; i++) {
    uint16_t t = ctl_entry(cell[i].type, cell[i].row, cell[i].col) & 0x3FF;
    if(t == 0x100) continue;
    bool mine = true;
    for(int k = 0; k < npool && mine; k++) if(pool[k] == t) mine = false;
    for(int ty = 0; ty < 5 && mine; ty++)
      for(int r = 0; r < 14 && mine; r++)
        for(int c = 0; c < 32 && mine; c++)
          if(!hit[ty][r][c] && (ctl_entry(ty, r, c) & 0x3FF) == t) mine = false;
    if(mine) pool[npool++] = t;
  }
  static uint16_t made[kMax][16], made_tile[kMax];
  int nmade = 0, used = 0;
  for(int i = 0; i < n; i++) {
    uint16_t old = ctl_entry(cell[i].type, cell[i].row, cell[i].col);
    bool blank = true;
    for(int y = 0; y < 8; y++)
      for(int x = 0; x < 8; x++) if(cell[i].p[y][x]) blank = false;
    uint16_t e;
    if(blank) {
      e = (uint16_t) ((old & 0x3C00) | 0x100);
    } else {
      uint16_t w[16];
      encode(cell[i].p, w);
      int k = 0;
      while(k < nmade && memcmp(made[k], w, 32) != 0) k++;
      if(k == nmade) {
        if(used == npool) continue;  // out of tiles: the cell stays as it was
        memcpy(made[k], w, 32);
        made_tile[k] = pool[used++];
        nmade++;
        tg_port_vram_write((uint16_t) (g_ctl_base + made_tile[k] * 16), w, 16);
      }
      e = (uint16_t) ((old & 0x3C00) | made_tile[k]);
    }
    ctl_set(cell[i].type, cell[i].row, cell[i].col, e);
  }
}

// ---- Two more words in pictures ----
// Letters cut from a canvas: the columns from x0 holding a letter pixel (not 0, not one of
// the background's colours bg1 / bg2) make one letter each, in the order of en (spaces
// skipped).
static Glyph g_pic[128];

static bool pic_is_letter(uint8_t v, uint8_t bg1, uint8_t bg2) { return v != 0 && v != bg1 && v != bg2; }

static void pic_take(const Canvas* c, int x0, int x1, int y, int h, const char* en, uint8_t bg1, uint8_t bg2) {
  int x = x0;
  for(const char* p = en; *p; p++) {
    if(*p == ' ') continue;
    bool any;
    for(; x < x1; x++) {
      any = false;
      for(int r = 0; r < h; r++) if(pic_is_letter(c->px[y + r][x], bg1, bg2)) any = true;
      if(any) break;
    }
    int start = x;
    for(; x < x1; x++) {
      any = false;
      for(int r = 0; r < h; r++) if(pic_is_letter(c->px[y + r][x], bg1, bg2)) any = true;
      if(!any) break;
    }
    Glyph* g = &g_pic[(uint8_t) *p];
    if(g->w) continue;
    g->w = (uint8_t) (x - start > 12 ? 12 : x - start);
    for(int r = 0; r < h; r++)
      for(int i = 0; i < g->w; i++) {
        uint8_t v = c->px[y + r][start + i];
        g->px[r][i] = pic_is_letter(v, bg1, bg2) ? v : 0;
      }
  }
}

// Race info ($1F:B265): WEATHER over the weather picture and TIME over
// the clock, 16 rows tall on a band of colours $E (rows 1-9) and $F (10-15), BG0 cells
// 16-28 of rows 18-19. Becomes CLIMA / HORA; C, L and O are made from A and E.
void tg2_lang_raceinfo(void) {
  if(tg_port_lang != 1) return;
  Canvas* c = canvas_read(0x0000, 0x1000, 0, 18, 32, 2);
  memset(g_pic, 0, sizeof g_pic);
  pic_take(c, 128, 232, 0, 16, "WEATHER TIME", 0xE, 0xF);
  Glyph* a = &g_pic['A'];
  Glyph* e = &g_pic['E'];
  if(!a->w || !e->w || !g_pic['M'].w || !g_pic['R'].w || !g_pic['H'].w || !g_pic['I'].w) return;
  Glyph l = *e, o = *a, cc;
  for(int r = 0; r < 14; r++)
    for(int i = 2; i < l.w; i++) l.px[r][i] = 0;  // L: E's stem and foot
  l.w = e->w;
  for(int r = 2; r < 14; r++)
    for(int i = 2; i < o.w - 2; i++) o.px[r][i] = 0;  // O: A without its bar...
  for(int r = 14; r < 16; r++)
    for(int i = 0; i < o.w && i < e->w; i++) o.px[r][i] = e->px[r][i];  // ...on E's foot
  o.px[15][0] = o.px[15][o.w - 1] = 0;
  cc = o;
  for(int r = 4; r < 12; r++) cc.px[r][cc.w - 2] = cc.px[r][cc.w - 1] = 0;
  g_pic['L'] = l;
  g_pic['O'] = o;
  g_pic['C'] = cc;
  canvas_clear(c, 128, 0, 232, 16);
  const char* words[2] = {"CLIMA", "HORA"};
  const int centre[2] = {161, 213};
  for(int k = 0; k < 2; k++) {
    int wd = -1;
    for(const char* p = words[k]; *p; p++) wd += g_pic[(uint8_t) *p].w + 1;
    int x = centre[k] - wd / 2;
    for(int y = 1; y < 16; y++)
      for(int i = x; i < x + wd; i++) canvas_dot(c, i, y, y < 10 ? 0xE : 0xF, -1);
    for(const char* p = words[k]; *p; p++) {
      const Glyph* g = &g_pic[(uint8_t) *p];
      for(int r = 0; r < 16; r++)
        for(int i = 0; i < g->w; i++) if(g->px[r][i]) canvas_dot(c, x + i, r, g->px[r][i], -1);
      x += g->w + 1;
    }
  }
  g_next_tile = 0x400;
  canvas_write_reuse(c, 0x400, 0x400, 32);
}

// The shop ($1F:A629): "Money" in a small two-tone font, BG0 row 11, cells 9-13 (x 72 on,
// palette 3); the sum follows at x 121. The shop keeps two copies of its screens (maps
// $4000 and $0000), each sending its map again from $7F, and no tile is surely free in
// both, so the word must fit the five cells: "Saldo" (the balance), not the 7 cells of
// "Dinheiro". o is cut from the picture; S, a, l and d are drawn here.
static const struct { char c; const char* art[8]; } kShopArt[] = {
  {'S', {".22222.", "2277722", "22...77", "722222.", ".777722", "44...44", "7444447", ".77777."}},
  {'a', {".......", ".22222.", ".777722", ".222222", "2277722", "44...44", "7444444", ".777777"}},
  {'l', {"22", "22", "22", "22", "22", "44", "44", "77"}},
  {'d', {".....22", ".222222", "2277722", "22...22", "22...22", "44...44", "7444444", ".777777"}},
};

void tg2_lang_shop(uint16_t map, uint16_t base) {
  if(tg_port_lang != 1) return;
  Canvas* c = canvas_read(map, base, 0, 11, 32, 1);
  memset(g_pic, 0, sizeof g_pic);
  pic_take(c, 72, 112, 0, 8, "Money", 0, 0);
  if(g_pic['M'].w != 7 || g_pic['o'].w != 7 || g_pic['y'].w != 7) return;  // not the shop's "Money"
  for(size_t k = 0; k < sizeof kShopArt / sizeof kShopArt[0]; k++) {
    Glyph* g = &g_pic[(uint8_t) kShopArt[k].c];
    g->w = (uint8_t) strlen(kShopArt[k].art[0]);
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w; i++) g->px[r][i] = kShopArt[k].art[r][i] == '.' ? 0 : (uint8_t) (kShopArt[k].art[r][i] - '0');
  }
  int pal = c->pal[0][9];
  canvas_clear(c, 72, 0, 112, 8);
  int x = 75;
  for(const char* p = "Saldo"; *p; p++) {
    const Glyph* g = &g_pic[(uint8_t) *p];
    for(int r = 0; r < 8; r++)
      for(int i = 0; i < g->w; i++) if(g->px[r][i]) canvas_dot(c, x + i, r, g->px[r][i], pal);
    x += g->w + 1;
  }
  // The five cells keep their own tiles (so the map sent again from $7F still fits).
  g_next_tile = 0x400;
  canvas_write_reuse(c, 0x400, 0x400, 32);
}
