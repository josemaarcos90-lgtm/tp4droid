// Top Gear 3000 in Portuguese (an enhancement, like Top Gear's lang.c and Top Gear 2's lang2.c).
//
// The ROM isn't changed (its hash identifies the game for RetroAchievements). Each text
// routine, all in C, looks the string it is about to draw up by the ROM address of its first
// character and draws the Portuguese instead, when tg_port_lang is 1 (never in verify mode,
// so the routines still match the original exactly). Text the game builds in RAM (player
// names, the champion screen) is matched by its content.
//
// Proper names (drivers, systems, planets, staff, brand names in the shop) stay as they are.
// No font has accents: each drawer makes its accented letters from the letter itself
// (helpers below), in tiles that screen leaves unused.

#include "../port/port.h"

#include <stdio.h>
#include <string.h>

// ---- UTF-8 --------------------------------------------------------------------------------

// The next letter of s: the plain letter in c, its accent (TG3_ACUTE...) in accent. "º" gives
// c = TG3_ORDINAL.
const char* tg3_lang_next(const char* s, uint8_t* c, uint8_t* accent) {
  static const struct { const char* utf8; char base; uint8_t accent; } kTable[] = {
    {"Á", 'A', TG3_ACUTE}, {"À", 'A', TG3_GRAVE}, {"Â", 'A', TG3_CIRCUMFLEX}, {"Ã", 'A', TG3_TILDE},
    {"É", 'E', TG3_ACUTE}, {"Ê", 'E', TG3_CIRCUMFLEX}, {"Í", 'I', TG3_ACUTE}, {"Ó", 'O', TG3_ACUTE},
    {"Ô", 'O', TG3_CIRCUMFLEX}, {"Õ", 'O', TG3_TILDE}, {"Ú", 'U', TG3_ACUTE}, {"Ç", 'C', TG3_CEDILLA},
    {"á", 'a', TG3_ACUTE}, {"à", 'a', TG3_GRAVE}, {"â", 'a', TG3_CIRCUMFLEX}, {"ã", 'a', TG3_TILDE},
    {"é", 'e', TG3_ACUTE}, {"ê", 'e', TG3_CIRCUMFLEX}, {"í", 'i', TG3_ACUTE}, {"ó", 'o', TG3_ACUTE},
    {"ô", 'o', TG3_CIRCUMFLEX}, {"õ", 'o', TG3_TILDE}, {"ú", 'u', TG3_ACUTE}, {"ç", 'c', TG3_CEDILLA},
    {"º", TG3_ORDINAL, TG3_PLAIN},
  };
  *accent = TG3_PLAIN;
  if((uint8_t) *s < 0x80) {
    *c = (uint8_t) *s;
    return *s ? s + 1 : s;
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

// Letters (not bytes) in s.
int tg3_lang_length(const char* s) {
  int n = 0;
  uint8_t c, a;
  while(*s) {
    s = tg3_lang_next(s, &c, &a);
    n++;
  }
  return n;
}

// ---- Accented letters -------------------------------------------------------------------
// A letter's pixels (w x h, one colour index a pixel, row-major) with its accent added. The
// mark goes in the blank rows above the letter when there are enough (at least 3 for an
// accent; ascender-free lowercase); otherwise the letter is squashed: rows that repeat the
// one below them are dropped from the top part until the mark fits. The mark is drawn in
// colour ink, its outline (if outline is not 0) in that colour. A cedilla goes under the
// letter, in the blank rows below it, or replaces its last row.

static int row_blank(const uint8_t* px, int w, int y) {
  for(int x = 0; x < w; x++) if(px[y * w + x]) return 0;
  return 1;
}
static int row_same(const uint8_t* px, int w, int a, int b) {
  return memcmp(px + a * w, px + b * w, (size_t) w) == 0;
}

void tg3_lang_accent(uint8_t* px, int w, int h, uint8_t accent, uint8_t ink, uint8_t outline) {
  if(accent == TG3_PLAIN) return;
  int top = 0, bottom = h - 1;
  while(top < h && row_blank(px, w, top)) top++;
  while(bottom > top && row_blank(px, w, bottom)) bottom--;
  if(top >= h) return;
  // The letter's horizontal extent, to centre the mark.
  int left = w, right = -1;
  for(int y = top; y <= bottom; y++)
    for(int x = 0; x < w; x++)
      if(px[y * w + x]) {
        if(x < left) left = x;
        if(x > right) right = x;
      }
  int mid = (left + right + 1) / 2;
  if(accent == TG3_CEDILLA) {
    int y = bottom + 1;
    if(y + 1 >= h) {
      // No room under the letter: raise the letter's bottom row by dropping a repeated row.
      for(int r = bottom - 1; r > top; r--)
        if(row_same(px, w, r, r - 1)) {
          memmove(px + r * w, px + (r + 1) * w, (size_t) ((bottom - r) * w));
          memset(px + bottom * w, 0, (size_t) w);
          bottom--;
          break;
        }
      y = bottom + 1;
    }
    if(y < h) px[y * w + (mid > 0 ? mid - 1 : 0)] = ink, px[y * w + mid] = ink;
    if(y + 1 < h) px[(y + 1) * w + (mid > 1 ? mid - 2 : 0)] = ink, px[(y + 1) * w + (mid > 0 ? mid - 1 : 0)] = ink;
    return;
  }
  int need = outline ? 3 : 2;  // the mark's rows plus one blank row
  // Squash: drop repeated rows from the upper half until the mark fits above.
  while(top < need) {
    int dropped = 0;
    for(int r = top + 1; r <= (top + bottom) / 2 + 1 && r < bottom; r++)
      if(row_same(px, w, r, r - 1)) {
        memmove(px + (top + 1) * w, px + top * w, (size_t) ((r - top) * w));
        memset(px + top * w, 0, (size_t) w);
        top++;
        dropped = 1;
        break;
      }
    if(!dropped) break;
  }
  if(top < 2) {
    // Still no room: clear the letter's top rows.
    for(int y = top; y < 2; y++) memset(px + y * w, 0, (size_t) w);
    top = 2;
  }
  int y0 = top - (outline ? 3 : 2);
  if(y0 < 0) y0 = 0;
  static const char* const kMarks[5][2] = {
    {"...#", "..#."},   // acute
    {"#...", ".#.."},   // grave
    {".##.", "#..#"},   // circumflex
    {".#.#", "#.#."},   // tilde
    {"", ""},
  };
  const char* const* m = kMarks[accent - TG3_ACUTE];
  int x0 = mid - 2;
  for(int r = 0; r < 2; r++)
    for(int i = 0; i < 4; i++)
      if(m[r][i] == '#') {
        int x = x0 + i, y = y0 + r;
        if(x < 0 || x >= w || y >= h) continue;
        px[y * w + x] = ink;
        if(outline && y + 1 < h && !px[(y + 1) * w + x]) px[(y + 1) * w + x] = outline;
      }
}

// Planar SNES tile <-> pixels (bpp 2 or 4; words as in VRAM).
void tg3_lang_tile_to_px(const uint16_t* words, int bpp, uint8_t px[64], bool hflip, bool vflip) {
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int b = 7 - x, v = 0;
      for(int p = 0; p < bpp / 2; p++) {
        uint16_t wd = words[p * 8 + y];
        v |= (wd >> b & 1) << (2 * p) | (wd >> (b + 8) & 1) << (2 * p + 1);
      }
      px[(vflip ? 7 - y : y) * 8 + (hflip ? 7 - x : x)] = (uint8_t) v;
    }
}

void tg3_lang_px_to_tile(const uint8_t px[64], int bpp, uint16_t* words) {
  memset(words, 0, (size_t) bpp * 8);
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++) {
      int v = px[y * 8 + x], b = 7 - x;
      for(int p = 0; p < bpp / 2; p++)
        words[p * 8 + y] |= (uint16_t) ((v >> (2 * p) & 1) << b | (v >> (2 * p + 1) & 1) << (b + 8));
    }
}

