// The TP4Droid look (ui.h): fonts through stb_truetype, pictures through stb_image, shapes
// as SDL geometry with a one-pixel soft edge.

#include "ui.h"

#include <string.h>

// The libraries' own functions this file doesn't call are fine unused.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb/stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../third_party/stb/stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include "ui_font_regular.h"
#include "ui_font_bold.h"
#include "ui_font_symbols.h"
#include "ui_font_symbols2.h"
#include "ui_font_math.h"
#include "ui_font_arrows.h"
#include "ui_banner.h"
#include "ui_logo.h"
#include "ui_github.h"

float ui_dp = 1;
bool ui_portuguese;

static SDL_Renderer* R;

// ---- Fonts ---------------------------------------------------------------------------------

enum { FONT_REGULAR, FONT_BOLD, FONT_SYMBOLS, FONT_SYMBOLS2, FONT_MATH, FONT_ARROWS, FONT_COUNT };
static stbtt_fontinfo fonts[FONT_COUNT];
static bool fontOk[FONT_COUNT];

// What the menus draw: ASCII, Latin-1, typography and the symbols used as icons.
static const int kExtra[] = {
  0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2190, 0x2193, 0x2197, 0x21C4,
  0x25B6, 0x25C0, 0x25CF, 0x2605, 0x2699, 0x2713, 0x2725, 0x2913, 0x1F3C6,
};
#define N_EXTRA ((int) SDL_arraysize(kExtra))
#define N_GLYPHS (95 + 96 + N_EXTRA)

static int glyphSlot(int code) {
  if(code >= 32 && code < 127) return code - 32;
  if(code >= 160 && code < 256) return 95 + code - 160;
  for(int i = 0; i < N_EXTRA; i++) if(kExtra[i] == code) return 95 + 96 + i;
  return -1;
}

static int slotCode(int slot) {
  if(slot < 95) return slot + 32;
  if(slot < 95 + 96) return slot - 95 + 160;
  return kExtra[slot - 95 - 96];
}

typedef struct {
  float x0, y0, x1, y1;  // the bitmap's box from the pen on the baseline, pixels
  float u0, v0, u1, v1;
  float advance;
  bool have;
} Glyph;

typedef struct {
  bool bold;
  int px;
  SDL_Texture* tex;
  Glyph g[N_GLYPHS];
  Uint64 used;
} Face;

#define N_FACES 28
static Face faces[N_FACES];
static Uint64 faceClock;

// The condensed bold: Noto Sans Bold drawn narrower, like Android's sans-serif-condensed.
#define CONDENSED 0.86f

static void buildFace(Face* f) {
  // Each glyph's bitmap, then all of them packed in rows into one texture.
  typedef struct { Uint8* bits; int w, h, font; float sx; } Bits;
  Bits b[N_GLYPHS];
  int area = 0;
  for(int i = 0; i < N_GLYPHS; i++) {
    int code = slotCode(i), font = -1;
    int first = f->bold ? FONT_BOLD : FONT_REGULAR;
    if(fontOk[first] && stbtt_FindGlyphIndex(&fonts[first], code)) font = first;
    for(int k = FONT_SYMBOLS; font < 0 && k < FONT_COUNT; k++)
      if(fontOk[k] && stbtt_FindGlyphIndex(&fonts[k], code)) font = k;
    b[i].bits = NULL;
    b[i].w = b[i].h = 0;
    b[i].font = font;
    f->g[i].have = false;
    if(font < 0) continue;
    float s = stbtt_ScaleForMappingEmToPixels(&fonts[font], (float) f->px);
    float sx = font == FONT_BOLD ? s * CONDENSED : s;
    b[i].sx = sx;
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&fonts[font], code, &adv, &lsb);
    int x0, y0, x1, y1;
    stbtt_GetCodepointBitmapBox(&fonts[font], code, sx, s, &x0, &y0, &x1, &y1);
    f->g[i] = (Glyph) {(float) x0, (float) y0, (float) x1, (float) y1, 0, 0, 0, 0, adv * sx, true};
    b[i].w = x1 - x0;
    b[i].h = y1 - y0;
    if(b[i].w > 0 && b[i].h > 0) {
      b[i].bits = SDL_calloc((size_t) (b[i].w * b[i].h), 1);
      if(b[i].bits) stbtt_MakeCodepointBitmap(&fonts[font], b[i].bits, b[i].w, b[i].h, b[i].w, sx, s, code);
      area += (b[i].w + 2) * (b[i].h + 2);
    }
  }
  int W = 256;
  while(W * W < area * 2 && W < 4096) W *= 2;
  // Rows: place each glyph, starting a new row when full.
  int x = 1, y = 1, rowH = 0, H = 0;
  int px[N_GLYPHS], py[N_GLYPHS];
  for(int i = 0; i < N_GLYPHS; i++) {
    if(b[i].bits == NULL) continue;
    if(x + b[i].w + 1 > W) { x = 1; y += rowH + 1; rowH = 0; }
    px[i] = x;
    py[i] = y;
    x += b[i].w + 1;
    if(b[i].h > rowH) rowH = b[i].h;
    if(y + rowH + 1 > H) H = y + rowH + 1;
  }
  int texH = 16;
  while(texH < H) texH *= 2;
  Uint8* rgba = SDL_calloc((size_t) (W * texH), 4);
  if(rgba) {
    for(int i = 0; i < N_GLYPHS; i++) {
      if(b[i].bits == NULL) continue;
      for(int r = 0; r < b[i].h; r++)
        for(int c = 0; c < b[i].w; c++) {
          Uint8* p = rgba + ((size_t) (py[i] + r) * W + px[i] + c) * 4;
          p[0] = p[1] = p[2] = 255;
          p[3] = b[i].bits[r * b[i].w + c];
        }
      f->g[i].u0 = (float) px[i] / W;
      f->g[i].v0 = (float) py[i] / texH;
      f->g[i].u1 = (float) (px[i] + b[i].w) / W;
      f->g[i].v1 = (float) (py[i] + b[i].h) / texH;
    }
    f->tex = ui_rgba(rgba, W, texH, true);
    SDL_free(rgba);
  }
  for(int i = 0; i < N_GLYPHS; i++) SDL_free(b[i].bits);
}

