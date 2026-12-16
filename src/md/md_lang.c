// The Mega Drive Top Gear 2 in Brazilian Portuguese (see md_lang.h).
//
// The game's two fonts, 8x8 (packed at $B68CE) and 8x16 ($B6E4E, and again at $BEBBE), have
// the capitals twice: the small letters are the same pictures. The Portuguese copies of the
// fonts draw the accented capitals in the small letters' places, and the texts that used
// small letters are written in capitals, which look the same. An accented letter is made from
// the cartridge's own: its rows squeezed to make room, the accent added, the outline redone.

#include "md_lang.h"

#include "md_lang_art.h"

#include <string.h>

enum {
  kExtra = 0x180000,
  kSmallFont = 0xB68CE, kTallFont = 0xB6E4E,
  kFontHead = 14, kGlyphs = 96,
  kPlaces = 0x230F2, kDrivers = 0x23142, kCountries = 0x232A0, kCredits = 0x2338A,
  kBalance = 0x23380,  // "PASSWORD", a text the game never shows
};

// Where the letters with accents go.
static const struct { const char* utf8; char slot, base, accent; } kLetters[] = {
  {"Á", 'a', 'A', '\''}, {"Â", 'b', 'A', '^'}, {"Ã", 'd', 'A', '~'}, {"Ç", 'c', 'C', ','},
  {"É", 'e', 'E', '\''}, {"Ê", 'f', 'E', '^'}, {"Í", 'i', 'I', '\''}, {"Ó", 'o', 'O', '\''},
  {"Ô", 'p', 'O', '^'}, {"Õ", 'q', 'O', '~'}, {"Ú", 'u', 'U', '\''}, {"º", 'r', 0, 'o'},
};
enum { kLetterCount = sizeof kLetters / sizeof kLetters[0] };

// The texts changed where they are: the same room, the rest filled with the text's own end.
static const struct { uint32_t at; int size; const char* text; } kTexts[] = {
  {0x2321A, 12, "PILOTO 2...."},  // the players' names until they type one
  {0x23226, 12, "PILOTO 1...."},
  {0x23232, 8, " PONTOS"},
  {0x2323A, 7, " PONTO"},
  {0x2325C, 20, "VOCÊ SE CLASSIFICOU"},
};

// The country choice: 13 letters each, centred here.
static const char* const kCountryNames[16] = {
  "AUSTRALÁSIA", "REINO UNIDO", "CANADÁ", "EGITO", "FRANÇA", "ALEMANHA", "GRÉCIA", "ÍNDIA",
  "IRLANDA", "ITÁLIA", "JAPÃO", "ESCANDINÁVIA", "AMÉR. DO SUL", "ESPANHA", "SUÍÇA", "EUA",
};

// The credits' headings, by their place in the list; the names stay.
static const struct { const char *en, *pt; } kHeadings[] = {
  {"Programmer", "PROGRAMAÇÃO"}, {"Main Artist", "ARTISTA PRINCIPAL"}, {"Horizons", "HORIZONTES"},
  {"Other Artwork", "OUTRAS ARTES"}, {"Music/Sfx", "MÚSICA E EFEITOS"},
  {"Support Programming", "PROGRAMAÇÃO DE APOIO"}, {"Quality Assurance", "CONTROLE DE QUALIDADE"},
  {"Producer", "PRODUTOR"}, {"Thanks to", "AGRADECIMENTOS"},
};

static void put32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t) (v >> 24); p[1] = (uint8_t) (v >> 16); p[2] = (uint8_t) (v >> 8); p[3] = (uint8_t) v;
}

// `text` in the fonts' codes; how many letters.
int md_lang_encode(const char* text, uint8_t* out) {
  int n = 0;
  while(*text) {
    int i = 0;
    while(i < kLetterCount && strncmp(text, kLetters[i].utf8, strlen(kLetters[i].utf8)) != 0) i++;
    if(i < kLetterCount) { out[n++] = (uint8_t) kLetters[i].slot; text += strlen(kLetters[i].utf8); }
    else out[n++] = (uint8_t) *text++;
  }
  return n;
}