// Writes a tile only when VRAM differs (the drawers call this every frame).
void tg3_lang_put_tile(uint16_t adr, const uint16_t* words, int count) {
  uint16_t old[16];
  tg_port_vram_read(adr, old, count);
  if(memcmp(old, words, (size_t) count * 2) != 0) tg_port_vram_write(adr, words, count);
}

// ---- Names --------------------------------------------------------------------------------

// The default player names, wherever they are drawn (the player can type another name).
const char* tg3_lang_name(const char* en) {
  static const char* const kNames[][2] = {
    {"PLAYER1", "PILOTO1"}, {"PLAYER2", "PILOTO2"}, {"PLAYER ONE", "PILOTO UM"},
    {"PLAYER TWO", "PILOTO DOIS"}, {"PLAYER THREE", "PILOTO TRÊS"}, {"PLAYER FOUR", "PILOTO QUATRO"},
  };
  if(tg_port_lang != 1) return NULL;
  for(size_t i = 0; i < sizeof kNames / sizeof kNames[0]; i++)
    if(strcmp(en, kNames[i][0]) == 0) return kNames[i][1];
  return NULL;
}

// ---- Text ---------------------------------------------------------------------------------

typedef struct {
  uint32_t adr;  // bank (without bit 7) << 16 | address of the English string's first character
  const char* pt;
} Text;