static Face* face(float size, bool bold) {
  int px = (int) SDL_lroundf(size * ui_dp);
  if(px < 4) px = 4;
  if(px > 220) px = 220;
  Face* oldest = &faces[0];
  for(int i = 0; i < N_FACES; i++) {
    if(faces[i].px == px && faces[i].bold == bold && faces[i].tex) {
      faces[i].used = ++faceClock;
      return &faces[i];
    }
    if(faces[i].used < oldest->used) oldest = &faces[i];
  }
  if(oldest->tex) SDL_DestroyTexture(oldest->tex);
  memset(oldest, 0, sizeof(*oldest));
  oldest->px = px;
  oldest->bold = bold;
  oldest->used = ++faceClock;
  buildFace(oldest);
  return oldest;
}

// The next code point of UTF-8 text.
static int utf8(const char** s) {
  const unsigned char* p = (const unsigned char*) *s;
  int c = p[0], n = 1;
  if(c >= 0xF0 && p[1] && p[2] && p[3]) { c = (c & 7) << 18 | (p[1] & 63) << 12 | (p[2] & 63) << 6 | (p[3] & 63); n = 4; }
  else if(c >= 0xE0 && p[1] && p[2]) { c = (c & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63); n = 3; }
  else if(c >= 0xC0 && p[1]) { c = (c & 31) << 6 | (p[1] & 63); n = 2; }
  *s += n;
  return c;
}

float ui_line(float size) { return SDL_ceilf(size * ui_dp * 1.18f); }

#define MAX_QUADS 1024
static SDL_Vertex verts[MAX_QUADS * 4];
static int indices[MAX_QUADS * 6];

static float textRun(float x, float y, float size, bool bold, float spacing, UiColor c, const char* s, int bytes, bool draw) {
  Face* f = face(size, bold);
  float pen = x, baseline = SDL_roundf(y + size * ui_dp * 0.93f), gap = spacing * size * ui_dp;
  int q = 0;
  SDL_FColor col = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f};
  const char* end = bytes >= 0 ? s + bytes : NULL;
  while(*s && (end == NULL || s < end)) {
    int code = utf8(&s);
    if(code == '\n') continue;
    int slot = glyphSlot(code);
    if(slot < 0 || !f->g[slot].have) slot = glyphSlot('?');
    const Glyph* g = &f->g[slot];
    if(draw && f->tex && g->x1 > g->x0 && q < MAX_QUADS) {
      float gx = SDL_roundf(pen) + g->x0, gy = baseline + g->y0;
      float gw = g->x1 - g->x0, gh = g->y1 - g->y0;
      SDL_Vertex* v = verts + q * 4;
      v[0] = (SDL_Vertex) {{gx, gy}, col, {g->u0, g->v0}};
      v[1] = (SDL_Vertex) {{gx + gw, gy}, col, {g->u1, g->v0}};
      v[2] = (SDL_Vertex) {{gx + gw, gy + gh}, col, {g->u1, g->v1}};
      v[3] = (SDL_Vertex) {{gx, gy + gh}, col, {g->u0, g->v1}};
      int* ix = indices + q * 6;
      ix[0] = q * 4; ix[1] = q * 4 + 1; ix[2] = q * 4 + 2;
      ix[3] = q * 4; ix[4] = q * 4 + 2; ix[5] = q * 4 + 3;
      q++;
    }
    pen += g->advance + gap;
  }
  if(draw && q) SDL_RenderGeometry(R, f->tex, verts, q * 4, indices, q * 6);
  return pen - x - (pen > x ? gap : 0);
}

