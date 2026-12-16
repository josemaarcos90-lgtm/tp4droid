// Game language (an enhancement, Top Gear): the menus' English text in Portuguese.
//
// The ROM isn't changed (its hash identifies the game for RetroAchievements): each string
// keeps its place in the ROM's text lists, and the menu text routines (menu_text.c) draw
// the translation found here for the string's address instead, moved to keep its alignment.
//
// The fonts have no accented letters, and their capitals fill the whole tile, so an accent
// goes in the tile above the letter (a cedilla in the tile below), drawn into tiles the
// menus leave unused. The rows of menu text are spaced, so those cells are blank; when one
// isn't, the letter is drawn without its accent rather than over something else.

#include "port.h"

#include <string.h>

uint8_t tg_port_lang;

enum { kAccentNone, kAcute, kCircumflex, kTilde, kCedilla };

// Small font (8 x 8, 4 bits, colours 1 and its shadow 6), BG1 tiles $40-$43, which are also
// sprite tiles $140-$143 on the course preview (its sprite text uses the small font).
// The accents sit at the bottom of their tile, just over the letter below; the cedilla at
// the top of its tile, under the letter above.
static const char* const kSmall[4][8] = {
  {"........", "........", "........", "........", "......11", ".....116", "....116.", "........"},
  {"........", "........", "........", "........", ".....11.", "....1661", "...16..1", "........"},
  {"........", "........", "........", "........", "...11..1", "..1661161", "..1..66.", "........"},
  {"....11..", ".....16.", "...116..", "........", "........", "........", "........", "........"},
};
enum { kSmallTile = 0x40 };

// Big font (16 x 16 in four tiles, colours 8-F with the shadow 2): the accents are two
// tiles wide, in BG1 tiles $2A0-$2A7 (unused by every menu screen).
static const char* const kBig[4][8] = {
  {"................", "................", "................", "................", "........ffff....", "......ffff2.....", ".......2222.....", "................"},
  {"................", "................", "................", "................", "......ffff2.....", "....ff22.2ff2...", ".....22....22...", "................"},
  {"................", "................", "................", "................", "...ffff2.ff2....", "..ff2.2ffff2....", "...22...2222....", "................"},
  {".....fff2.......", "......fff2......", "....fff22.......", ".....222........", "................", "................", "................", "................"},
};
enum { kBigTile = 0x2A0 };

static int hexval(char c) { return c == '.' ? 0 : c >= 'a' ? c - 'a' + 10 : c - '0'; }

// One 8 x 8 tile, 4 bits a pixel, from rows of pixel values; x0: the first column used.
static void make_tile(uint16_t out[16], const char* const rows[8], int x0) {
  for(int y = 0; y < 8; y++) {
    uint8_t p[4] = {0, 0, 0, 0};
    for(int x = 0; x < 8; x++) {
      const char* row = rows[y];
      int v = (int) strlen(row) > x0 + x ? hexval(row[x0 + x]) : 0;
      for(int b = 0; b < 4; b++) if(v >> b & 1) p[b] |= (uint8_t) (0x80 >> x);
    }
    out[y] = (uint16_t) (p[0] | p[1] << 8);
    out[8 + y] = (uint16_t) (p[2] | p[3] << 8);
  }
}

// The accent tiles into VRAM (BG1's characters start at word $1000): they're drawn after
// a menu screen's graphics have loaded, so the tiles are written each time they're used.
static void upload(void) {
  uint16_t t[16];
  for(int k = 0; k < 4; k++) {
    make_tile(t, kSmall[k], 0);
    tg_port_vram_write((uint16_t) (0x1000 + (kSmallTile + k) * 16), t, 16);
    for(int h = 0; h < 2; h++) {
      make_tile(t, kBig[k], h * 8);
      tg_port_vram_write((uint16_t) (0x1000 + (kBigTile + k * 2 + h) * 16), t, 16);
    }
  }
}

