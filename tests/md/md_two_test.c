// The Mega Drive Top Gear 2's race for two at the console's pace (md_tg2_set_two_paced): run by
// the original's code at the console's speed and drawn from its state, with pictures in between.
//
//   md_two_test <rom> [folder]
//
// From power-on into a race for two (md_net_test's buttons, in one process), six times:
// - the original: the game as it is, every routine emulated;
// - verify: each translated routine checked against the original at every call
//   (md_lockstep.h), player 2's view and the halves' join included; none may differ (the
//   pictures in between are built by them);
// - paced: smooth motion with the pace on. The race must be the original's, its whole memory
//   frame by frame. Every picture is drawn, half way and whole, and both views show something;
// - smooth without the pace: the 68000 twice as fast, as before (more than twice the pictures);
// - switched, twice: smooth motion, the pace turned on and off in the middle of the race. Both
//   times alike frame by frame, the cars still on their way, the pictures drawn while on;
// - replayed: the same switches from a recording ("highfps on|off" lines, input_script.h), as
//   the app replays one: the race must be the switched one, frame by frame.
// With a folder, a few of the paced run's pictures are written there (PPM) to look at.
// It needs the Mega Drive Top Gear 2 ROM; when the ROM is not given it skips.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_lockstep.h"
#include "md/md_tg2.h"
#include "input_script.h"

enum { kFrames = 6000, kDrive = 3500, kFrom = 4000 };
#define VAR(off) (0x8408 - (off))   // a race variable in the RAM: off(a3), a3 = $FF8408

static int failed;
static void check(bool ok, const char* what, long value) {
  printf("%s %s (%ld)\n", ok ? "ok  " : "FAIL", what, value);
  if(!ok) failed = 1;
}