float ui_text_spaced(float x, float y, float size, bool bold, float spacing, UiColor c, const char* s) {
  return s ? textRun(x, y, size, bold, spacing, c, s, -1, true) : 0;
}
float ui_text(float x, float y, float size, bool bold, UiColor c, const char* s) { return ui_text_spaced(x, y, size, bold, 0, c, s); }
float ui_text_width_spaced(float size, bool bold, float spacing, const char* s) {
  return s ? textRun(0, 0, size, bold, spacing, (UiColor) {0}, s, -1, false) : 0;
}
float ui_text_width(float size, bool bold, const char* s) { return ui_text_width_spaced(size, bold, 0, s); }

float ui_text_fit(float x, float y, float w, float size, bool bold, UiColor c, const char* s) {
  if(s == NULL) return 0;
  if(ui_text_width(size, bold, s) <= w) return ui_text(x, y, size, bold, c, s);
  float dots = ui_text_width(size, bold, "…");
  int len = (int) strlen(s);
  while(len > 0) {
    len--;
    while(len > 0 && ((unsigned char) s[len] & 0xC0) == 0x80) len--;
    if(textRun(0, 0, size, bold, 0, c, s, len, false) + dots <= w) break;
  }
  float used = textRun(x, y, size, bold, 0, c, s, len, true);
  return used + ui_text(x + used, y, size, bold, c, "…");
}

float ui_wrap(float x, float y, float w, float size, bool bold, UiColor c, const char* s, int maxLines, bool draw) {
  if(s == NULL || !*s) return 0;
  float line = ui_line(size), y0 = y;
  int lines = 0;
  while(*s) {
    // The longest run of whole words that fits (or one word cut, if even that doesn't).
    int fit = 0, lastSpace = -1, i = 0;
    while(s[i] && s[i] != '\n') {
      const char* p = s + i;
      utf8(&p);
      int next = (int) (p - s);
      if(textRun(0, 0, size, bold, 0, c, s, next, false) > w && i > 0) break;
      if(s[i] == ' ') lastSpace = i;
      i = next;
      fit = i;
    }
    if(s[fit] && s[fit] != '\n' && lastSpace > 0) fit = lastSpace;
    lines++;
    bool last = maxLines > 0 && lines == maxLines && s[fit] && s[fit + (s[fit] == '\n')];
    if(draw) {
      if(last) {
        char buf[1024];
        SDL_snprintf(buf, sizeof(buf), "%s", s);
        for(char* n = buf; *n; n++) if(*n == '\n') *n = ' ';
        ui_text_fit(x, y, w, size, bold, c, buf);
      } else {
        textRun(x, y, size, bold, 0, c, s, fit, true);
      }
    }
    y += line;
    if(last) break;
    s += fit;
    if(*s == '\n' || *s == ' ') s++;
  }
  return y - y0;
}

// ---- Shapes --------------------------------------------------------------------------------

#define SEG 8
#define OUTLINE (4 * (SEG + 1))

// The outline of a rounded rectangle, clockwise from the top left corner's start.
static void outline(SDL_FRect r, float rad, SDL_FPoint* p) {
  rad = SDL_min(rad, SDL_min(r.w, r.h) / 2);
  if(rad < 0) rad = 0;
  const float cx[4] = {r.x + rad, r.x + r.w - rad, r.x + r.w - rad, r.x + rad};
  const float cy[4] = {r.y + rad, r.y + rad, r.y + r.h - rad, r.y + r.h - rad};
  int n = 0;
  for(int k = 0; k < 4; k++) {
    float start = SDL_PI_F * (1.0f + k * 0.5f);
    for(int i = 0; i <= SEG; i++) {
      float a = start + (SDL_PI_F / 2) * i / SEG;
      p[n++] = (SDL_FPoint) {cx[k] + SDL_cosf(a) * rad, cy[k] + SDL_sinf(a) * rad};
    }
  }
}

static SDL_FRect grow(SDL_FRect r, float d) { return (SDL_FRect) {r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d}; }

