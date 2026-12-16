// The TP4Droid look for the launcher and the game's options menu on Mac, Windows, Linux and
// iPhone: the Android app's colours, cards, chips and option lists (LauncherActivity.java,
// GameMenu.java), drawn with SDL. Sizes are in the Android app's dp (and sp for text): the
// layout is made for a screen about 820 x 450 dp and scales with the window (ui_frame).
#ifndef TG_UI_H
#define TG_UI_H

#include <SDL3/SDL.h>
#include <stdbool.h>

#include "ui_strings.h"

typedef struct { Uint8 r, g, b, a; } UiColor;

// The logo's sunset.
#define UI_INK ((UiColor) {250, 240, 232, 255})
#define UI_INK_DIM ((UiColor) {196, 180, 206, 255})
#define UI_ACCENT ((UiColor) {255, 160, 70, 255})
#define UI_ACCENT_DARK ((UiColor) {170, 70, 20, 255})
#define UI_CARD ((UiColor) {30, 14, 50, 214})
#define UI_CARD_FOCUS ((UiColor) {255, 242, 228, 255})
#define UI_TEXT_ON_FOCUS ((UiColor) {40, 16, 50, 255})
#define UI_OK ((UiColor) {120, 220, 140, 255})
#define UI_WARN ((UiColor) {255, 190, 90, 255})
#define UI_BAD ((UiColor) {255, 120, 110, 255})
#define UI_PANEL ((UiColor) {18, 9, 32, 236})
#define UI_BG ((UiColor) {18, 9, 32, 255})

// The renderer to draw with (fonts and pictures are made for it). Call again if it changes.
bool ui_init(SDL_Renderer* renderer);
void ui_quit(void);
// At the start of each frame: the area to lay out in (pixels), which sets the scale.
void ui_frame(float w, float h);
extern float ui_dp;  // pixels per dp this frame
static inline float dp(float v) { return v * ui_dp; }

// The language of the texts (S(), from ui_strings.h).
extern bool ui_portuguese;
static inline const char* S(int id) { return kUiStrings[id][ui_portuguese ? 1 : 0]; }

// Text, UTF-8. size in sp; bold is the condensed bold the Android app uses. y is the top of
// the line; the line is ui_line(size) high. Returns the width drawn.
float ui_text(float x, float y, float size, bool bold, UiColor c, const char* s);
float ui_text_spaced(float x, float y, float size, bool bold, float spacing, UiColor c, const char* s);
float ui_text_width(float size, bool bold, const char* s);
float ui_text_width_spaced(float size, bool bold, float spacing, const char* s);
float ui_line(float size);
// Text wrapped to width w (also at '\n'); at most maxLines (0: any, the last one cut with
// "…"). Draws only if draw; returns the height.
float ui_wrap(float x, float y, float w, float size, bool bold, UiColor c, const char* s, int maxLines, bool draw);
// One line cut to width w with "…" if it doesn't fit.
float ui_text_fit(float x, float y, float w, float size, bool bold, UiColor c, const char* s);

// Shapes, with softened edges.
void ui_rect(SDL_FRect r, UiColor c);
void ui_rrect(SDL_FRect r, float radius, UiColor c);
void ui_rrect_stroke(SDL_FRect r, float radius, float width, UiColor c);
void ui_gradient_h(SDL_FRect r, UiColor left, UiColor middle, UiColor right);

// Pictures: a PNG (from memory) as a texture.
SDL_Texture* ui_png(const void* data, size_t size, bool nearest);
SDL_Texture* ui_rgba(const Uint8* pixels, int w, int h, bool nearest);
// The built-in ones.
enum { UI_IMG_BANNER, UI_IMG_LOGO, UI_IMG_GITHUB, UI_IMG_COUNT };
SDL_Texture* ui_image(int which);
void ui_picture(SDL_Texture* t, SDL_FRect r, float alpha);

// The YouTube mark: a red rounded box with a white triangle.
void ui_youtube(SDL_FRect r);
// The page background: the banner, dimmed, under the shade (as the Android launcher).
void ui_background(float w, float h);

static inline bool ui_inside(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
static inline UiColor ui_alpha(UiColor c, float a) { c.a = (Uint8) (c.a * (a < 0 ? 0 : a > 1 ? 1 : a)); return c; }

// ---- A list of options and actions (the settings pages and the game's menu) ---------------

typedef enum {
  UI_ROW_SECTION,  // an orange heading
  UI_ROW_NOTE,     // a paragraph
  UI_ROW_OPTION,   // a label, a description and a value to step through (◀ value ▶)
  UI_ROW_ACTION,   // something to do: an orange label and a description
  UI_ROW_ITEM,     // a label, a description and a fixed value (achievements, buttons)
  UI_ROW_FIELD,    // a text box (log in)
} UiRowKind;

typedef struct {
  UiRowKind kind;
  int id;  // the caller's
  const char* label;
  const char* desc;
  char value[96];
  bool dim;         // can't change now (greyed)
  bool keepDesc;    // the description shows when not selected too (else only on the selected row)
  float alpha;      // 0: 1
  SDL_Texture* icon;  // a picture before the texts (badges)
  float noteSize;   // UI_ROW_NOTE: text size (0: 14)
  UiColor noteColor;
  bool secret;      // UI_ROW_FIELD: a password (dots)
  bool editing;     // UI_ROW_FIELD: taking typing now
} UiRow;

#define UI_LIST_MAX 160

typedef struct {
  UiRow rows[UI_LIST_MAX];
  int count;
  int sel;         // the selected row (a focusable one), or -1
  float scroll;    // pixels
  bool freeScroll; // scrolled by the wheel or a finger: the list doesn't follow the selection
  bool descOnSelected;  // the game menu: descriptions only on the selected row
  float margin;    // dp left and right of the rows
  float gap;       // dp between rows
  float padY;      // dp above and below the row's texts
  // Set by ui_list_draw: where each row is (screen pixels), for touches and clicks.
  SDL_FRect area;
  SDL_FRect rowRect[UI_LIST_MAX];
  SDL_FRect valueRect[UI_LIST_MAX];
  float contentH;
} UiList;

void ui_list_begin(UiList* l);  // empties it, keeping the selection and scroll
UiRow* ui_list_add(UiList* l, UiRowKind kind, int id, const char* label, const char* desc);
bool ui_row_focusable(const UiRow* r);
void ui_list_fix_selection(UiList* l);  // after building: the selection on a focusable row
void ui_list_move(UiList* l, int d);
void ui_list_select_id(UiList* l, int id);
int ui_list_selected_id(const UiList* l);  // -1: none
void ui_list_draw(UiList* l, SDL_FRect area);
// The row under (x, y), or -1; *back: on the value's left half (◀).
int ui_list_hit(const UiList* l, float x, float y, bool* back);
void ui_list_wheel(UiList* l, float dy);  // pixels

// A chip (the games, the menu's tabs): returns its width. on: lit; focus: selected.
float ui_chip(float x, float y, const char* text, bool on, bool focus, bool dim, SDL_FRect* out);
float ui_chip_width(const char* text);
// The footer's button hints: glyph then label, pairs ending with NULL. Returns the width.
float ui_hints(float x, float y, float size, const char* const* pairs, bool draw);

// Moves between rectangles with a direction (0 up, 1 down, 2 left, 3 right): the nearest one
// that way, or cur.
int ui_nav(const SDL_FRect* rects, const bool* ok, int n, int cur, int dir);

#endif
