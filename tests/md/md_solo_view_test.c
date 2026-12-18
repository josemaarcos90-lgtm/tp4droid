// A race for two with one player's view (a network race): it must be drawn as that player's
// race alone, not as the half of the screen for two made bigger. A race for one on the same
// track gives, place by place, where the horizon is and which row of the road's texture (its
// distance) a line of the screen shows; the view of each player of a race for two, at 120 fps
// and without, must show the same where its car is at the same place.
#include <stdio.h>
#include <stdlib.h>
#include "md/md.h"
#include "md/md_tg2.h"

enum { kDrive = 3500, kFrom = 4000, kTo = 7000, kSoloTo = 9000, kPlaces = 256 * 32 };
static const int kLines[] = {120, 150, 190};
enum { kLineCount = sizeof kLines / sizeof kLines[0] };
static uint8_t rom[0x200000];

static uint32_t twoButtons(int player, long frame) {
  static const struct { long frame; int players; uint16_t button; } press[] = {
    {1700, 1, MD_START}, {1800, 1, MD_START},
    {1840, 1, MD_DOWN}, {1870, 1, MD_DOWN}, {1900, 1, MD_DOWN}, {1930, 1, MD_DOWN}, {1960, 1, MD_START},
    {2150, 3, MD_START}, {2350, 3, MD_START}, {2550, 3, MD_START}, {2750, 3, MD_START},
  };
  uint32_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if((press[i].players & player) && frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= kDrive) b |= MD_B;
  return b;
}

static uint16_t oneButtons(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  return b;
}

// A car's place on the track: its segment and how far into it, in 32nds of a segment.
static int placeOf(const MdTg2* g, int player) {
  const uint8_t* r = md_tg2_md(g)->ram;
  uint32_t a = (uint32_t) (0x8408 - (player == 2 ? 0x666A : 0x6AC2)) & 0xFFFF;
  uint32_t v = (uint32_t) r[a] << 24 | (uint32_t) r[a + 1] << 16 | (uint32_t) r[a + 2] << 8 | r[a + 3];
  return (int) (((v >> 16) & 255) * 32 + ((v & 0xFFFF) >> 11));
}

typedef struct Seen { int horizon, row[kLineCount]; } Seen;

static bool seen(const MdTg2* g, Seen* s) {
  int side, row;
  s->horizon = -1;
  for(int y = 0; y < 224 && s->horizon < 0; y++)
    if(md_tg2_draw_line(g, y, &side, &row)) s->horizon = y;
  if(s->horizon < 0) return false;
  for(int i = 0; i < kLineCount; i++) {
    if(!md_tg2_draw_line(g, kLines[i], &side, &row)) return false;
    s->row[i] = row;
  }
  return true;
}

static Seen solo[kPlaces];
static bool soloKnown[kPlaces];

static MdTg2* start(size_t n) {
  MdTg2* g = md_tg2_create(rom, n);
  md_tg2_set_smooth(g, true);
  md_tg2_set_wide(g, 64);
  md_tg2_set_full_height(g, true);
  return g;
}

// A race for two: of its pictures where the car is at a place the race for one has been at,
// how many show the horizon or a line's row elsewhere (3 lines, 4 rows of the texture; the
// places are a 32nd of a segment, up to two apart).
static int compare(size_t n, int player, bool paced, int* checked) {
  MdTg2* g = start(n);
  md_tg2_set_two_paced(g, paced);
  md_tg2_set_solo(g, player, true);
  int bad = 0;
  *checked = 0;
  for(long fr = 0; fr < kTo; fr++) {
    for(int p = 1; p <= 2; p++) md_tg2_set_player_buttons(g, p, (uint16_t) twoButtons(p, fr));
    // The picture from the state of the frame before (the logic of a frame may end in the next).
    int place = placeOf(g, player);
    md_tg2_run_frame(g);
    if(fr < kFrom) continue;
    if(paced) md_tg2_between(g, 1.0);
    Seen s;
    int at = -1;
    for(int d = 0; d <= 2 && at < 0; d++)
      if(soloKnown[(place + d) % kPlaces]) at = (place + d) % kPlaces;
      else if(soloKnown[(place - d + kPlaces) % kPlaces]) at = (place - d + kPlaces) % kPlaces;
    if(at < 0 || !seen(g, &s)) continue;
    const Seen* o = &solo[at];
    bool off = abs(s.horizon - o->horizon) > 3;
    // (The texture is drawn twice, in two colour phases 144 rows apart.)
    for(int i = 0; i < kLineCount; i++) off |= abs(s.row[i] % 144 - o->row[i] % 144) > 4;
    if(off && bad < 8)
      printf("player %d%s, frame %ld: horizon %d, rows %d %d %d; one player's %d, rows %d %d %d\n",
             player, paced ? " (120 fps)" : "", fr, s.horizon, s.row[0], s.row[1], s.row[2],
             o->horizon, o->row[0], o->row[1], o->row[2]);
    bad += off;
    (*checked)++;
  }
  md_tg2_free(g);
  return bad;
}

int main(int argc, char** argv) {
  FILE* f = argc > 1 ? fopen(argv[1], "rb") : NULL;
  if(f == NULL) { printf("skipped: no ROM\n"); return 0; }
  size_t n = fread(rom, 1, sizeof rom, f);
  fclose(f);
  // The race for one: what each place shows (the last time the car is there, on its first lap).
  MdTg2* g = start(n);
  int known = 0;
  for(long fr = 0; fr < kSoloTo; fr++) {
    md_tg2_set_player_buttons(g, 1, oneButtons(fr));
    md_tg2_run_frame(g);
    Seen s;
    if(fr < kFrom || !md_tg2_between(g, 1.0) || !seen(g, &s)) continue;
    int place = placeOf(g, 1);
    known += !soloKnown[place];
    solo[place] = s;
    soloKnown[place] = true;
  }
  md_tg2_free(g);
  if(known < 100) { printf("FAIL: the race for one is at %d places\n", known); return 1; }
  int fails = 0;
  for(int paced = 0; paced <= 1; paced++)
    for(int player = 1; player <= 2; player++) {
      int checked, bad = compare(n, player, paced, &checked);
      printf("player %d%s: %d of %d pictures off\n", player, paced ? " (120 fps)" : "", bad, checked);
      if(checked < 100 || bad * 20 > checked) fails++;
    }
  if(fails) { printf("FAIL\n"); return 1; }
  printf("ok\n");
  return 0;
}