static SDL_FColor fc(UiColor c) { return (SDL_FColor) {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f}; }

// A band between two outlines.
static void band(const SDL_FPoint* a, SDL_FColor ca, const SDL_FPoint* b, SDL_FColor cb) {
  SDL_Vertex v[OUTLINE * 2];
  int ix[OUTLINE * 6];
  for(int i = 0; i < OUTLINE; i++) {
    v[i * 2] = (SDL_Vertex) {a[i], ca, {0, 0}};
    v[i * 2 + 1] = (SDL_Vertex) {b[i], cb, {0, 0}};
    int j = (i + 1) % OUTLINE;
    int* t = ix + i * 6;
    t[0] = i * 2; t[1] = i * 2 + 1; t[2] = j * 2 + 1;
    t[3] = i * 2; t[4] = j * 2 + 1; t[5] = j * 2;
  }
  SDL_RenderGeometry(R, NULL, v, OUTLINE * 2, ix, OUTLINE * 6);
}

void ui_rect(SDL_FRect r, UiColor c) {
  SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
  SDL_RenderFillRect(R, &r);
}

void ui_rrect(SDL_FRect r, float rad, UiColor c) {
  if(c.a == 0 || r.w <= 0 || r.h <= 0) return;
  SDL_FPoint in[OUTLINE], out[OUTLINE];
  SDL_FRect core = grow(r, -0.5f);
  outline(core, rad - 0.5f, in);
  outline(grow(r, 0.5f), rad + 0.5f, out);
  SDL_FColor col = fc(c), clear = col;
  clear.a = 0;
  SDL_Vertex v[OUTLINE + 1];
  int ix[OUTLINE * 3];
  v[OUTLINE] = (SDL_Vertex) {{core.x + core.w / 2, core.y + core.h / 2}, col, {0, 0}};
  for(int i = 0; i < OUTLINE; i++) {
    v[i] = (SDL_Vertex) {in[i], col, {0, 0}};
    ix[i * 3] = OUTLINE;
    ix[i * 3 + 1] = i;
    ix[i * 3 + 2] = (i + 1) % OUTLINE;
  }
  SDL_RenderGeometry(R, NULL, v, OUTLINE + 1, ix, OUTLINE * 3);
  band(in, col, out, clear);
}

void ui_rrect_stroke(SDL_FRect r, float rad, float width, UiColor c) {
  if(c.a == 0 || width <= 0) return;
  SDL_FPoint o1[OUTLINE], o2[OUTLINE], i1[OUTLINE], i2[OUTLINE];
  outline(grow(r, 0.5f), rad + 0.5f, o1);
  outline(grow(r, -0.5f), rad - 0.5f, o2);
  outline(grow(r, -width + 0.5f), rad - width + 0.5f, i1);
  outline(grow(r, -width - 0.5f), rad - width - 0.5f, i2);
  SDL_FColor col = fc(c), clear = col;
  clear.a = 0;
  band(o1, clear, o2, col);
  if(width > 1) band(o2, col, i1, col);
  band(i1, col, i2, clear);
}

void ui_gradient_h(SDL_FRect r, UiColor left, UiColor middle, UiColor right) {
  SDL_FColor a = fc(left), b = fc(middle), c = fc(right);
  float m = r.x + r.w / 2;
  SDL_Vertex v[6] = {
    {{r.x, r.y}, a, {0, 0}}, {{m, r.y}, b, {0, 0}}, {{r.x + r.w, r.y}, c, {0, 0}},
    {{r.x, r.y + r.h}, a, {0, 0}}, {{m, r.y + r.h}, b, {0, 0}}, {{r.x + r.w, r.y + r.h}, c, {0, 0}},
  };
  int ix[12] = {0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4};
  SDL_RenderGeometry(R, NULL, v, 6, ix, 12);
}

// ---- Pictures ------------------------------------------------------------------------------

SDL_Texture* ui_rgba(const Uint8* pixels, int w, int h, bool nearest) {
  SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, (void*) pixels, w * 4);
  if(s == NULL) return NULL;
  SDL_Texture* t = SDL_CreateTextureFromSurface(R, s);
  SDL_DestroySurface(s);
  if(t) {
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
  }
  return t;
}

SDL_Texture* ui_png(const void* data, size_t size, bool nearest) {
  int w, h, n;
  Uint8* px = stbi_load_from_memory(data, (int) size, &w, &h, &n, 4);
  if(px == NULL) return NULL;
  SDL_Texture* t = ui_rgba(px, w, h, nearest);
  stbi_image_free(px);
  return t;
}