static uint8_t capital(uint8_t c) { return c >= 'a' && c <= 'z' ? (uint8_t) (c - 32) : c; }

// ---------------------------------------------------------------------------
// The fonts

// The game's unpacker ($4512), up to `cap` bytes. 0 if the stream isn't one.
int md_lang_unpack(const uint8_t* rom, uint32_t at, uint8_t* out, int cap) {
  int n = 0;
  while(at + 2 < MD_LANG_ROM) {
    uint8_t c = rom[at++];
    int count, back;
    if(c & 0x80) {
      if((c & 0x60) == 0x60) { back = ((c & 0x1F) << 8 | rom[at]) + 3; count = rom[at + 1] + 5; at += 2; }
      else if(c & 0x40) { back = ((c & 3) << 8 | rom[at]) + 3; count = (c >> 2 & 7) + 4; at++; }
      else { back = (c & 0x3F) + 3; count = 3; }
      if(back > n || n + count > cap) return 0;
      for(; count > 0; count--, n++) out[n] = out[n - back];
    } else if(c & 0x40) {
      // Runs: the last byte or word again, or going on by the same step.
      bool word = c & 0x10, same = c & 0x20;
      count = (c & 15) + (word ? 2 : 3);
      if(n < 4 || n + count * (word ? 2 : 1) > cap) return 0;
      if(word) {
        int last = out[n - 2] << 8 | out[n - 1], step = same ? 0 : last - (out[n - 4] << 8 | out[n - 3]);
        for(; count > 0; count--, n += 2) { last += step; out[n] = (uint8_t) (last >> 8); out[n + 1] = (uint8_t) last; }
      } else {
        int step = same ? 0 : out[n - 1] - out[n - 2];
        for(; count > 0; count--, n++) out[n] = (uint8_t) (out[n - 1] + step);
      }
    } else {
      count = c & 0x3F;
      if(count == 0) return n;
      if(n + count > cap || at + (uint32_t) count > MD_LANG_ROM) return 0;
      memcpy(out + n, rom + at, (size_t) count);
      n += count;
      at += (uint32_t) count;
    }
  }
  return 0;
}

// The same bytes for the unpacker, as they are: the size packed.
uint32_t md_lang_pack(const uint8_t* in, int size, uint8_t* out) {
  uint8_t* o = out;
  while(size > 0) {
    int n = size < 63 ? size : 63;
    *o++ = (uint8_t) n;
    memcpy(o, in, (size_t) n);
    o += n; in += n; size -= n;
  }
  *o++ = 0;
  return (uint32_t) (o - out);
}

static uint8_t pixel(const uint8_t* glyph, int x, int y) {
  return (uint8_t) (glyph[y * 4 + x / 2] >> (x & 1 ? 0 : 4) & 15);
}

// Ink rows are bits, the left pixel the highest.
static const uint8_t kAcute[2] = {0x0C, 0x18}, kCircumflex[2] = {0x18, 0x66}, kTilde[2] = {0x34, 0x2C};
static const uint8_t kSmallRing[5] = {0x3C, 0x66, 0x3C, 0x00, 0x7E};
static const uint8_t kTallRing[9] = {0x3C, 0x7E, 0x66, 0x66, 0x7E, 0x3C, 0x00, 0x7E, 0x7E};