// ---- Letters with the accent inside ------------------------------------------------------
// For when the cell above (or below) is taken: the capital squashed by dropping rows that
// repeat, and the accent in the rows freed. Made from the letters in VRAM, so they match.

enum { kSmallInside = 0x44, kBigInside = 0x2A8 };  // 12 letters each, in kInside's order
static const struct { char base; uint8_t accent; } kInside[12] = {
  {'A', kAcute}, {'A', kCircumflex}, {'A', kTilde}, {'E', kAcute}, {'E', kCircumflex}, {'I', kAcute},
  {'O', kAcute}, {'O', kCircumflex}, {'O', kTilde}, {'U', kAcute}, {'C', kCedilla}, {'A', kAccentNone},
};

// The accents of the squashed big letters: two rows over the letter (the cedilla three under).
static const char* const kBigInsideArt[4][3] = {
  {"........ffff....", "......ffff2.....", ".......2222....."},
  {"......ffff2.....", "....ff22.2ff2...", ".....22....22..."},
  {"...ffff2.ff2....", "..ff2.2ffff2....", "...22...2222...."},
  {".....fff2.......", "......fff2......", "....fff22......."},
};

static uint8_t g_px[16][16];

static void read_tile(uint16_t tile, int ox, int oy) {
  uint16_t w[16];
  tg_port_vram_read((uint16_t) (0x1000 + tile * 16), w, 16);
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int b = 7 - x;
      g_px[oy + y][ox + x] = (uint8_t) ((w[y] >> b & 1) | (w[y] >> (b + 8) & 1) << 1 | (w[8 + y] >> b & 1) << 2 | (w[8 + y] >> (b + 8) & 1) << 3);
    }
}

static void write_tile(uint16_t tile, int ox, int oy) {
  uint16_t w[16] = {0};
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int v = g_px[oy + y][ox + x], b = 7 - x;
      w[y] |= (uint16_t) ((v & 1) << b | (v >> 1 & 1) << (b + 8));
      w[8 + y] |= (uint16_t) ((v >> 2 & 1) << b | (v >> 3 & 1) << (b + 8));
    }
  tg_port_vram_write((uint16_t) (0x1000 + tile * 16), w, 16);
}

// Rows of the letter (n of them) moved to start at row top, keeping the rows listed.
static void keep_rows(const int* rows, int n, int top, int size) {
  uint8_t copy[16][16];
  memcpy(copy, g_px, sizeof(copy));
  memset(g_px, 0, sizeof(g_px));
  for(int i = 0; i < n && top + i < size; i++) memcpy(g_px[top + i], copy[rows[i]], 16);
}

static void accent_rows(const char* const art[8], int from, int to, int count, int dx) {
  for(int i = 0; i < count; i++) {
    const char* row = art[from + i];
    for(int x = 0; x < 16 && row[x]; x++)
      if(row[x] != '.' && x + dx >= 0 && x + dx < 16) g_px[to + i][x + dx] = (uint8_t) hexval(row[x]);
  }
}

static uint16_t big_letter(uint8_t c) { return (uint16_t) (tg_read8(0x0DC5BB + (uint32_t) (c - 0x40)) + 0x80); }