static SDL_Texture* images[UI_IMG_COUNT];

SDL_Texture* ui_image(int which) {
  if(which < 0 || which >= UI_IMG_COUNT) return NULL;
  if(images[which] == NULL) {
    if(which == UI_IMG_BANNER) images[which] = ui_png(kUiBanner, sizeof(kUiBanner), false);
    if(which == UI_IMG_LOGO) images[which] = ui_png(kUiLogo, sizeof(kUiLogo), false);
    if(which == UI_IMG_GITHUB) images[which] = ui_png(kUiGithub, sizeof(kUiGithub), false);
  }
  return images[which];
}

void ui_picture(SDL_Texture* t, SDL_FRect r, float alpha) {
  if(t == NULL) return;
  SDL_SetTextureAlphaModFloat(t, alpha);
  SDL_RenderTexture(R, t, NULL, &r);
  SDL_SetTextureAlphaModFloat(t, 1);
}

void ui_youtube(SDL_FRect r) {
  ui_rrect(r, r.h / 4, (UiColor) {255, 0, 51, 255});
  float s = r.h / 20;
  SDL_FColor w = {1, 1, 1, 1};
  SDL_Vertex v[3] = {
    {{r.x + 11.2f * s, r.y + 5.6f * s}, w, {0, 0}},
    {{r.x + 19 * s, r.y + 10 * s}, w, {0, 0}},
    {{r.x + 11.2f * s, r.y + 14.4f * s}, w, {0, 0}},
  };
  SDL_RenderGeometry(R, NULL, v, 3, NULL, 0);
}

void ui_background(float w, float h) {
  SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
  ui_rect((SDL_FRect) {0, 0, w, h}, UI_BG);
  SDL_Texture* b = ui_image(UI_IMG_BANNER);
  if(b) {
    // Fills the screen, cut at the sides or top and bottom (as Android's centerCrop).
    float bw, bh;
    SDL_GetTextureSize(b, &bw, &bh);
    float s = SDL_max(w / bw, h / bh);
    ui_picture(b, (SDL_FRect) {(w - bw * s) / 2, (h - bh * s) / 2, bw * s, bh * s}, 0.7f);
  }
  ui_gradient_h((SDL_FRect) {0, 0, w, h}, (UiColor) {16, 6, 30, 235}, (UiColor) {16, 6, 30, 150}, (UiColor) {16, 6, 30, 205});
}

// ---- Set up --------------------------------------------------------------------------------

bool ui_init(SDL_Renderer* renderer) {
  if(R != renderer) ui_quit();
  R = renderer;
  static const struct { const unsigned char* data; } kFonts[FONT_COUNT] = {
    {kUiFontRegular}, {kUiFontBold}, {kUiFontSymbols}, {kUiFontSymbols2}, {kUiFontMath}, {kUiFontArrows},
  };
  for(int i = 0; i < FONT_COUNT; i++)
    if(!fontOk[i]) fontOk[i] = stbtt_InitFont(&fonts[i], kFonts[i].data, stbtt_GetFontOffsetForIndex(kFonts[i].data, 0)) != 0;
  return fontOk[FONT_REGULAR] && fontOk[FONT_BOLD];
}

void ui_quit(void) {
  for(int i = 0; i < N_FACES; i++) {
    if(faces[i].tex) SDL_DestroyTexture(faces[i].tex);
    memset(&faces[i], 0, sizeof(faces[i]));
  }
  for(int i = 0; i < UI_IMG_COUNT; i++) {
    if(images[i]) SDL_DestroyTexture(images[i]);
    images[i] = NULL;
  }
  R = NULL;
}

void ui_frame(float w, float h) {
  // Laid out for a handheld's screen (about 820 x 450 dp): the scale that fits it.
  ui_dp = SDL_min(h / 450.0f, w / 820.0f);
  if(ui_dp < 0.5f) ui_dp = 0.5f;
  SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
}

// ---- Lists ---------------------------------------------------------------------------------

void ui_list_begin(UiList* l) {
  l->count = 0;
}

UiRow* ui_list_add(UiList* l, UiRowKind kind, int id, const char* label, const char* desc) {
  if(l->count >= UI_LIST_MAX) return &l->rows[UI_LIST_MAX - 1];
  UiRow* r = &l->rows[l->count++];
  memset(r, 0, sizeof(*r));
  r->kind = kind;
  r->id = id;
  r->label = label;
  r->desc = desc;
  return r;
}

bool ui_row_focusable(const UiRow* r) { return r->kind != UI_ROW_SECTION && r->kind != UI_ROW_NOTE; }