// Letter `i` of the list, drawn into the font's `h` rows (8 or 16).
static void drawLetter(uint8_t* tiles, int h, int i) {
  uint8_t ink[16] = {0};
  char accent = kLetters[i].accent;
  bool tall = h == 16;
  if(accent == 'o') {
    if(tall) memcpy(ink + 1, kTallRing, sizeof kTallRing);
    else memcpy(ink + 1, kSmallRing, sizeof kSmallRing);
  } else {
    const uint8_t* from = tiles + (kLetters[i].base - ' ') * h * 4;
    uint8_t rows[16];
    int n = 0;
    for(int y = 0; y < h; y++) {
      uint8_t bits = 0;
      for(int x = 0; x < 8; x++) if(pixel(from, x, y) > 1) bits |= (uint8_t) (0x80 >> x);
      if(bits) rows[n++] = bits;
    }
    // Drop rows that repeat the one above, the longest run first.
    int room = accent == ',' ? (tall ? 13 : 5) : tall ? 11 : 4;
    while(n > room) {
      int best = n - 2, longest = 1;
      for(int y = 0, run = 1; y < n; y++) {
        run = y > 0 && rows[y] == rows[y - 1] ? run + 1 : 1;
        if(run > longest) { longest = run; best = y; }
      }
      memmove(rows + best, rows + best + 1, (size_t) (n - best - 1));
      n--;
    }
    if(accent == ',') {
      memcpy(ink + 1, rows, (size_t) n);
      ink[h - 2] = 0x18;
      ink[h - 1] = 0x30;
    } else {
      memcpy(ink, accent == '\'' ? kAcute : accent == '^' ? kCircumflex : kTilde, 2);
      memcpy(ink + (tall ? 3 : 2), rows, (size_t) n);   // on the same line as the others
    }
  }
  // Ink in the font's two colours, with its outline.
  uint8_t* to = tiles + (kLetters[i].slot - ' ') * h * 4;
  for(int y = 0; y < h; y++) {
    uint8_t around = 0;
    for(int k = -1; k <= 1; k++)
      if(y + k >= 0 && y + k < h) around |= (uint8_t) (ink[y + k] | ink[y + k] << 1 | ink[y + k] >> 1);
    for(int x = 0; x < 8; x += 2) {
      uint8_t b = 0;
      for(int k = 0; k < 2; k++) {
        uint8_t bit = (uint8_t) (0x80 >> (x + k));
        b = (uint8_t) (b << 4 | (ink[y] & bit ? (y < h / 2 ? 3 : 2) : around & bit ? 1 : 0));
      }
      to[y * 4 + x / 2] = b;
    }
  }
}

enum { kFontSize = kFontHead + kGlyphs * 16 * 4 + 64 };

static uint32_t makeFont(uint8_t* out, uint8_t* font, const uint8_t* rom, uint32_t at, int h) {
  int n = md_lang_unpack(rom, at, font, kFontSize);
  if(n < kFontHead + kGlyphs * h * 4) return 0;
  for(int i = 0; i < kLetterCount; i++) drawLetter(font + kFontHead, h, i);
  return md_lang_pack(font, n, out);
}

// ---------------------------------------------------------------------------

// The instructions (lea address, a0 or a2) that name what moved: where their address is.
static const struct { uint32_t at, was; int what; } kPointers[] = {
  {0x20EFE, kSmallFont, 0}, {0x22DEC, kSmallFont, 0}, {0x23D2C, kSmallFont, 0},
  {0x20B52, kTallFont, 1}, {0x23DFC, 0xBEBBE, 1},
  {0x22EC8, kCredits, 2},
};

// Where each is in `cart`, from the directory md_lang_init leaves before them.
static uint32_t moved(const uint8_t* cart, int what) {
  const uint8_t* p = cart + kExtra + what * 4;
  return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3];
}

// The game adds up the whole cartridge when it starts ($1D80) and stops if the sum isn't the
// one in its header: an unused word makes up for what changed.
static void balance(uint8_t* cart, const uint8_t* rom) {
  uint16_t sum = 0;
  for(uint32_t a = 0x200; a < MD_LANG_ROM; a += 2)
    sum = (uint16_t) (sum + (rom[a] << 8 | rom[a + 1]) - (cart[a] << 8 | cart[a + 1]));
  sum = (uint16_t) (sum + (cart[kBalance] << 8 | cart[kBalance + 1]));
  cart[kBalance] = (uint8_t) (sum >> 8);
  cart[kBalance + 1] = (uint8_t) sum;
}