static void make_inside(void) {
  for(int k = 0; k < 11; k++) {
    uint8_t a = kInside[k].accent;
    // Small: one row for the accent (two dots for ^, a bar for ~), a row of the body gone.
    memset(g_px, 0, sizeof(g_px));
    read_tile((uint16_t) (kInside[k].base - 'A' + 1), 0, 0);
    if(a == kCedilla) {
      for(int x = 0; x < 8; x++) g_px[7][x] = 0;
      g_px[7][3] = 1;
      g_px[7][4] = 6;
    } else {
      // Drop a row that repeats the one above it (a stem, not a bar), else row 3.
      int drop = 3;
      for(int y = 1; y < 6; y++)
        if(memcmp(g_px[y], g_px[y + 1], 8) == 0) { drop = y + 1; break; }
      int rows[7], n = 0;
      for(int y = 0; y < 8; y++) if(y != drop) rows[n++] = y;
      keep_rows(rows, 7, 1, 8);
      int l = 8, r = -1;
      for(int x = 0; x < 8; x++) if(g_px[1][x] == 1) { if(x < l) l = x; r = x; }
      int cx = r >= 0 ? (l + r) / 2 : 4;
      if(a == kAcute) { g_px[0][cx] = 1; g_px[0][cx + 1 < 8 ? cx + 1 : 7] = 6; }
      if(a == kCircumflex) { if(cx > 0) g_px[0][cx - 1] = 1; if(cx + 1 < 8) g_px[0][cx + 1] = 1; }
      if(a == kTilde) for(int x = cx - 1; x <= cx + 2; x++) if(x >= 0 && x < 8) g_px[0][x] = 1;
    }
    write_tile((uint16_t) (kSmallInside + k), 0, 0);
    // Big: three rows of accent, three repeated rows of the gradient dropped.
    memset(g_px, 0, sizeof(g_px));
    uint16_t t = big_letter((uint8_t) kInside[k].base);
    read_tile(t, 0, 0);
    read_tile((uint16_t) (t + 1), 8, 0);
    read_tile((uint16_t) (t + 0x10), 0, 8);
    read_tile((uint16_t) (t + 0x11), 8, 8);
    static const int rows[13] = {0, 1, 2, 4, 5, 6, 8, 10, 11, 12, 13, 14, 15};
    if(a == kCedilla) {
      keep_rows(rows, 13, 0, 16);
      accent_rows(kBigInsideArt[3], 0, 13, 3, 0);
    } else {
      keep_rows(rows, 13, 3, 16);  // two rows of accent and its shadow
      accent_rows(kBigInsideArt[a - 1], 0, 0, 3, 0);
    }
    uint16_t o = (uint16_t) (kBigInside + (k / 8) * 0x20 + (k % 8) * 2);
    write_tile(o, 0, 0);
    write_tile((uint16_t) (o + 1), 8, 0);
    write_tile((uint16_t) (o + 0x10), 0, 8);
    write_tile((uint16_t) (o + 0x11), 8, 8);
  }
}

static int inside_index(uint8_t c, uint8_t accent) {
  for(int k = 0; k < 11; k++) if(kInside[k].base == c && kInside[k].accent == accent) return k;
  return -1;
}

// The squashed letter's tile, small font (0: none).
uint16_t tg_lang_small_inside(uint8_t c, uint8_t accent) {
  int k = inside_index(c, accent);
  if(k < 0) return 0;
  make_inside();
  return (uint16_t) (kSmallInside + k);
}

// The squashed letter's top left tile, big font (0: none).
uint16_t tg_lang_big_inside(uint8_t c, uint8_t accent) {
  int k = inside_index(c, accent);
  if(k < 0) return 0;
  make_inside();
  return (uint16_t) (kBigInside + (k / 8) * 0x20 + (k % 8) * 2);
}

// ---- Text ----------------------------------------------------------------------------------

// The translations, by the address in bank $0F where the English string's characters start.
// align: how the new text sits where the old one was (0 left, 1 centred, 2 right).
typedef struct LangText {
  uint16_t addr;
  uint8_t align;
  const char* pt;
} LangText;