void ui_list_fix_selection(UiList* l) {
  if(l->sel >= l->count) l->sel = l->count - 1;
  if(l->sel >= 0 && ui_row_focusable(&l->rows[l->sel])) return;
  for(int i = SDL_max(l->sel, 0); i < l->count; i++) if(ui_row_focusable(&l->rows[i])) { l->sel = i; return; }
  for(int i = 0; i < l->count; i++) if(ui_row_focusable(&l->rows[i])) { l->sel = i; return; }
  l->sel = -1;
}

void ui_list_move(UiList* l, int d) {
  if(l->count == 0) return;
  l->freeScroll = false;
  int i = l->sel < 0 ? -1 : l->sel;
  for(int n = 0; n < l->count; n++) {
    i = (i + d + l->count) % l->count;
    if(ui_row_focusable(&l->rows[i])) { l->sel = i; return; }
  }
}

void ui_list_select_id(UiList* l, int id) {
  for(int i = 0; i < l->count; i++) if(l->rows[i].id == id && ui_row_focusable(&l->rows[i])) { l->sel = i; return; }
}

int ui_list_selected_id(const UiList* l) { return l->sel >= 0 && l->sel < l->count ? l->rows[l->sel].id : -1; }

// A row's value as shown: ◀ v ▶ for an option that can change.
static void valueText(const UiRow* r, char* out, size_t size) {
  if(r->kind == UI_ROW_OPTION && !r->dim) SDL_snprintf(out, size, "◀  %s  ▶", r->value);
  else SDL_snprintf(out, size, "%s", r->value);
}