static const Text kTexts[] = {
  {0x009E3A, "Saldo"},
  {0x009E42, "Venda"},
  {0x00B391, "Pintura"},
  {0x00B39B, "Motor"},
  {0x00B3A2, "Pneus"},
  {0x00B3A8, "Câmbio"},
  {0x00B3B0, "Blindagem"},
  {0x00B3B6, "Turbo"},
  {0x00B3BC, "Pulo"},
  {0x00B3C1, "Atrator"},
  {0x00B3CB, "Teleporte"},
  {0x00B3D0, "Infraverm."},
  {0x00B3DA, "Clarão"},
  {0x00B3E4, "Postes"},
  {0x00B3EA, "Frio"},
  {0x00B3EF, "Nítido"},
  {0x00B3F5, "Limpo"},
  {0x00B3FB, "SAIR"},
  {0x00CE91, "SAIR"},
  {0x01AF37, "Blindagem 1"},
  {0x01AF43, "Grade de barras"},
  {0x01AF53, "Comum"},
  {0x01AF5E, "Liga de alumínio"},
  {0x01AF70, "Proteção fraca"},
  {0x01AF8C, "Blindagem 2"},
  {0x01AF98, "Grade de barras"},
  {0x01AFA8, "Reforçada"},
  {0x01AFB6, "Liga de alumínio"},
  {0x01AFC8, "Proteção média"},
  {0x01AFE7, "Blindagem 3"},
  {0x01AFF3, "Placa maciça"},
  {0x01B002, "Comum"},
  {0x01B00D, "Titânio"},
  {0x01B019, "Ótima proteção"},
  {0x01B036, "Blindagem 4"},
  {0x01B042, "Placa maciça"},
  {0x01B051, "Reforçada"},
  {0x01B05F, "Titânio"},
  {0x01B06B, "Boa proteção"},
  {0x01B087, "Blindagem 5"},
  {0x01B093, "Placa maciça"},
  {0x01B0A2, "Hiper-resistente"},
  {0x01B0B4, "Titânio-cobalto"},
  {0x01B0C7, "Proteção soberba"},
  {0x01B0E5, "Blindagem 6"},
  {0x01B0F1, "Campo de força"},
  {0x01B100, "Força suprema"},
  {0x01B115, "Eletromagnética"},
  {0x01B128, "Impenetrável"},
  {0x01B13D, "Teleporte"},
  {0x01B16E, "Sistema de fase"},
  {0x01B184, "Ótimo no trânsito"},
  {0x01B19D, "Atrator"},
  {0x01B1D0, "Teoria das cordas"},
  {0x01B1E6, "Use com sabedoria"},
  {0x01B1F9, "Pulo"},
  {0x01B227, "Teoria da mola"},
  {0x01B23C, "Pegue bônus altos"},
  {0x01B255, "Infravermelho"},
  {0x01B27B, "Retina persistente"},
  {0x01B291, "Veja no escuro"},
  {0x01B2A9, "Clarão"},
  {0x01B2D4, "Reação química"},
  {0x01B2E9, "Anula infravermelho"},
  {0x01B303, "Turbo 1"},
  {0x01B32F, "Amplif. de corrente"},
  {0x01B344, "Modelo comum"},
  {0x01B35A, "Turbo 2"},
  {0x01B38B, "Amplif. de corrente"},
  {0x01B3A0, "Força constante"},
  {0x01B3B8, "Turbo 3"},
  {0x01B3E4, "Reforço de watts"},
  {0x01B3F3, "Boa arrancada"},
  {0x01B40E, "Turbo 4"},
  {0x01B43E, "Partículas móveis"},
  {0x01B452, "Bom em tudo"},
  {0x01B469, "Turbo 5"},
  {0x01B49A, "Nanotecnologia"},
  {0x01B4AD, "Muito rápido"},
  {0x01B4BF, "Turbo 6"},
  {0x01B4F1, "Tecnologia alien"},
  {0x01B505, "De outro mundo"},
  {0x01B51F, "Câmbio 1."},
  {0x01B52E, "Câmbio de 4 marchas"},
  {0x01B540, "Liga de alumínio"},
  {0x01B552, "Mecânico"},
  {0x01B560, "Comum"},
  {0x01B570, "Câmbio 2."},
  {0x01B57F, "Câmbio de 5 marchas"},
  {0x01B591, "Quase-aço"},
  {0x01B5A0, "Mecânico"},
  {0x01B5AE, "Relação curta"},
  {0x01B5C0, "Câmbio 3."},
  {0x01B5CF, "Câmbio de 5 marchas"},
  {0x01B5E1, "Quase-aço"},
  {0x01B5F0, "Servo"},
  {0x01B5F9, "Atrito mínimo"},
  {0x01B612, "Câmbio 4."},
  {0x01B621, "Câmbio de 5 marchas"},
  {0x01B63F, "Servo duplo"},
  {0x01B64C, "Alto torque"},
  {0x01B660, "Câmbio 5."},
  {0x01B66F, "Câmbio de 6 marchas"},
  {0x01B68C, "Polímero líquido"},
  {0x01B69E, "Tecnologia alien"},
  {0x01B6B7, "Câmbio 6."},
  {0x01B6C6, "Câmbio de 6 marchas"},
  {0x01B6E6, "Deslocamento iônico"},
  {0x01B6F9, "Sem atrito"},
  {0x01B70E, "Pneu 1."},
  {0x01B727, "Borracha leve"},
  {0x01B73C, "Banda radial"},
  {0x01B74C, "Pouca aderência"},
  {0x01B75D, "Pneu 2."},
  {0x01B779, "Borracha densa"},
  {0x01B78D, "Banda radial"},
  {0x01B79D, "Aderência média"},
  {0x01B7B1, "Pneu 3."},
  {0x01B7CC, "Kevlar e borracha"},
  {0x01B7E1, "Ranhura cruzada"},
  {0x01B7F7, "Boa aderência"},
  {0x01B809, "Pneu 4."},
  {0x01B821, "Kevlar e borracha"},
  {0x01B836, "Ranhura completa"},
  {0x01B84B, "Alta aderência"},
  {0x01B85D, "Pneu 5."},
  {0x01B87B, "Térbio-ósmio"},
  {0x01B88D, "Hiperflexível"},
  {0x01B89B, "Gruda como cola"},
  {0x01B8AD, "Pneu 6."},
  {0x01B8CE, "Térbio-ósmio"},
  {0x01B8E0, "Hiperflex fosco"},
  {0x01B8F4, "Firme como torno"},
  {0x01B906, "Motor 1."},
  {0x01B914, "16c 2~3 Elétrico"},
  {0x01B93D, "Giro máx 5500 rpm"},
  {0x01B952, "Econômico"},
  {0x01B96C, "Motor 2."},
  {0x01B97A, "21c 3~0 Elétrico"},
  {0x01B9A4, "Giro máx 6500 rpm"},
  {0x01B9B9, "Torque extra"},
  {0x01B9CE, "Motor 3."},
  {0x01B9DC, "27c 3~7 Elétrico"},
  {0x01BA05, "Giro máx 7200 rpm"},
  {0x01BA1A, "Rápido e limpo"},
  {0x01BA32, "Motor 4."},
  {0x01BA40, "39c 4~6 Elétrico"},
  {0x01BA69, "Giro máx 8400 rpm"},
  {0x01BA7E, "Elétrico mais veloz"},
  {0x01BA97, "Motor 5."},
  {0x01BAA5, "Nuclear série 12"},
  {0x01BABA, "Reator FB 463 bhp"},
  {0x01BAD0, "Giro máx 9300 rpm"},
  {0x01BAE5, "Pura potência"},
  {0x01BAF7, "Motor 6."},
  {0x01BB05, "Nuclear série 15"},
  {0x01BB2E, "Giro máx 11000 rpm"},
  {0x01BB44, "Potência máxima"},
  {0x01BB5B, "Cor 1."},
  {0x01BB68, "Violeta"},
  {0x01BB77, "Cor 2."},
  {0x01BB84, "Rubi"},
  {0x01BB91, "Cor 3."},
  {0x01BB9E, "Esmeralda"},
  {0x01BBAE, "Cor 4."},
  {0x01BBBB, "Ártico"},
  {0x01BBCA, "Cor 5."},
  {0x01BBE4, "Cor 6."},
  {0x01BBF1, "Real"},
  {0x01BBFF, "Cor 7."},
  {0x01BC0C, "Ébano"},
  {0x01BDE0, "NOME"},
  {0x01BDE5, "CONTROLE"},
  {0x01BDED, "VELOCIDADE"},
  {0x01BDF3, "CORRIDA"},
  {0x01D41F, "PARABÉN"},
  {0x01D436, "MUITO BEM"},
  {0x01D445, "BOA CORRIDA"},
  {0x01D454, "1º"},
  {0x01D459, "2º"},
  {0x01D45E, "3º"},
  {0x01D463, "4º"},
  {0x01D468, "5º"},
  {0x01D46D, "6º"},
  {0x01D472, "7º"},
  {0x01D477, "8º"},
  {0x01D47C, "9º"},
  {0x01D481, "10º"},
  {0x01D487, "11º"},
  {0x01D48D, "12º"},
  {0x01D493, "13º"},
  {0x01D499, "14º"},
  {0x01D49F, "15º"},
  {0x01D4A5, "16º"},
  {0x01D4AB, "17º"},
  {0x01D4B1, "18º"},
  {0x01D4B7, "19º"},
  {0x01D4BD, "20º"},
  {0x01D4C3, "NÃO TERMINOU"},
  {0x01D4DE, "LUGAR"},
  {0x01D4EE, "100000 CRÉDITOS"},
  {0x01D502, "80000 CRÉDITOS"},
  {0x01D515, "70000 CRÉDITOS"},
  {0x01D528, "60000 CRÉDITOS"},
  {0x01D53B, "50000 CRÉDITOS"},
  {0x01D54E, "40000 CRÉDITOS"},
  {0x01D561, "30000 CRÉDITOS"},
  {0x01D574, "20000 CRÉDITOS"},
  {0x01D587, "10000 CRÉDITOS"},
  {0x01D59A, "SEM PRÊMIO"},
  {0x01D5A8, "CLASSIFICADO EM"},
  {0x01D5BA, "NÃO CLASSIFICADO"},
  {0x01D5D9, "BÔNUS SECRETO A"},
  {0x01D5EB, "30000 CRÉDITOS"},
  {0x01D5FE, "BÔNUS SECRETO B"},
  {0x01D610, "50000 CRÉDITOS"},
  {0x01D623, "BÔNUS SECRETO C"},
  {0x01D635, "70000 CRÉDITOS"},
  {0x01D648, "BÔNUS SECRETO D"},
  {0x01D65A, "40000 CRÉDITOS"},
  {0x01D66D, "BÔNUS SECRETO E"},
  {0x01D67F, "20000 CRÉDITOS"},
  {0x01D753, "Uma vez a cada milênio"},
  {0x01D769, "começa um dos maiores"},
  {0x01D784, "eventos da galáxia..."},
  {0x01D7A0, "É uma corrida."},
  {0x01D7B1, "Uma corrida de carros."},
  {0x01D7C1, "Ela começa nos confins"},
  {0x01D7DB, "mais distantes da galáxia e"},
  {0x01D7F5, "termina no seu centro."},
  {0x01D80D, "O vencedor terá riquezas"},
  {0x01D82A, "inimagináveis."},
  {0x01D837, "O conhecimento da corrida"},
  {0x01D850, "passa de geração em"},
  {0x01D86A, "geração."},
  {0x01D87A, "A identidade do"},
  {0x01D88E, "organizador se perdeu"},
  {0x01D8A7, "nas brumas do tempo."},
  {0x01D8C7, "Ou talvez nunca tenha sido"},
  {0x01D8E2, "conhecida."},
  {0x01D8EE, "Mas até a criança mais nova"},
  {0x01D90A, "sabe que em certa data..."},
  {0x01D929, "Basta olhar para"},
  {0x01D945, "o céu..."},
  {0x01D957, "Em busca de um sinal."},
  {0x01D967, "A hora chegou..."},
  {0x01D983, "VOCÊ está na corrida..."},
  {0x01D99D, "BOA SORTE"},
  {0x03A285, "VAI!"},
  {0x03A289, "1º"},
  {0x03A28D, "2º"},
  {0x03A291, "3º"},
  {0x03A295, "4º"},
  {0x03A299, "5º"},
  {0x03A29D, "6º"},
  {0x03A2A1, "7º"},
  {0x03A2A5, "8º"},
  {0x03A2A9, "9º"},
  {0x03A2AD, "10º"},
  {0x03A2B2, "11º"},
  {0x03A2B7, "12º"},
  {0x03A2BC, "13º"},
  {0x03A2C1, "14º"},
  {0x03A2C6, "15º"},
  {0x03A2CB, "16º"},
  {0x03A2D0, "17º"},
  {0x03A2D5, "18º"},
  {0x03A2DA, "19º"},
  {0x03A2DF, "20º"},
  {0x03A2E4, "ÚLTIMA VOLTA"},
  {0x03A2EE, "MAIS 2 VOLTAS"},
  {0x03A2FA, "MAIS 3 VOLTAS"},
  {0x03A306, "MAIS 4 VOLTAS"},
  {0x03A312, "MAIS 5 VOLTAS"},
  {0x03A31E, "MAIS 6 VOLTAS"},
  {0x03A32A, "MAIS 7 VOLTAS"},
  {0x03A336, "MAIS 8 VOLTAS"},
  {0x03A342, "RECARGA!"},
  {0x03A34C, "REPARO!"},
  {0x03A354, "FIM DA PROVA!"},
  {0x03A35F, "DEMO"},
  {0x03A364, "PAUSA"},
  {0x03A36B, "PILOTO2"},
  {0x03A373, "L+R PARA SAIR"},
  {0x03A37F, "BÔNUS 4000"},
  {0x03A38D, "BÔNUS 1000"},
  {0x03A39B, "TURBO CHEIO"},
  {0x03A3A6, "ENERGIA CHEIA"},
  {0x03A3B2, "BLINDAGEM MÁX"},
  {0x03A3BD, "+1 TURBO"},
  {0x03A3C6, "BÔNUS 10000"},
  {0x03A3D5, "VELOCIDADE+"},
  {0x05D614, "LANÇAMENTO"},
  {0x05D628, "Motor nuclear."},
  {0x05D638, "Usa uma pequena"},
  {0x05D64B, "esfera de fusão"},
  {0x05D65C, "para gerar energia."},
  {0x05D673, "LANÇAMENTO"},
  {0x05D687, "Motor nuclear."},
  {0x05D697, "O motor mais"},
  {0x05D6A8, "potente da"},
  {0x05D6BB, "galáxia."},
  {0x05D6CF, "LANÇAMENTO"},
  {0x05D6E3, "Um pneu com o novo"},
  {0x05D6F4, "método hiperflex"},
  {0x05D703, "que o torna uma"},
  {0x05D715, "compra obrigatória."},
  {0x05D72E, "LANÇAMENTO"},
  {0x05D742, "Um pneu que une"},
  {0x05D753, "fosco ao hiperflex"},
  {0x05D766, "e se torna o"},
  {0x05D775, "melhor de todos."},
  {0x05D78D, "LANÇAMENTO"},
  {0x05D7A1, "Um câmbio baseado"},
  {0x05D7B4, "na nova técnica"},
  {0x05D7C3, "de polímero líquido"},
  {0x05D7D6, "Inacreditável."},
  {0x05D7EC, "LANÇAMENTO"},
  {0x05D800, "Um câmbio baseado"},
  {0x05D813, "em fase iônica não"},
  {0x05D824, "tem nenhuma perda"},
  {0x05D834, "de energia."},
  {0x05D849, "LANÇAMENTO"},
  {0x05D85D, "Um turbo baseado"},
  {0x05D86E, "em nanotecnologia."},
  {0x05D87F, "Não o use"},
  {0x05D88F, "nas curvas."},
  {0x05D8A7, "LANÇAMENTO"},
  {0x05D8BB, "Um turbo baseado"},
  {0x05D8CC, "em tecnologia alien"},
  {0x05D8DF, "que ninguém sabe."},
  {0x05D8F3, "Funciona e pronto."},
  {0x05D90E, "LANÇAMENTO"},
  {0x05D922, "Titânio com cobalto"},
  {0x05D934, "torna esta a"},
  {0x05D946, "blindagem mais"},
  {0x05D955, "forte até hoje."},
  {0x05D96B, "LANÇAMENTO"},
  {0x05D97F, "Blindagem com novo"},
  {0x05D98F, "sistema eletro-"},
  {0x05D9A0, "magnético promete"},
  {0x05D9B0, "proteção única."},
  {0x05D9CB, "LANÇAMENTO"},
  {0x05D9DF, "O teleporte leva"},
  {0x05D9F2, "você a curtas"},
  {0x05DA02, "distâncias num"},
  {0x05DA15, "piscar de olhos."},
  {0x05DA2D, "LANÇAMENTO"},
  {0x05DA41, "O atrator prende"},
  {0x05DA52, "você ao carro da"},
  {0x05DA65, "frente. Isso dá"},
  {0x05DA78, "velocidade extra."},
  {0x05DA92, "LANÇAMENTO"},
  {0x05DAA6, "O pulo faz seu"},
  {0x05DAB9, "carro ganhar altura"},
  {0x05DACA, "sempre que você"},
  {0x05DADA, "quiser."},
  {0x05DAEC, "LANÇAMENTO"},
  {0x05DB00, "O infravermelho"},
  {0x05DB11, "torna dirigir no"},
  {0x05DB22, "escuro muito mais"},
  {0x05DB31, "seguro."},
  {0x05DB40, "LANÇAMENTO"},
  {0x05DB54, "O clarão anula o"},
  {0x05DB65, "infravermelho dos"},
  {0x05DB77, "seus rivais com"},
  {0x05DB88, "ótimo resultado."},
  {0x06D105, "LIMPO"},
  {0x06D10B, "MUITO QUENTE"},
  {0x06D114, "AR RAREFEITO"},
  {0x06D11F, "QUENTE"},
  {0x06D123, "ENEVOADO"},
  {0x06D128, "CLARO"},
  {0x06D12F, "NOITE"},
  {0x06D135, "ENSOLARADO"},
  {0x06D13B, "ÚMIDO"},
  {0x06D141, "GELO"},
  {0x06D145, "FRIO"},
  {0x06D14A, "LIMPO"},
  {0x06D150, "ENSOLARADO"},
  {0x06D156, "SECO"},
  {0x06D15A, "ÁCIDO"},
  {0x06D161, "MUITO QUENTE"},
  {0x06D16A, "ÚMIDO"},
  {0x06D170, "GASOSO"},
  {0x06D178, "QUENTE"},
  {0x06D17C, "MUITO SECO"},
  {0x06D185, "NEBLINA"},
  {0x06D18B, "LIMPO"},
  {0x06D191, "CLARO"},
  {0x06D198, "MUITO QUENTE"},
  {0x06D1A1, "LIMPO"},
  {0x06D1A7, "GELO"},
  {0x06D1AB, "NOITE"},
  {0x06D1B1, "MOLHADO"},
  {0x06D1B6, "NOITE"},
  {0x06D1BC, "ENEVOADO"},
  {0x06D1C1, "LIMPO"},
  {0x06D1C7, "FRIO"},
  {0x06D1CC, "POLUÍDO"},
  {0x06D1D5, "ÚMIDO"},
  {0x06D1DB, "POLUÍDO"},
  {0x06D1E4, "QUENTE"},
  {0x06D1E8, "LIMPO"},
  {0x06D1EE, "MUITO FRIO"},
  {0x06D1F8, "SECO"},
  {0x06D1FC, "POEIRENTO"},
  {0x06D202, "GELO"},
  {0x06D206, "NEBLINA"},
  {0x06D20C, "NEBLINA"},
  {0x06D212, "NUBLADO"},
  {0x06D217, "NOITE"},
  {0x06D21D, "ENSOLARADO"},
  {0x06D223, "NOITE"},
  {0x0A9B7D, "PILOTO2"},
  {0x0A9DBF, "          PARABÉNS"},
  {0x0A9DD5, "      VOCÊ É O CAMPEÃO"},
  {0x0AA9A1, "PRONTO"},
  {0x0AAFE3, "ESP APG SAI  "},
  {0x0AC224, "CLASSIFICAÇÃO DO SISTEMA"},
  {0x0AC238, "CLASSIFICAÇÃO FINAL"},
  {0x0AC421, "NÃO SE CLASSIFICOU"},
  {0x0AC433, "PARA O PRÓXIMO SISTEMA"},
  {0x0AC44F, "APRESENTA"},
  {0x0AC4F6, "A B C D E F G H I J K L  ESP. "},
  {0x0AC515, "M N O P Q R S T U V W X  APAGA"},
  {0x0AC534, "Y Z 0 1 2 3 4 5 6 7 8 9  SAIR "},
  {0x0ACBBD, "CAMPEONATO"},
  {0x0ACBCA, "MODO VS"},
  {0x0ACC08, "OPÇÕES"},
  {0x0ACC10, "1 JOGADOR TELA CHEIA"},
  {0x0ACC1E, "1 JOGADOR TELA DIVIDIDA"},
  {0x0ACC2D, "2 JOGADORES"},
  {0x0ACC37, "SENHA"},
  {0x0ACC40, "SAIR"},
  {0x0ACC73, "CANCELAR SENHA"},
  {0x0ACCA1, "DIFICULDADE   FÁCIL"},
  {0x0ACCB3, "DIFICULDADE   MÉDIA"},
  {0x0ACCC5, "DIFICULDADE DIFÍCIL"},
  {0x0ACCD7, "MÚSICA    LIGADA"},
  {0x0ACCE1, "MÚSICA DESLIGADA"},
  {0x0ACD19, "        SENHA INVÁLIDA        "},
  {0x0ACD38, "1 JOGADOR"},
  {0x0ACD41, "2 JOGADORES"},
  {0x0ACD4B, "3 JOGADORES"},
  {0x0ACD55, "4 JOGADORES"},
  {0x0ACD7C, "PILOTO UM"},
  {0x0ACD87, "PILOTO DOIS"},
  {0x0ACD92, "PILOTO TRÊS"},
  {0x0ACD9F, "PILOTO QUATRO"},
  {0x0ACE6C, "O GUEPARDO"},
  {0x0ACE79, "ACELERAÇÃO"},
  {0x0ACE86, "ALTA"},
  {0x0ACE8C, "VELOC. MÁXIMA"},
  {0x0ACE96, "BAIXA"},
  {0x0ACE9B, "TURBO"},
  {0x0ACEA1, "MÉDIA"},
  {0x0ACEAA, "O DEMÔNIO"},
  {0x0ACEB5, "ACELERAÇÃO"},
  {0x0ACEC2, "ALTA"},
  {0x0ACEC8, "VELOC. MÁXIMA"},
  {0x0ACED2, "MÉDIA"},
  {0x0ACEDA, "TURBO"},
  {0x0ACEE0, "BAIXA"},
  {0x0ACEE6, "O FANTASMA"},
  {0x0ACEF3, "ACELERAÇÃO"},
  {0x0ACF00, "MÉDIA"},
  {0x0ACF08, "VELOC. MÁXIMA"},
  {0x0ACF12, "BAIXA"},
  {0x0ACF17, "TURBO"},
  {0x0ACF1D, "ALTA"},
  {0x0ACF24, "O PÉGASO"},
  {0x0ACF31, "ACELERAÇÃO"},
  {0x0ACF3E, "BAIXA"},
  {0x0ACF43, "VELOC. MÁXIMA"},
  {0x0ACF4D, "ALTA"},
  {0x0ACF53, "TURBO"},
  {0x0ACF59, "MÉDIA"},
  {0x0AFA28, "*7sss CRÉDITOS sss"},
  {0x0AFA3C, "*5sss PROGRAMAÇÃO sss"},
  {0x0AFA6A, "*5sss GRÁFICOS sss"},
  {0x0AFA94, "*5sss MÚSICA E EFEITOS sss"},
  {0x0AFABD, "*5s PROGRAMAÇÃO ADICIONAL s"},
  {0x0AFAF4, "*5sss DESIGN DAS PISTAS sss"},
  {0x0AFB22, "*5ss GRÁFICOS ADICIONAIS ss"},
  {0x0AFB86, "*5ss CONTROLE DE QUALIDADE ss"},
  {0x0AFBF6, "*5sss PRODUTOR sss"},
  {0x0AFC1F, "*5sss AGRADECIMENTOS sss"},
  {0x0AFC90, "MUITO BEM..."},
  {0x0AFCB4, "VOCÊ COMPLETOU A MAIOR"},
  {0x0AFCCB, "CORRIDA QUE A GALÁXIA"},
  {0x0AFCE4, "JÁ VIU."},
  {0x0AFD08, "MAS AINDA HÁ MUITOS"},
  {0x0AFD1F, "SEGREDOS E PISTAS"},
  {0x0AFD37, "PARA DESCOBRIR."},
  {0x0AFD47, "AGORA TENTE O NÍVEL MÉDIO."},
  {0x0AFD84, "EXCELENTE..."},
  {0x0AFDA8, "VOCÊ É UM VERDADEIRO MESTRE"},
  {0x0AFDBE, "DA DISPUTA MAIS EMOCIONANTE"},
  {0x0AFDDB, "DE TODA A GALÁXIA."},
  {0x0AFE0F, "MAS QUEM ESTARÁ A BORDO"},
  {0x0AFE28, "DAQUELA NAVE ALIENÍGENA?"},
  {0x0AFE50, "VOCÊ ACHARÁ RIQUEZAS SEM FIM"},
  {0x0AFE6C, "OU UM SABER PROIBIDO?"},
  {0x0AFE9B, "QUE TAL O NÍVEL DIFÍCIL"},
  {0x0AFEB6, "PARA DESCOBRIR?"},
  {0x0AFEE2, "SOBERBO..."},
  {0x0AFF03, "VOCÊ É UM VERDADEIRO CAMPEÃO"},
  {0x0AFF1B, "DO DESAFIO SUPREMO"},
  {0x0AFF35, "DA GALÁXIA."},
  {0x0AFF64, "AO ENTRAR NA NAVE ALIENÍGENA"},
  {0x0AFF81, "VOCÊ É TOMADO POR"},
  {0x0AFF95, "UM PROFUNDO ASSOMBRO."},
  {0x0AFFBC, "VOCÊ SENTE UMA PRESENÇA......"},
};

// The Portuguese for the string at adr (a 24-bit ROM address), or NULL.
const char* tg3_lang_text(uint32_t adr) {
  if(tg_port_lang != 1) return NULL;
  uint32_t key = (adr & 0x7F0000) | (adr & 0xFFFF);
  size_t lo = 0, hi = sizeof kTexts / sizeof kTexts[0];
  while(lo < hi) {
    size_t m = (lo + hi) / 2;
    if(kTexts[m].adr < key) lo = m + 1;
    else hi = m;
  }
  return lo < sizeof kTexts / sizeof kTexts[0] && kTexts[lo].adr == key ? kTexts[lo].pt : NULL;
}