void md_lang_init(uint8_t* cart, const uint8_t* rom) {
  memcpy(cart, rom, MD_LANG_ROM);
  memcpy(cart + MD_LANG_ROM, rom, MD_LANG_ROM);
  uint32_t at = kExtra + 16;
  static uint8_t font[2][kFontSize];
  for(int what = 0; what < 2; what++) {
    uint32_t size = makeFont(cart + at, font[what], rom, what == 0 ? kSmallFont : kTallFont, what == 0 ? 8 : 16);
    put32(cart + kExtra + what * 4, size ? at : 0);
    at += size + (size & 1);
  }
  // The credits: for each line how long until the next, then its text; 0 ends them.
  put32(cart + kExtra + 8, at);
  uint32_t from = kCredits;
  while(rom[from] != 0 && from < kCredits + 0x200) {
    cart[at++] = rom[from++];
    const char* line = (const char*) rom + from;
    const char* text = NULL;
    for(size_t i = 0; i < sizeof kHeadings / sizeof kHeadings[0]; i++)
      if(strcmp(line, kHeadings[i].en) == 0) text = kHeadings[i].pt;
    if(text) at += (uint32_t) md_lang_encode(text, cart + at);
    else for(const char* c = line; *c; c++) cart[at++] = capital((uint8_t) *c);
    cart[at++] = 0;
    from += (uint32_t) strlen(line) + 1;
  }
  cart[at] = 0;
  at += 2 - (at & 1);
  // The pictures; without them the letters stay in English too.
  put32(cart + kExtra + 12, at);
  if(moved(cart, 0) && moved(cart, 1)
      && md_lang_art_init(cart, rom, font[0] + kFontHead, font[1] + kFontHead, at, at) == 0)
    put32(cart + kExtra, 0);
}

void md_lang_set(uint8_t* cart, const uint8_t* rom, bool portuguese) {
  if(moved(cart, 0) == 0 || moved(cart, 1) == 0) portuguese = false;  // not the fonts we know
  const size_t pointers = sizeof kPointers / sizeof kPointers[0];
  for(size_t i = 0; i < pointers; i++) {
    uint8_t was[4];
    put32(was, kPointers[i].was);
    if(memcmp(rom + kPointers[i].at, was, 4) != 0) portuguese = false;
  }
  for(size_t i = 0; i < pointers; i++) {
    if(portuguese) put32(cart + kPointers[i].at, moved(cart, kPointers[i].what));
    else memcpy(cart + kPointers[i].at, rom + kPointers[i].at, 4);
  }
  md_lang_art_set(cart, rom, moved(cart, 3), portuguese);
  // All the letter texts, from the places to the country names.
  memcpy(cart + kPlaces, rom + kPlaces, kCredits - kPlaces);
  if(!portuguese) return;
  for(int i = 0; i < 20; i++) {  // " 1st" to "20th"
    cart[kPlaces + i * 4 + 2] = 'r';
    cart[kPlaces + i * 4 + 3] = ' ';
  }
  for(int i = 0; i < 18 * 12; i++) cart[kDrivers + i] = capital(rom[kDrivers + i]);
  for(size_t i = 0; i < sizeof kTexts / sizeof kTexts[0]; i++) {
    uint8_t text[64];
    int n = md_lang_encode(kTexts[i].text, text);
    memset(cart + kTexts[i].at, 0, (size_t) kTexts[i].size);
    memcpy(cart + kTexts[i].at, text, (size_t) n);
  }
  for(int i = 0; i < 16; i++) {
    uint8_t text[64];
    int n = md_lang_encode(kCountryNames[i], text);
    uint8_t* to = cart + kCountries + i * 14;  // the 14th byte, the end, also says which kind it is
    memset(to, ' ', 13);
    memcpy(to + (13 - n) / 2, text, (size_t) n);
  }
  balance(cart, rom);
}
