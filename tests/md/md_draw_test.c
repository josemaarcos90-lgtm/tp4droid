// The race drawn from the game's state (src/md/md_draw.h) against the original's picture.
//
//   md_draw_test <rom> [--state <start.state> --input <input.txt>] [--frames N] [--every N]
//                [--out <prefix>] [--margin M] [--shots a,b,c]
//
// At the start of a race frame ($67B6) the machine is copied. On one copy the original 68000
// code goes on: it builds the picture, sends it at the vertical interrupt, and our VDP draws
// it. On the other md_draw draws the same state with no margin: lines 8 to 207 must be equal.
// The wide picture of the same state is checked too: its middle is the original's but for the
// dashboard (which goes to the sides) and what the VDP's sprite limits left out; with rain,
// the drops are as many at the sides, above and below as in the middle.
// --shots writes wide pictures of the first race frame at or after those frames.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_draw.h"
#include "md/md_port.h"
#include "md/md_tg2.h"

static uint16_t scripted(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  if((frame >= 3700 && frame < 3790) || (frame >= 4300 && frame < 4420)) b |= MD_RIGHT;
  if((frame >= 3950 && frame < 4060) || (frame >= 4600 && frame < 4700)) b |= MD_LEFT;
  return b;
}

// A crash report's input: frame, player, names joined by + (S, T and K are analog levels).
static struct { long frame; uint16_t buttons; int level[3]; } in[8192];
static int inCount;
static bool loadInput(const char* path) {
  static const struct { const char* name; uint16_t bit; } names[] = {
    {"UP", MD_UP}, {"DOWN", MD_DOWN}, {"LEFT", MD_LEFT}, {"RIGHT", MD_RIGHT},
    {"Y", MD_A}, {"B", MD_B}, {"A", MD_C}, {"START", MD_START},
  };
  FILE* f = fopen(path, "r");
  if(f == NULL) return false;
  char line[256], text[200];
  long frame;
  int player;
  while(inCount < 8192 && fgets(line, sizeof line, f)) {
    if(sscanf(line, "%ld %d %199s", &frame, &player, text) != 3 || player != 1) continue;
    in[inCount].frame = frame;
    for(char* t = strtok(text, "+"); t; t = strtok(NULL, "+")) {
      const char* a = strchr("STK", t[0]);
      if(a && t[1] >= '0' && t[1] <= '9') { in[inCount].level[a - "STK"] = atoi(t + 1); continue; }
      for(size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if(!strcmp(t, names[i].name)) in[inCount].buttons |= names[i].bit;
    }
    inCount++;
  }
  fclose(f);
  return true;
}

static void* readFile(const char* path, size_t* size) {
  FILE* f = fopen(path, "rb");
  if(f == NULL) return NULL;
  fseek(f, 0, SEEK_END);
  *size = (size_t) ftell(f);
  rewind(f);
  void* p = malloc(*size);
  if(p && fread(p, 1, *size, f) != *size) { free(p); p = NULL; }
  fclose(f);
  return p;
}

static void writePpm(const char* prefix, long frame, const char* what, const uint32_t* px, int w, int h, int stride) {
  char path[512];
  snprintf(path, sizeof path, "%s%06ld-%s.ppm", prefix, frame, what);
  FILE* f = fopen(path, "wb");
  if(f == NULL) return;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++) {
      uint32_t c = px[y * stride + x];
      fputc((int) (c >> 16 & 255), f); fputc((int) (c >> 8 & 255), f); fputc((int) (c & 255), f);
    }
  fclose(f);
}

enum { kRain = 0x8408 - 0x5FF0 };   // in the RAM: the track has rain
static bool isDash(int y, int x) { return y < 112 && (x < 72 || x >= 168); }

typedef struct Test {
  Md *ref, *state;       // the copy the original goes on from; the state at the frame's start
  MdDraw* draw;
  bool asked, taken;     // take the next race frame's start; it was taken
} Test;

static void onStep(void* ctx, Md* md) {
  Test* t = ctx;
  if(!t->asked || md->cpu.pc != 0x67B6) return;
  md_save_state(md, (uint8_t*) t->state);
  t->asked = false;
  t->taken = true;
}