static const LangText kTexts[] = {
  // Options (big font)
  {0xA6B3, 0, "1 JOGADOR"},
  {0xA6BF, 0, "DIFICULDADE"},
  {0xA6CD, 0, "PAÍS"},
  {0xA6D7, 0, "JOGAR"},
  {0xA6E3, 1, "OPÇÕES"},
  {0xA6ED, 0, "UNIDADE MPH"},
  {0xA70B, 0, "UNIDADE KMH"},
  {0xA6FD, 0, "2 JOGADORES"},
  // Skill level
  {0xA735, 0, "DIFICULDADE"},
  {0xA743, 0, "AMADOR"},
  {0xA74D, 0, "PROFISSIONAL"},
  {0xA75C, 0, "CAMPEONATO"},
  // Name entry and password (the letter grids stay; END is a choice of the same width)
  {0xA785, 1, "SEU NOME"},
  {0xA7CA, 0, "Y Z 3 4 FIM"},
  {0xA9E2, 1, "SENHA"},
  {0xAA25, 0, "Y Z 3 4 FIM"},
  // Gear, controls, car
  {0xA7E2, 1, "CÂMBIO"},
  {0xB0F2, 1, "CONTROLES"},
  {0xB103, 0, "TIPO A B C D"},
  {0xA8D6, 1, "CARRO"},
  // Countries
  {0xA962, 1, "PAÍS"},
  {0xA96C, 0, "EUA"},
  {0xA972, 0, "AM DO SUL"},
  {0xA97E, 0, "JAPÃO"},
  {0xA986, 0, "ALEMANHA"},
  {0xA990, 0, "NÓRDICOS"},
  {0xA99E, 0, "FRANÇA"},
  {0xA9A7, 0, "ITÁLIA"},
  {0xA9AF, 0, "REINO UNIDO"},
  // Player setup (2 players)
  {0xAC44, 1, "JOGADORES"},
  {0xAC53, 1, "JOGADOR 1"},
  {0xAC5E, 1, "JOGADOR 2"},
  {0xAC69, 1, "SAIR"},
  // Controller pictures (small font)
  {0xB0C3, 1, "FREIO"}, {0xB0CB, 1, "MARCHAS"}, {0xB0D3, 1, "ACELERA"}, {0xB0E3, 1, "ESQ  DIR"},
  {0xB11C, 1, "NITRO"}, {0xB124, 1, "SOBE"}, {0xB129, 1, "MARCHA"}, {0xB130, 1, "ACELERA"},
  {0xB138, 1, "FREIO"}, {0xB140, 1, "ESQ  DIR"}, {0xB14D, 1, "DESCE MARCHA"},
  {0xB15B, 1, "DESCE MARCHA"}, {0xB167, 1, "SOBE"}, {0xB16C, 1, "MARCHA"}, {0xB173, 1, "FREIO"},
  {0xB17B, 1, "ACELERA"}, {0xB18B, 1, "ESQ  DIR"},
  {0xB19A, 1, "MARCHAS"}, {0xB1A2, 1, "FREIO"}, {0xB1B2, 1, "ACELERA"}, {0xB1BA, 1, "ESQ  DIR"},
  // The car's figures (the numbers of the other cars are drawn over them)
  // (four lines in a row: no room for accents above, so words without them)
  {0xA870, 0, "VEL MÁXIMA     147 MPH"},
  {0xA889, 0, "0 A 60 MPH     5=9 SEG"},  // KMH: menu_leaves.c
  {0xA8A2, 0, "ESTABILIDADE     BAIXA"},
  {0xA8BB, 0, "CONSUMO           ALTO"},
  {0xAA44, 2, "  ALTA"}, {0xAA4B, 2, " BAIXO"},
  {0xAACE, 2, " BAIXA"}, {0xAAD5, 2, "NORMAL"},
  {0xAB5C, 2, "NORMAL"}, {0xAB63, 2, "NORMAL"},
  // Course preview
  {0xABEB, 1, "LOCAL"},
  {0xABF6, 1, "DADOS"},
  {0xAC03, 1, "DISTÂNCIA"},
  {0xAC0E, 1, "RECORDE"},
  {0xAC1B, 1, "VOLTAS"},
  {0xAC22, 1, "PISTA"},
  // Courses (sprites on the preview)
  {0xACA1, 1, "E=U=A"}, {0xACBD, 1, "E=U=A"}, {0xACC9, 1, "NOVA YORK"}, {0xACD6, 1, "E=U=A"},
  {0xACF4, 1, "E=U=A"}, {0xAD08, 1, "BRASIL"}, {0xAD42, 1, "MÉXICO"}, {0xAD4F, 1, "AMAZÔNIA"},
  {0xAD5F, 1, "BRASIL"}, {0xAD6C, 1, "TÓQUIO"}, {0xAD76, 1, "JAPÃO"}, {0xAD90, 1, "JAPÃO"},
  {0xADA9, 1, "JAPÃO"}, {0xADB5, 1, "QUIOTO"}, {0xADBF, 1, "JAPÃO"}, {0xADCB, 1, "MUNIQUE"},
  {0xADD6, 1, "ALEMANHA"}, {0xADE4, 1, "COLÔNIA"}, {0xADF0, 1, "ALEMANHA"},
  {0xADFE, 1, "FLORESTA NEGRA"}, {0xAE0F, 1, "ALEMANHA"}, {0xAE2B, 1, "ALEMANHA"},
  {0xAE39, 1, "ESTOCOLMO"}, {0xAE47, 1, "SUÉCIA"}, {0xAE54, 1, "COPENHAGUE"},
  {0xAE63, 1, "DINAMARCA"}, {0xAE7E, 1, "FINLÂNDIA"}, {0xAE95, 1, "NORUEGA"},
  {0xAEAC, 1, "FRANÇA"}, {0xAEC2, 1, "FRANÇA"}, {0xAEDC, 1, "FRANÇA"}, {0xAEE9, 1, "MÔNACO"},
  {0xAEF4, 1, "MÔNACO"}, {0xAF0A, 1, "ITÁLIA"}, {0xAF16, 1, "ROMA"}, {0xAF1F, 1, "ITÁLIA"},
  {0xAF2B, 1, "SICÍLIA"}, {0xAF36, 1, "ITÁLIA"}, {0xAF42, 1, "FLORENÇA"}, {0xAF4F, 1, "ITÁLIA"},
  {0xAF5B, 1, "LONDRES"}, {0xAF66, 1, "INGLATERRA"}, {0xAF82, 1, "INGLATERRA"},
  {0xAF90, 1, "LAGO NESS"}, {0xAF9E, 1, "ESCÓCIA"}, {0xAFBC, 1, "INGLATERRA"},
  // Title and credits
  {0xAFFB, 1, "APERTE START"},
  {0xB026, 1, "APRESENTA"},
  {0xB033, 0, "PROGRAMAÇÃO"},
  {0xB074, 0, "GRÁFICOS"},
  {0xB08B, 0, "MÚSICA"},
  // After a race
  {0xB4A3, 1, "RESULTADOS"},
  {0xB491, 1, "RANKING MUNDIAL"},
  {0xB484, 2, "SENHA"},
  {0xB4BC, 1, "JOGADOR 1"},
  {0xB4C9, 1, "JOGADOR 2"},
  {0xB1C9, 1, "PARABÉNS"},
  {0xB1DB, 1, "VOCÊ SE CLASSIFICOU PARA O"},
  {0xB1F8, 1, "PRÓXIMO PAÍS"},
  {0xB204, 1, "QUE PENA"},
  {0xB20C, 1, "VOCÊ NÃO SE CLASSIFICOU"},
  {0xB228, 1, "PARA O PRÓXIMO PAÍS"},
  {0xB23D, 1, "QUE PENA"},
  {0xB245, 1, "VOCÊ NÃO SE CLASSIFICOU"},
  {0xB261, 1, "PARA A PRÓXIMA CORRIDA"},
  {0xB273, 1, "PARABÉNS"},
  {0xB285, 1, "VOCÊ COMPLETOU O TOP GEAR"},
  {0xB2A0, 1, "MAS CONSEGUE VENCER NO"},
  {0xB2B5, 1, "MODO PROFISSIONAL"},
  {0xB2CC, 1, "MAS CONSEGUE VENCER NO"},
  {0xB2E1, 1, "MODO CAMPEONATO"},
};