static float rowLayout(UiList* l, int i, float w, bool draw, float x, float y) {
  UiRow* r = &l->rows[i];
  float m = dp(l->margin);
  if(r->kind == UI_ROW_SECTION) {
    float top = dp(l->descOnSelected ? 12 : 14);
    if(draw) {
      char up[160];
      SDL_snprintf(up, sizeof(up), "%s", r->label);
      for(char* c = up; *c; c++) if(*c >= 'a' && *c <= 'z') *c -= 32;
      // The accented small letters, as capitals.
      static const char* const kLow[] = {"á", "à", "â", "ã", "é", "ê", "í", "ó", "ô", "õ", "ú", "ç"};
      static const char* const kUp[] = {"Á", "À", "Â", "Ã", "É", "Ê", "Í", "Ó", "Ô", "Õ", "Ú", "Ç"};
      for(char* c = up; *c; c++)
        for(int k = 0; k < 12; k++) if(strncmp(c, kLow[k], 2) == 0) memcpy(c, kUp[k], 2);
      ui_text_spaced(x + m + dp(6), y + top, 14, true, 0.15f, UI_ACCENT, up);
    }
    return top + ui_line(14) + dp(4);
  }
  if(r->kind == UI_ROW_NOTE) {
    float size = r->noteSize > 0 ? r->noteSize : 14;
    UiColor c = r->noteColor.a ? r->noteColor : UI_INK_DIM;
    float h = ui_wrap(x + m + dp(6), y, w - 2 * m - dp(10), size, false, c, r->label, 0, draw);
    return h + dp(10);
  }
  bool sel = i == l->sel;
  float a = r->alpha > 0 ? r->alpha : 1;
  SDL_FRect box = {x + m, y, w - 2 * m, 0};
  float pad = dp(18), padY = dp(l->padY > 0 ? l->padY : 12);
  float iconW = r->icon ? dp(44) + dp(14) : 0;
  char value[128] = "";
  if(r->value[0]) valueText(r, value, sizeof(value));
  float valueSize = r->kind == UI_ROW_ITEM ? 16 : 17;
  float valueW = value[0] ? ui_text_width(valueSize, true, value) + dp(12) : 0;
  float textW = box.w - 2 * pad - valueW - iconW;
  bool showDesc = r->desc && r->desc[0] && (!l->descOnSelected || sel || r->keepDesc);
  float labelH = ui_line(17);
  float descH = showDesc ? ui_wrap(0, 0, textW, 13, false, UI_INK, r->desc, 0, false) : 0;
  float fieldH = r->kind == UI_ROW_FIELD ? ui_line(17) + dp(14) + dp(6) : 0;
  float contentH = labelH + descH + fieldH;
  if(r->icon && contentH < dp(44)) contentH = dp(44);
  box.h = contentH + 2 * padY;
  if(draw) {
    UiColor bg = ui_alpha(sel ? UI_CARD_FOCUS : UI_CARD, a);
    SDL_FRect shown = sel ? grow(box, box.w * 0.004f) : box;
    ui_rrect(shown, dp(16), bg);
    if(sel) ui_rrect_stroke(shown, dp(16), dp(3), UI_ACCENT);
    float tx = box.x + pad + iconW;
    float textTop = box.y + padY + (contentH - (labelH + descH + fieldH)) / 2;
    if(r->icon) ui_picture(r->icon, (SDL_FRect) {box.x + pad, box.y + padY + (contentH - dp(44)) / 2, dp(44), dp(44)}, a);
    bool accentLabel = r->kind == UI_ROW_ACTION;
    UiColor label = sel ? (accentLabel ? UI_ACCENT_DARK : UI_TEXT_ON_FOCUS) : r->dim ? UI_INK_DIM : accentLabel ? UI_ACCENT : UI_INK;
    ui_text_fit(tx, textTop, textW, 17, true, ui_alpha(label, a), r->label);
    if(showDesc) ui_wrap(tx, textTop + labelH, textW, 13, false, ui_alpha(sel ? UI_TEXT_ON_FOCUS : UI_INK_DIM, a), r->desc, 0, true);
    if(r->kind == UI_ROW_FIELD) {
      SDL_FRect f = {tx, textTop + labelH + descH + dp(6), textW, ui_line(17) + dp(14)};
      ui_rrect(f, dp(10), sel ? (UiColor) {255, 255, 255, 255} : (UiColor) {12, 4, 24, 200});
      if(r->editing) ui_rrect_stroke(f, dp(10), dp(2), UI_ACCENT);
      char shownText[128];
      if(r->secret) {
        size_t n = SDL_strlen(r->value), k = 0;
        for(size_t c = 0; c < n && k + 3 < sizeof(shownText); c++) { memcpy(shownText + k, "•", 3); k += 3; }
        shownText[k] = 0;
      } else {
        SDL_snprintf(shownText, sizeof(shownText), "%s", r->value);
      }
      bool empty = !shownText[0];
      UiColor tc = sel ? UI_TEXT_ON_FOCUS : UI_INK;
      float used = ui_text_fit(f.x + dp(10), f.y + dp(7), f.w - dp(20), 17, false, empty ? ui_alpha(tc, 0.45f) : tc,
                               empty ? S(S_cheevos_type_here) : shownText);
      if(r->editing && (SDL_GetTicks() / 500) % 2 == 0)
        ui_rect((SDL_FRect) {f.x + dp(10) + (empty ? 0 : used) + dp(1), f.y + dp(6), dp(2), ui_line(17)}, tc);
    }
    if(value[0]) {
      UiColor vc = sel ? (r->dim ? UI_TEXT_ON_FOCUS : UI_ACCENT_DARK) : r->dim ? UI_INK_DIM : UI_ACCENT;
      float vx = box.x + box.w - pad - valueW + dp(12);
      float vy = box.y + padY + (contentH - ui_line(valueSize)) / 2;
      if(r->kind == UI_ROW_OPTION) vy = textTop + (showDesc ? (labelH + descH - ui_line(valueSize)) / 2 : 0);
      ui_text(vx, vy, valueSize, true, ui_alpha(vc, a), value);
      l->valueRect[i] = (SDL_FRect) {vx, box.y, valueW, box.h};
    } else {
      l->valueRect[i] = (SDL_FRect) {0, 0, 0, 0};
    }
  }
  l->rowRect[i] = box;
  return box.h + dp(l->gap > 0 ? l->gap : 8);
}

void ui_list_draw(UiList* l, SDL_FRect area) {
  l->area = area;
  // Where the rows fall (at scroll 0), to keep the selected one in view.
  float y = 0, selTop = 0, selBottom = 0;
  int firstFocus = -1;
  for(int i = 0; i < l->count; i++) {
    float h = rowLayout(l, i, area.w, false, 0, 0);
    if(firstFocus < 0 && ui_row_focusable(&l->rows[i])) firstFocus = i;
    if(i == l->sel) { selTop = y; selBottom = y + l->rowRect[i].h; }
    y += h;
  }
  l->contentH = y;
  float maxScroll = SDL_max(0.0f, l->contentH - area.h);
  float want = l->scroll;
  if(!l->freeScroll && l->sel >= 0) {
    if(l->sel == firstFocus) want = 0;
    else if(selTop - dp(30) < want) want = selTop - dp(30);
    else if(selBottom + dp(16) > want + area.h) want = selBottom + dp(16) - area.h;
  }
  if(want > maxScroll) want = maxScroll;
  if(want < 0) want = 0;
  if(l->freeScroll) l->scroll = want;
  else l->scroll += (want - l->scroll) * 0.35f;
  if(SDL_fabsf(want - l->scroll) < 0.5f) l->scroll = want;
  SDL_Rect clip = {(int) area.x, (int) area.y, (int) SDL_ceilf(area.w), (int) SDL_ceilf(area.h)};
  SDL_SetRenderClipRect(R, &clip);
  y = area.y - l->scroll;
  for(int i = 0; i < l->count; i++) {
    float h = rowLayout(l, i, area.w, false, area.x, y);
    if(y + h >= area.y - dp(20) && y <= area.y + area.h + dp(20)) rowLayout(l, i, area.w, true, area.x, y);
    else l->rowRect[i] = (SDL_FRect) {0, 0, 0, 0};
    y += h;
  }
  SDL_SetRenderClipRect(R, NULL);
}