static uint16_t buttonsAt(int player, long frame) {
  static const struct { long frame; int players; uint16_t button; } press[] = {
    {1700, 1, MD_START}, {1800, 1, MD_START},  // 1P GAME becomes 2P GAME
    {1840, 1, MD_DOWN}, {1870, 1, MD_DOWN}, {1900, 1, MD_DOWN}, {1930, 1, MD_DOWN}, {1960, 1, MD_START},
    {2150, 3, MD_START}, {2350, 3, MD_START}, {2550, 3, MD_START}, {2750, 3, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if((press[i].players & player) && frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame < kDrive) return b;
  b |= MD_B;
  long t = (frame + 77 * player) % 400;
  if(t < 60) b |= MD_LEFT;
  else if(t >= 200 && t < 270) b |= MD_RIGHT;
  return b;
}

typedef enum { ORIGINAL, VERIFY, PACED, FAST, SWITCHED, REPLAYED } Kind;
static TgInputScript script;   // REPLAYED's

typedef struct Run {
  long pictures, distance[2], drawn, shouldDraw, empty, mismatches;
  bool two;
  uint32_t hash[kFrames];
} Run;

static uint16_t word(const Md* md, int adr) { return (uint16_t) (md->ram[adr] << 8 | md->ram[adr + 1]); }

static uint32_t hashOf(const Md* md) {
  uint32_t h = 2166136261u;
  for(int i = 0; i < 0x10000; i++) h = (h ^ md->ram[i]) * 16777619u;
  return h;
}

static void shot(const char* folder, long frame, const char* part, const uint32_t* p, int width) {
  char path[1024];
  snprintf(path, sizeof path, "%s/two_%06ld_%s.ppm", folder, frame, part);
  FILE* f = fopen(path, "wb");
  if(f == NULL) return;
  fprintf(f, "P6\n%d 224\n255\n", width);
  for(int i = 0; i < width * 224; i++) {
    uint8_t c[3] = {(uint8_t) (p[i] >> 16), (uint8_t) (p[i] >> 8), (uint8_t) p[i]};
    fwrite(c, 1, 3, f);
  }
  fclose(f);
}

// Whether the picture shows something in each half (its lines 20..90 and 130..200).
static bool bothViews(const uint32_t* p, int width) {
  int lit[2] = {0, 0};
  for(int y = 0; y < 224; y++) {
    int half = y >= 20 && y < 90 ? 0 : y >= 130 && y < 200 ? 1 : -1;
    if(half < 0) continue;
    for(int x = 0; x < width; x++) lit[half] += (p[y * width + x] & 0xFFFFFF) != 0;
  }
  return lit[0] > width * 20 && lit[1] > width * 20;
}

// Switched: the pace on from 4300, off from 4700, on from 5100, off from 5500.
static bool pacedAt(Kind kind, long f) {
  if(kind == PACED) return true;
  if(kind != SWITCHED) return false;
  return (f >= 4300 && f < 4700) || (f >= 5100 && f < 5500);
}

static bool run(const uint8_t* rom, size_t size, Kind kind, const char* folder, Run* r) {
  MdTg2* g = md_tg2_create(rom, size);
  if(g == NULL) return false;
  MdLockstep* ls = kind == VERIFY ? md_lockstep_create(MD_PORT_VERIFY) : NULL;
  md_tg2_set_port(g, ls);
  md_tg2_set_smooth(g, kind >= PACED);
  if(kind == PACED || kind >= SWITCHED) md_tg2_set_wide(g, 43);
  const Md* md = md_tg2_md(g);
  memset(r, 0, sizeof *r);
  static int16_t sound[800 * 2];
  for(long f = 0; f < kFrames; f++) {
    bool paced = pacedAt(kind, f);
    if(kind == REPLAYED) {
      tg_input_script_advance(&script, (uint32_t) f);
      md_tg2_set_smooth(g, script.smooth);
      paced = script.smooth && script.highFps;
    }
    md_tg2_set_two_paced(g, paced);
    md_tg2_set_player_buttons(g, 1, buttonsAt(1, f));
    md_tg2_set_player_buttons(g, 2, buttonsAt(2, f));
    md_tg2_run_frame(g);
    md_tg2_get_samples(g, sound, 800, 48000);
    r->hash[f] = hashOf(md);
    if(f < kFrom) continue;
    r->two |= word(md, VAR(0x6B6A)) != 0;
    r->pictures += md->ram[VAR(0x5FE2)] != 0;   // a picture sent by this frame's interrupt
    // (Just after the pace comes on, the first states are still to be kept.)
    if(paced && pacedAt(kind, f - 10)) {
      static const double parts[2] = {0.5, 1};
      for(int k = 0; k < 2; k++) {
        r->shouldDraw++;
        if(!md_tg2_between(g, parts[k])) continue;
        int width;
        const uint32_t* p = md_tg2_wide_pixels(g, &width);
        if(p == NULL) continue;
        r->drawn++;
        if(!bothViews(p, width)) r->empty++;
        if(folder && f % 300 < 2) shot(folder, f, k ? "whole" : "half", p, width);
      }
    }
  }
  r->distance[0] = (long) (word(md, VAR(0x6B3E)) << 16 | word(md, VAR(0x6B3C)));
  r->distance[1] = (long) (word(md, VAR(0x66E6)) << 16 | word(md, VAR(0x66E4)));
  if(ls) {
    r->mismatches = md_lockstep_report(ls, stdout);
    md_lockstep_destroy(ls);
  }
  md_tg2_free(g);
  return true;
}

static long firstApart(const Run* a, const Run* b) {
  for(long i = 0; i < kFrames; i++) if(a->hash[i] != b->hash[i]) return i;
  return -1;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);
  const char* folder = argc > 2 ? argv[2] : NULL;
  static Run original, verify, paced, fast, switched, again, replayed;
  // The recording: smooth motion from the start, the high frame rate switched as SWITCHED's pace.
  const char* recording = "md_two_recording.txt";
  FILE* rf = fopen(recording, "w");
  if(rf == NULL) { perror(recording); return 1; }
  fprintf(rf, "0 smooth on\n4300 highfps on\n4700 highfps off\n5100 highfps on\n5500 highfps off\n");
  fclose(rf);
  char error[256];
  if(!tg_input_script_load(recording, &script, error, sizeof error)) { fprintf(stderr, "%s\n", error); return 1; }
  remove(recording);
  if(!run(rom, size, ORIGINAL, NULL, &original) || !run(rom, size, VERIFY, NULL, &verify) ||
     !run(rom, size, PACED, folder, &paced) || !run(rom, size, FAST, NULL, &fast) ||
     !run(rom, size, SWITCHED, NULL, &switched) || !run(rom, size, SWITCHED, NULL, &again) ||
     !run(rom, size, REPLAYED, NULL, &replayed)) {
    fprintf(stderr, "cannot run the game\n");
    return 1;
  }
  printf("original: %ld pictures, cars at %lx and %lx\n", original.pictures, original.distance[0], original.distance[1]);
  printf("paced:    %ld pictures, cars at %lx and %lx, %ld drawn, %ld without both views\n", paced.pictures,
    paced.distance[0], paced.distance[1], paced.drawn, paced.empty);
  printf("fast:     %ld pictures, cars at %lx and %lx\n", fast.pictures, fast.distance[0], fast.distance[1]);
  printf("switched: %ld pictures, cars at %lx and %lx, %ld of %ld drawn, %ld without both views\n", switched.pictures,
    switched.distance[0], switched.distance[1], switched.drawn, switched.shouldDraw, switched.empty);
  check(original.two && original.distance[0] > 0x900000 && original.distance[1] > 0x900000,
    "the original: a race for two, both cars on their way", original.distance[1] >> 16);
  check(verify.mismatches == 0, "verify: every translated routine as the original", verify.mismatches);
  check(verify.pictures == original.pictures && verify.distance[0] == original.distance[0] &&
    verify.distance[1] == original.distance[1], "verify: the race goes on as the original's", verify.pictures);
  check(firstApart(&paced, &original) < 0, "paced: the race is the original's, frame by frame (first apart)",
    firstApart(&paced, &original));
  check(paced.drawn == paced.shouldDraw && paced.drawn > 2000, "paced: every picture drawn, half way and whole", paced.drawn);
  check(paced.empty == 0, "paced: both views in every picture", paced.empty);
  check(fast.pictures > 2 * original.pictures, "smooth without the pace: the 68000 twice as fast, as before", fast.pictures);
  check(firstApart(&switched, &again) < 0, "switched: the same race both times (first apart)", firstApart(&switched, &again));
  check(switched.distance[0] > 0xA00000 && switched.distance[1] > 0xA00000, "switched: both cars still on their way",
    switched.distance[1] >> 16);
  check(switched.drawn == switched.shouldDraw && switched.drawn > 0 && switched.empty == 0,
    "switched: every picture drawn while on, with both views", switched.drawn);
  check(firstApart(&replayed, &switched) < 0, "replayed: the recording's race is the switched one (first apart)",
    firstApart(&replayed, &switched));
  tg_input_script_free(&script);
  return failed;
}
