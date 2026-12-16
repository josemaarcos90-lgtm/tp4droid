// The race's pictures between two states of the game (md_draw_between, src/md/md_draw.h), the
// game in native mode.
//
//   md_between_test <rom> [<start.state> ...]
//
// With three states in a row, the picture halfway from the first to the third must be the
// second's: that shows anything that moves and isn't put in between. The two aren't equal to
// the pixel (places are rounded, and what has no middle is the first's), so what is checked
// is how much closer it is to the second than the first's own picture. Also: the road's lines
// halfway between two states in a row stay between the two's, and the game isn't written.
// With no state: the first race from power-on. The rain and the lightning are left out.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_draw.h"
#include "md/md_lockstep.h"
#include "md/md_tg2.h"

enum { kMargin = 43, kWidth = 256 + 2 * kMargin, kPixels = kWidth * 224 };
#define VAR(off) (0x8408 - (off))   // a race variable in the RAM: off(a3), a3 = $FF8408

static int failed;
static void check(bool ok, const char* what, double value) {
  printf("%s %s (%.2f)\n", ok ? "ok  " : "FAIL", what, value);
  if(!ok) failed = 1;
}

static uint16_t buttonsAt(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  if(frame >= 3700 && frame < 3790) b |= MD_RIGHT;
  if(frame >= 3950 && frame < 4060) b |= MD_LEFT;
  return b;
}

static const MdDrawView kView = {.margin = kMargin, .full = true};
static MdDraw* draw;
static Md last[3];
static uint32_t first[kPixels], second[kPixels], halfway[kPixels];
static long pictures, lines, outside;
static double apart, off;

static bool inRace(const Md* md) {
  // $65EE's loop is where the game waits during a race.
  return md->cpu.pc >= 0x65EE && md->cpu.pc < 0x6656 && md->ram[VAR(0x6B6A)] == 0 && md->ram[VAR(0x6B6A) + 1] == 0;
}

static void still(const Md* md, uint32_t* out) {
  md_draw_forget(draw);
  md_draw_keep(draw, md);
  md_draw_between(draw, 1, kView);
  if(out) md_draw_render(draw, out);
}

static long different(const uint32_t* a, const uint32_t* b) {
  long n = 0;
  for(int i = 0; i < kPixels; i++) n += a[i] != b[i];
  return n;
}

static void roadOf(int (*road)[2]) {
  for(int y = 0; y < 224; y++)
    if(!md_draw_line(draw, y, &road[y][0], &road[y][1])) road[y][0] = -0x8000;
}

// Takes the state after a frame; with three in a row, compares.
static void add(const Md* md, int* have) {
  if(!inRace(md)) { *have = 0; return; }
  last[0] = last[1];
  last[1] = last[2];
  last[2] = *md;
  last[2].ram[VAR(0x5FF0)] = 0;         // the rain
  last[2].ram[VAR(0x5FF4)] = 0;         // the lightning
  if(++*have < 3) return;
  // Colours that flash have no middle either.
  memcpy(last[0].vdp.cram, last[1].vdp.cram, sizeof last[0].vdp.cram);
  memcpy(last[2].vdp.cram, last[1].vdp.cram, sizeof last[2].vdp.cram);
  still(&last[1], second);
  still(&last[0], first);
  static int a[224][2], b[224][2], m[224][2];
  roadOf(a);
  md_draw_keep(draw, &last[2]);
  md_draw_between(draw, 0.5, kView);
  md_draw_render(draw, halfway);
  roadOf(m);
  md_draw_between(draw, 1, kView);
  roadOf(b);
  pictures++;
  off += different(halfway, second);
  apart += different(first, second);
  for(int y = 0; y < 224; y++) {
    if(a[y][0] == -0x8000 || b[y][0] == -0x8000 || m[y][0] == -0x8000) continue;
    int lo = a[y][0] < b[y][0] ? a[y][0] : b[y][0], hi = a[y][0] < b[y][0] ? b[y][0] : a[y][0];
    lines++;
    outside += m[y][0] < lo - 1 || m[y][0] > hi + 1;
  }
}

static bool play(const uint8_t* rom, size_t size, MdLockstep* ls, const char* state) {
  MdTg2* g = md_tg2_create(rom, size);
  if(g == NULL) return false;
  md_tg2_set_port(g, ls);
  long from = 0, frames = 4400;
  if(state) {
    static uint8_t data[4 << 20];
    FILE* f = fopen(state, "rb");
    size_t n = f ? fread(data, 1, sizeof data, f) : 0;
    if(f) fclose(f);
    if(!md_tg2_load_state(g, data, (int) n)) { fprintf(stderr, "can't load %s\n", state); return false; }
    from = 4080;
    frames = 4120;
  }
  static int16_t sound[800 * 2];
  int have = 0;
  for(long f = from; f < frames; f++) {
    md_tg2_set_buttons(g, buttonsAt(f));
    md_tg2_run_frame(g);
    md_tg2_get_samples(g, sound, 800, 48000);
    // The frame a state was taken in may have begun in the original's code.
    if(f < from + 6 || (!state && f < 3300)) continue;
    add(md_tg2_md(g), &have);
  }
  if(!state) {
    Md* before = malloc(sizeof *before);
    if(before == NULL) return false;
    md_save_state(md_tg2_md(g), (uint8_t*) before);
    md_draw_forget(draw);
    check(!md_draw_between(draw, 0.5, kView), "no picture before a state is kept", 0);
    still(md_tg2_md(g), first);
    md_draw_between(draw, 0.5, kView);
    md_draw_render(draw, halfway);
    check(different(first, halfway) == 0, "one state: its picture at any part", 0);
    Md* after = malloc(sizeof *after);
    if(after == NULL) return false;
    md_save_state(md_tg2_md(g), (uint8_t*) after);
    check(memcmp(before->ram, after->ram, sizeof before->ram) == 0
      && memcmp(&before->vdp, &after->vdp, sizeof before->vdp) == 0
      && memcmp(&before->cpu, &after->cpu, sizeof before->cpu) == 0, "the game isn't written", 0);
    free(before);
    free(after);
  }
  md_tg2_free(g);
  return true;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);
  MdLockstep* ls = md_lockstep_create(MD_PORT_NATIVE);
  draw = md_draw_create(rom, size);
  if(ls == NULL || draw == NULL) return 1;
  if(argc == 2 && !play(rom, size, ls, NULL)) return 1;
  for(int i = 2; i < argc; i++)
    if(!play(rom, size, ls, argv[i])) return 1;
  md_lockstep_destroy(ls);
  md_draw_free(draw);
  if(pictures == 0) { printf("FAIL no race\n"); return 1; }
  printf("%ld pictures: halfway is %.0f pixels from the true one, the state before %.0f\n", pictures,
    off / pictures, apart / pictures);
  check(off < apart / 4, "halfway is the state in the middle", off / apart);
  check(outside * 1000 <= lines, "the road halfway is between the two states'", 1000.0 * outside / lines);
  return failed;
}