int ui_list_hit(const UiList* l, float x, float y, bool* back) {
  if(!ui_inside(l->area, x, y)) return -1;
  for(int i = 0; i < l->count; i++) {
    if(!ui_row_focusable(&l->rows[i]) || !ui_inside(l->rowRect[i], x, y)) continue;
    const SDL_FRect* v = &l->valueRect[i];
    if(back) *back = v->w > 0 && x >= v->x && x < v->x + v->w / 2;
    return i;
  }
  return -1;
}

void ui_list_wheel(UiList* l, float dy) {
  l->freeScroll = true;
  l->scroll += dy;
}

// ---- Chips and hints -----------------------------------------------------------------------

float ui_chip_width(const char* text) { return ui_text_width(14, true, text) + dp(28); }

float ui_chip(float x, float y, const char* text, bool on, bool focus, bool dim, SDL_FRect* out) {
  float w = ui_chip_width(text), h = ui_line(14) + dp(10);
  SDL_FRect r = {x, y, w, h};
  if(out) *out = r;
  SDL_FRect shown = focus ? grow(r, w * 0.03f) : r;
  ui_rrect(shown, h / 2, on ? UI_CARD_FOCUS : UI_CARD);
  if(focus) ui_rrect_stroke(shown, h / 2, dp(3), on ? UI_ACCENT_DARK : UI_ACCENT);
  else if(on) ui_rrect_stroke(shown, h / 2, dp(2), UI_ACCENT);
  float tw = ui_text_width(14, on, text);
  ui_text(x + (w - tw) / 2, y + dp(5), 14, on, on ? UI_TEXT_ON_FOCUS : dim ? UI_INK_DIM : UI_INK, text);
  return w;
}

float ui_hints(float x, float y, float size, const char* const* pairs, bool draw) {
  float x0 = x;
  for(int i = 0; pairs[i] && pairs[i + 1]; i += 2) {
    if(draw) ui_text(x, y, size, true, UI_ACCENT, pairs[i]);
    x += ui_text_width(size, true, pairs[i]) + dp(6);
    if(draw) ui_text(x, y, size, false, UI_INK_DIM, pairs[i + 1]);
    x += ui_text_width(size, false, pairs[i + 1]) + dp(18);
  }
  return x - x0;
}

int ui_nav(const SDL_FRect* rects, const bool* ok, int n, int cur, int dir) {
  if(cur < 0 || cur >= n) return 0;
  SDL_FRect c = rects[cur];
  float cx = c.x + c.w / 2, cy = c.y + c.h / 2;
  int best = cur;
  float bestScore = 1e30f;
  for(int i = 0; i < n; i++) {
    if(i == cur || (ok && !ok[i])) continue;
    SDL_FRect r = rects[i];
    float rx = r.x + r.w / 2, ry = r.y + r.h / 2;
    float main, side;
    // The gap along the direction (edge to edge) and the offset across it.
    if(dir == 0) { main = c.y - (r.y + r.h); side = SDL_fabsf(rx - cx); if(ry >= cy) continue; }
    else if(dir == 1) { main = r.y - (c.y + c.h); side = SDL_fabsf(rx - cx); if(ry <= cy) continue; }
    else if(dir == 2) { main = c.x - (r.x + r.w); side = SDL_fabsf(ry - cy); if(rx >= cx) continue; }
    else { main = r.x - (c.x + c.w); side = SDL_fabsf(ry - cy); if(rx <= cx) continue; }
    // Overlapping across the direction counts as in line.
    bool inLine = dir < 2 ? (r.x < c.x + c.w && r.x + r.w > c.x) : (r.y < c.y + c.h && r.y + r.h > c.y);
    float score = SDL_max(main, 0.0f) + (inLine ? 0 : side * 2 + 1000);
    if(score < bestScore) { bestScore = score; best = i; }
  }
  return best;
}