// Strings the game builds in work RAM, by their English text: the players' default names
// (the same length, as the name entry's cursor follows the name).
static const struct { const char* en; uint8_t align; const char* pt; } kRamTexts[] = {
  {"PLAYER 1", 0, "PILOTO 1"},
  {"PLAYER 2", 0, "PILOTO 2"},
};

const char* tg_lang_text_ram(const char* en, uint8_t* align) {
  if(tg_port_lang != 1 || !*en) return NULL;
  for(size_t i = 0; i < sizeof(kRamTexts) / sizeof(kRamTexts[0]); i++) {
    if(strcmp(kRamTexts[i].en, en) == 0) {
      *align = kRamTexts[i].align;
      return kRamTexts[i].pt;
    }
  }
  return NULL;
}

const char* tg_lang_text(uint16_t addr, uint8_t* align) {
  if(tg_port_lang != 1) return NULL;
  for(size_t i = 0; i < sizeof(kTexts) / sizeof(kTexts[0]); i++) {
    if(kTexts[i].addr == addr) {
      *align = kTexts[i].align;
      return kTexts[i].pt;
    }
  }
  return NULL;
}

// The next letter of a UTF-8 string, as the unaccented capital and its accent.
const char* tg_lang_next(const char* s, uint8_t* c, uint8_t* accent) {
  static const struct { const char* utf8; char base; uint8_t accent; } kAccents[] = {
    {"Á", 'A', kAcute}, {"Â", 'A', kCircumflex}, {"Ã", 'A', kTilde}, {"À", 'A', kAcute},
    {"É", 'E', kAcute}, {"Ê", 'E', kCircumflex}, {"Í", 'I', kAcute}, {"Ó", 'O', kAcute},
    {"Ô", 'O', kCircumflex}, {"Õ", 'O', kTilde}, {"Ú", 'U', kAcute}, {"Ç", 'C', kCedilla},
  };
  *accent = kAccentNone;
  if((uint8_t) *s < 0x80) {
    *c = (uint8_t) *s;
    return s + 1;
  }
  for(size_t i = 0; i < sizeof(kAccents) / sizeof(kAccents[0]); i++) {
    size_t n = strlen(kAccents[i].utf8);
    if(strncmp(s, kAccents[i].utf8, n) == 0) {
      *c = (uint8_t) kAccents[i].base;
      *accent = kAccents[i].accent;
      return s + n;
    }
  }
  *c = ' ';
  s++;
  while(((uint8_t) *s & 0xC0) == 0x80) s++;
  return s;
}