int main(int argc, char** argv) {
  const char *state = NULL, *input = NULL, *out = NULL, *shotList = "";
  long frames = 5000, every = 25;
  int margin = 43;
  if(argc < 2) { printf("SKIP: needs the Mega Drive Top Gear 2 ROM\n"); return 0; }
  for(int i = 2; i + 1 < argc; i += 2) {
    if(!strcmp(argv[i], "--state")) state = argv[i + 1];
    else if(!strcmp(argv[i], "--input")) input = argv[i + 1];
    else if(!strcmp(argv[i], "--frames")) frames = atol(argv[i + 1]);
    else if(!strcmp(argv[i], "--every")) every = atol(argv[i + 1]);
    else if(!strcmp(argv[i], "--out")) out = argv[i + 1];
    else if(!strcmp(argv[i], "--margin")) margin = atoi(argv[i + 1]);
    else if(!strcmp(argv[i], "--shots")) shotList = argv[i + 1];
    else { fprintf(stderr, "unknown %s\n", argv[i]); return 2; }
  }
  size_t size = 0, stateSize = 0;
  uint8_t* rom = argv[1][0] ? readFile(argv[1], &size) : NULL;
  if(rom == NULL) { printf("SKIP: needs the Mega Drive Top Gear 2 ROM\n"); return 0; }
  MdTg2* g = md_tg2_create(rom, size);
  Test t = {md_create(rom, size), malloc(sizeof(Md)), md_draw_create(rom, size), false, false};
  if(g == NULL || t.ref == NULL || t.state == NULL || t.draw == NULL) return 2;
  if(state) {
    uint8_t* s = readFile(state, &stateSize);
    if(s == NULL || !md_tg2_load_state(g, s, (int) stateSize)) { fprintf(stderr, "can't load %s\n", state); return 2; }
    free(s);
  }
  if(input && !loadInput(input)) { fprintf(stderr, "can't read %s\n", input); return 2; }
  Md* md = (Md*) md_tg2_md(g);   // the hook below only reads
  static int16_t sound[800 * 2];
  static uint32_t mine[448 * 224], wide[448 * 224], loose[448 * 224], dry[448 * 224];
  long edge = 0, middles = 0, toldWide = 0, overLimit = 0, strange = 0, area[5] = {0}, drops[5] = {0}, compared = 0, equal = 0, pixels = 0;
  for(long f = 0; f < frames; f++) {
    uint16_t b = scripted(f);
    if(input) {
      b = 0;
      int lv[3] = {0, 0, 0};
      for(int i = 0; i < inCount; i++)
        if(in[i].frame == f) { b = in[i].buttons; memcpy(lv, in[i].level, sizeof lv); }
      md_tg2_set_analog(g, lv[0], lv[1], lv[2]);
    }
    md_tg2_set_buttons(g, b);
    long shot = 0;
    for(const char* p = shotList; *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : "") if(atol(p) == f) shot = 1;
    static bool pendingShot;
    if(shot) pendingShot = true;
    if(f % every == 0 || pendingShot) t.asked = true;
    // md_tg2_run_frame takes the step hook for itself: the race frame's start is found by
    // running that frame on the copy first.
    if(t.asked) {
      md_save_state(md, (uint8_t*) t.state);
      md_load_state(t.ref, (const uint8_t*) t.state, (int) sizeof(Md));
      t.ref->padButtons[0] = b;
      t.ref->stepHook = onStep;
      t.ref->stepCtx = &t;
      md_runFrame(t.ref);
      t.ref->stepHook = NULL;
    }
    md_tg2_run_frame(g);
    md_tg2_get_samples(g, sound, 800, 48000);
    t.asked = t.asked && !t.taken;
    if(!t.taken) continue;
    t.taken = false;
    md_load_state(t.ref, (const uint8_t*) t.state, (int) sizeof(Md));
    // The original from here, with no interrupt until the picture is ready; then the vertical
    // interrupt sends it, and the next frame shows it.
    uint32_t ret = md_read32(t.ref, t.ref->cpu.a[7]);
    t.ref->cpu.a[7] += 4;
    uint16_t sr = t.ref->cpu.sr;
    md_port_call(t.ref, 0x67B6, ret);
    t.ref->cpu.sr = (uint16_t) ((t.ref->cpu.sr & 0xFF) | (sr & 0xFF00));
    t.ref->cpu.pc = ret;
    md_runFrame(t.ref);
    md_runFrame(t.ref);
    md_draw_build(t.draw, t.state, (MdDrawView) {.margin = 0, .full = false, .strict = true});
    md_draw_render(t.draw, mine);
    long bad = 0;
    int firstLine = -1, lastLine = -1, firstX = 0;
    for(int y = 8; y < 208; y++)
      for(int x = 0; x < 256; x++)
        if(t.ref->pixels[y * 320 + x] != mine[y * 256 + x]) {
          bad++;
          if(firstLine < 0) { firstLine = y; firstX = x; }
          lastLine = y;
        }
    compared++;
    equal += bad == 0;
    pixels += bad;
    if(bad) {
      static int told;
      if(told++ < 12) printf("frame %ld: %ld pixels differ, lines %d to %d (first x %d)\n", f, bad, firstLine, lastLine, firstX);
      if(out && told <= 4) {
        writePpm(out, f, "original", t.ref->pixels, 256, 224, 320);
        writePpm(out, f, "ours", mine, 256, 224, 256);
      }
    }
    // The same without the original's limits, which the wide picture doesn't have.
    md_draw_build(t.draw, t.state, (MdDrawView) {.margin = 0});
    md_draw_render(t.draw, loose);
    md_draw_build(t.draw, t.state, (MdDrawView) {.margin = margin, .full = true});
    md_draw_render(t.draw, wide);
    int ww = 256 + 2 * margin;
    long off = 0;
    int offLine = -1, offX = 0;
    bool limited = false;
    for(int y = 8; y < 208; y++)
      for(int x = 0; x < 256; x++) {
        if(isDash(y, x)) continue;
        // The game drops an object a few pixels before it has left its screen.
        if((x < 8 || x >= 248) && loose[y * 256 + x] == mine[y * 256 + x]) { edge += wide[y * ww + x + margin] != loose[y * 256 + x]; continue; }
        if(loose[y * 256 + x] != mine[y * 256 + x]) limited = true;
        if(wide[y * ww + x + margin] == loose[y * 256 + x]) continue;
        if(off++ == 0) { offLine = y; offX = x; }
      }
    middles += off == 0;
    overLimit += limited;
    if(off && toldWide++ < 12) printf("frame %ld: the wide picture's middle differs in %ld pixels, from line %d, x %d\n", f, off, offLine, offX);
    if(off && out && toldWide <= 3) {
      writePpm(out, f, "middle-original", loose, 256, 224, 256);
      writePpm(out, f, "middle-wide", wide, ww, 224, ww);
    }
    if(t.state->ram[kRain]) {
      // The drops: what changes when the game's rain flag is cleared.
      t.state->ram[kRain] = 0;
      md_draw_build(t.draw, t.state, (MdDrawView) {.margin = margin, .full = true});
      md_draw_render(t.draw, dry);
      t.state->ram[kRain] = 0xFF;
      for(int y = 0; y < 224; y++)
        for(int x = 0; x < ww; x++) {
          int px = x - margin;
          if(y >= 8 && y < 208 && (x < 130 || x >= ww - 90) && y < 112) continue;   // the dashboard
          if(y >= 112 && y < 208 && px >= 80 && px < 176) continue;                // the car
          int zone = y < 8 ? 1 : y >= 208 ? 2 : px < 0 ? 3 : px >= 256 ? 4 : 0;
          area[zone]++;
          drops[zone] += wide[y * ww + x] != dry[y * ww + x];
        }
    } else {
      // Below the game's last line: no colour that its own road doesn't have just above.
      for(int y = 208; y < 224; y++)
        for(int x = 0; x < ww; x++) {
          bool seen = false;
          for(int k = 207; k >= 130 && !seen; k--)
            for(int j = 0; j < ww && !seen; j++) seen = wide[k * ww + j] == wide[y * ww + x];
          strange += !seen;
        }
    }
    if(pendingShot && out) {
      pendingShot = false;
      writePpm(out, f, "wide", wide, 256 + 2 * margin, 224, 256 + 2 * margin);
      writePpm(out, f, "narrow", t.ref->pixels, 256, 224, 320);
    }
  }
  printf("%ld pictures compared, %ld equal, %ld pixels different, %ld wide middles equal (%ld over the VDP's sprite limits), %ld strange pixels below, %ld at the edges\n",
         compared, equal, pixels, middles, overLimit, strange, edge);
  bool ok = compared > 0 && equal == compared && middles == compared && strange == 0 && edge < compared;
  if(area[0] > 0) {
    double middle = (double) drops[0] / (double) area[0];
    printf("rain, %% of the pixels: middle %.2f", middle * 100);
    static const char* zones[5] = {"", "above", "below", "left", "right"};
    for(int z = 1; z < 5; z++) {
      double here = area[z] ? (double) drops[z] / (double) area[z] : 0;
      printf(", %s %.2f", zones[z], here * 100);
      if(compared >= 20 && area[z] && (here < middle / 2 || here > middle * 2)) ok = false;
    }
    printf("\n");
  }
  return ok ? 0 : 1;
}