int tg_lang_length(const char* s) {
  int n = 0;
  uint8_t c, a;
  while(*s) {
    s = tg_lang_next(s, &c, &a);
    n++;
  }
  return n;
}

// The accent's tile for a letter of the small font (0: none), and where: -1 above, 1 below.
uint16_t tg_lang_small_accent(uint8_t accent, int* where) {
  if(accent == kAccentNone) return 0;
  upload();
  *where = accent == kCedilla ? 1 : -1;
  return (uint16_t) (kSmallTile + accent - 1);
}

// The same for the big font: the left tile of the two over the letter (the right one
// follows). None for the cedilla, which goes inside the letter.
uint16_t tg_lang_big_accent(uint8_t accent, int* where) {
  if(accent == kAccentNone || accent == kCedilla) return 0;
  upload();
  *where = accent == kCedilla ? 1 : -1;
  return (uint16_t) (kBigTile + (accent - 1) * 2);
}

// Where a translation starts, from the English string's column and length, by its alignment.
int tg_lang_column(int col, int old_len, int new_len, uint8_t align, int width) {
  int c = align == 1 ? col + (old_len - new_len) * width / 2 : align == 2 ? col + (old_len - new_len) * width : col;
  return c < 0 ? 0 : c;
}

// ---- Race messages -------------------------------------------------------------------------
// By the message numbers of bank $06 (player 2's are $3F on, the pit arrows $7E-$81).
// '<' and '>' are the font's arrows; "º" alone: a position, the ordinal sign for its suffix.
// At most 8 different letters each.

const char* tg_lang_race_text(uint16_t id) {
  if(tg_port_lang != 1) return NULL;
  static const char* const kLapsLeft[8] = {
    "FALTAM 2 VOLTAS", "FALTAM 3 VOLTAS", "FALTAM 4 VOLTAS", "FALTAM 5 VOLTAS",
    "FALTAM 6 VOLTAS", "FALTAM 7 VOLTAS", "FALTAM 8 VOLTAS", "FALTAM 9 VOLTAS",
  };
  if(id == 0x7E || id == 0x80) return "< BOX";
  if(id == 0x7F || id == 0x81) return "BOX >";
  if(id >= 0x3F && id < 0x7E) id = (uint16_t) (id - 0x3F);
  if(id <= 0x13) return "º";
  if(id == 0x14) return "ÚLTIMA VOLTA";
  if(id <= 0x1C) return kLapsLeft[id - 0x15];
  if(id == 0x1D) return "RESERVA";
  if(id == 0x1E) return "PANE SECA";
  if(id == 0x22) return "VAI!";
  if(id == 0x23) return "BANDEIRADA";
  return NULL;
}

// ---- Race HUD ------------------------------------------------------------------------------
// Letters the HUD's font lacks, in its style, in free tiles $82-$85: M, C, H and the
// ordinal sign for the places ("20º").

static const char* const kHudArt[4][8] = {
  {"........", "aa..aa..", "accaaccb", "accccccb", "accccccb", "accbbccb", "accbaccb", "..bb..bb"},
  {"........", ".aaaaa..", "aacccccb", "accbbbbb", "accb....", "accbaa..", ".acccccb", "...bbbbb"},
  {"........", "aa..aa..", "accbaccb", "accbaccb", "accccccb", "accbbccb", "accbaccb", "..bb..bb"},
  {"..aaa...", ".acccb..", ".acbcb..", ".acccb..", "..bbb...", ".acccb..", "..bbbb..", "........"},
};

void tg_lang_hud_tiles(void) {
  uint16_t t[16];
  for(int k = 0; k < 4; k++) {
    make_tile(t, kHudArt[k], 0);
    tg_port_vram_write((uint16_t) ((0x82 + k) * 16), t, 16);
  }
}

// "MARCHA:" for a manual gearbox's "GEAR:" (base: 0 player 1, $1C0 player 2); the gear's
// number moves to column 8 (hud.c).
void tg_lang_hud_gear(uint16_t base) {
  static const uint16_t kMarcha[7] = { 0x2C82, 0x2C4B, 0x2C47, 0x2C83, 0x2C84, 0x2C4B, 0x2C41 };
  uint16_t adr = (uint16_t) (base + 0x0D81);
  for(int i = 0; i < 7; i++) tg_port_vram_write((uint16_t) (adr + i), &kMarcha[i], 1);
  static const uint16_t kBlank = 0;
  tg_port_vram_write((uint16_t) (base + 0x0D66), &kBlank, 1);  // where the number was
}

// "º" in the menus' small font (tile $4F, after the squashed letters), for the podium's
// place: as a sprite it's tile $14F, character $8F in a sprite string.
void tg_lang_menu_ordinal(void) {
  static const char* const kArt[8] = {
    "..111...", ".16.16..", ".1...16.", "..1116..", "...666..", ".11111..", "..66666.", "........",
  };
  uint16_t t[16];
  make_tile(t, kArt, 0);
  tg_port_vram_write((uint16_t) (0x1000 + 0x4F * 16), t, 16);
}
