// The race's picture from the game's state (see md_draw.h).
//
// The race screen, as the game lays it out (one player, 200 lines from line 8):
// - Plane B, 512 pixels across, is the world. Above the horizon each line shows a row of the
//   sky or of the near scenery. From the horizon down each line shows one row of the road's
//   texture, moved sideways: the texture is the road as a trapezoid, 144 rows from far (0) to
//   near (143), drawn in two colour phases (rows 0 and 144) and, at half the height, twice
//   more for the start line and tunnels (288 and 360).
// - Plane A holds one thing a line: the dashboard (lines 14 to 101), the car (118 to 205),
//   rain, or a strip of a structure over the road.
// - The sprites: the world's, the dashboard's when plane A is taken, the messages.
//
// What is ours and not the game's: the road's lines keep their true sideways place however far
// it is (the game stops at +-$160, past its screen's edge), the lines below 207 are projected
// from the same tables (the game's routines have nothing for them), and every line is told
// what plane A holds by the game's own flags.

#include "md_draw.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "md_port.h"
#include "port/port.h"

enum {
  kA3 = 0xFF8408,
  kFirst = 8,           // the screen line of the game's first line
  kGameLines = 200,
  kLines = 224,
  kPhase = 144,         // rows of the road's texture in each colour phase
  kMaxWidth = 448,
};
#define V(off) ((0x8408 + (off)) & 0xFFFF)   // a race variable in the RAM, by its a3 offset

// Plane A's use of a line.
enum { A_NONE, A_DASH, A_CAR, A_RAIN, A_STRIP };

typedef struct DrawLine {
  int16_t hsB, hsA;     // where the planes' column 0 is on the original screen
  int16_t rowB, rowA;   // the planes' rows
  bool road;            // the road's texture: it isn't repeated past its sides
  const int16_t* near;  // a row of our own for plane B (nearer than the texture goes), or NULL
  uint8_t useA;
} DrawLine;

// A state of the game, as md_draw_keep takes it.
typedef struct Kept {
  uint8_t ram[0x10000];
  MdVdp vdp;
  uint32_t d[8], a[8];
  double fall;          // the rain's rows fallen
} Kept;

struct MdDraw {
  Md* md;               // the copy the routines run on
  Kept kept[2];
  int states, last;     // how many are kept, and which is the newest
  MdDrawView view;
  DrawLine line[kLines];
  int16_t near[32][512];
  int nears;
  // The sprites: the list's first entry used, and where each kind begins.
  uint32_t list;
  int first, dash, world;
  uint32_t colours[64];
  // Rows of plane B with one tile across half of it and nothing across the other half (the
  // horizon): the original screen never shows the hole.
  uint64_t fillRows;
  uint16_t fillFrom[64], fillTo[64];
};

MdDraw* md_draw_create(const uint8_t* rom, size_t size) {
  MdDraw* d = calloc(1, sizeof *d);
  if(d == NULL) return NULL;
  d->md = md_create(rom, size);
  if(d->md == NULL) { free(d); return NULL; }
  return d;
}

void md_draw_free(MdDraw* d) {
  if(d == NULL) return;
  md_free(d->md);
  free(d);
}

static uint16_t ram16(const Md* md, uint32_t a) {
  return (uint16_t) (md->ram[a & 0xFFFF] << 8 | md->ram[(a + 1) & 0xFFFF]);
}
static uint32_t ram32(const Md* md, uint32_t a) {
  return (uint32_t) ram16(md, a) << 16 | ram16(md, a + 2);
}
static uint16_t any16(const Md* md, uint32_t a) {   // the RAM or the ROM
  a &= 0xFFFFFF;
  if(a >= 0xE00000) return ram16(md, a);
  return a + 1 < md->romSize ? (uint16_t) (md->rom[a] << 8 | md->rom[a + 1]) : 0;
}
static uint8_t any8(const Md* md, uint32_t a) {
  uint16_t w = any16(md, a & ~1u);
  return (uint8_t) (a & 1 ? w : w >> 8);
}

// ---------------------------------------------------------------------------------------
// The road's lines.

// The texture's row (from 0, the farthest) for a depth, from the table at *-$61DE. The game's
// table ends where its last line does; nearer, it goes on along the same straight line.
typedef struct RowTable { uint32_t at; int n; double slope; } RowTable;

static RowTable rowTable(const Md* md) {
  RowTable t = {ram32(md, V(-0x61DE)), 256, 0};
  while(t.n > 18 && any16(md, t.at + 2u * (uint32_t) (t.n - 1)) == 0) t.n--;
  int last = (int16_t) any16(md, t.at + 2u * (uint32_t) (t.n - 1));
  t.slope = (last - (int16_t) any16(md, t.at + 2u * (uint32_t) (t.n - 17))) / 16.0;
  return t;
}

static int textureRow(const Md* md, const RowTable* t, int depth) {
  int i = depth >> 4;
  if(i < 0) i = 0;
  if(i < t->n) return (int16_t) any16(md, t->at + 2u * (uint32_t) i);
  int last = (int16_t) any16(md, t->at + 2u * (uint32_t) (t->n - 1));
  return (int) (last + (i - (t->n - 1)) * t->slope + 0.5);
}

// Which colour phase a line of the road is in, as $79D6 picks it (stripes.c) but for the
// distances of the lines below the game's last one, negative: the phase's first row, and
// whether it is one of the half-height ones.
typedef struct Phase { int base; bool half; } Phase;

static const Phase kPhases[5] = {{0, false}, {144, false}, {360, true}, {288, true}, {360, true}};
enum { PLAIN, OTHER, HALF_360, HALF_288, HALF_360_B };

static Phase phaseAt(const Md* md, int dist) {
  static const uint8_t plain[16] = {OTHER, PLAIN, OTHER, HALF_360, HALF_360_B, HALF_288, HALF_360_B,
                                    HALF_288, HALF_360_B, HALF_288, OTHER, PLAIN, OTHER, PLAIN, OTHER, PLAIN};
  static const uint8_t lit[8] = {OTHER, PLAIN, OTHER, PLAIN, HALF_360_B, HALF_288, HALF_360_B, HALF_288};
  uint8_t flags = any8(md, ram32(md, V(-0x5FEC)) + 3);
  int far = flags & 8 ? 0x1100 : flags & 0x10 ? 0xA00 : 0;
  uint32_t car = ram32(md, V(-0x6AC2));
  // The car's place in its segment in sixteenths of a line of the road, $1000 a segment.
  int at = (int) (car & 0xFFFF) >> 4;
  int v = (at & 0x3FF) + dist;             // $400 for each of the segment's four stripes
  if(v > 0x7FFF) v = 0x7FFF;
  v += at & 0xC00;
  int segment = (int) (car >> 16);
  if(v < 0) { v += 0x1000; segment--; }    // behind the car: the segment before
  if(segment < 0) segment += (int16_t) ram16(md, V(-0x6D54));
  int which = md->ram[V(-0x54BE + segment)];
  uint8_t b = md->ram[(0x8EBC + which * 4 + (v >> 10)) & 0xFFFF];
  int kind;
  if(far == 0) {
    kind = plain[b & 15];
  } else {
    kind = lit[b & 7];
    if(dist >= far) kind = kind == PLAIN ? HALF_288 : kind == OTHER ? HALF_360_B : kind;
  }
  return kPhases[kind];
}

static int planeB(const MdDraw* d, int x, int y) {
  int c = md_planePixelAt(&d->md->vdp, 1, x, y);
  return c < 0 ? -1 : c;
}

static int runs(const MdDraw* d, int row, int16_t* colour, int16_t* start) {
  int n = 0, prev = -2;
  for(int x = 0; x < 512; x++) {
    int c = planeB(d, x, row);
    if(c == prev) continue;
    if(n == 64) return -1;
    colour[n] = (int16_t) c;
    start[n++] = (int16_t) x;
    prev = c;
  }
  return n;
}

// A row of the road nearer than the texture's last. Every boundary in the texture (the road's
// edges, its lines, the grass) moves along a straight line from row to row, so each goes on
// along its own. A phase that isn't like that (a tunnel's) gives its last row.
static const int16_t* nearRow(MdDraw* d, Phase p, int row) {
  if(d->nears == 32) return d->near[31];
  int16_t* out = d->near[d->nears++];
  int last = p.base + (p.half ? 71 : 143), back = p.half ? 20 : 40;
  double by = (row - 143) / 40.0;
  int16_t ca[64], sa[64], cb[64], sb[64];
  int na = runs(d, last - back, ca, sa), nb = runs(d, last, cb, sb);
  bool same = na > 0 && na == nb;
  for(int i = 0; same && i < na; i++) same = ca[i] == cb[i];
  if(!same) {
    for(int x = 0; x < 512; x++) out[x] = (int16_t) planeB(d, x, last);
    return out;
  }
  int x = 0;
  for(int i = 0; i < nb; i++) {
    double to = i + 1 < nb ? sb[i + 1] + (sb[i + 1] - sa[i + 1]) * by : 512;
    for(; x < 512 && x < to; x++) out[x] = cb[i];
  }
  return out;
}

static void roadLine(MdDraw* d, DrawLine* l, int side, int row, Phase p) {
  l->road = true;
  l->hsB = (int16_t) (side + 0x80);
  l->near = NULL;
  if(row > 143) l->near = nearRow(d, p, row);
  int half = ((row - 1) >> 1) + 1;       // of 72 rows: the last, 143, would be one too many
  l->rowB = (int16_t) (p.base + (p.half ? (half > 71 ? 71 : half) : row));
}

static void roadLines(MdDraw* d, int horizon) {
  const Md* md = d->md;
  RowTable t = rowTable(md);
  int side = 0, depth = 0;
  for(int i = horizon < 0 ? 0 : horizon; i < kGameLines; i++) {
    uint32_t at = V(-0x7DB4) + 6u * (uint32_t) i;
    side = (int16_t) ram16(md, at);
    if(side <= -0x1E0) side += 0x80;       // how $8708 keeps a place past the left edge
    depth = (int16_t) ram16(md, at + 2);
    DrawLine* l = &d->line[kFirst + i];
    l->road = true;
    if(d->view.strict || (side < 0x160 && side > -0x160)) continue;   // as the game has it
    // Too far to a side for the game's screen: it gave the line the phase's first row.
    Phase p = {l->rowB, l->rowB >= 2 * kPhase};
    roadLine(d, l, side, textureRow(md, &t, depth), p);
  }
  if(!d->view.full || horizon >= kGameLines - 16) return;
  // Nearer than the game's last line the ground is flat: the depth (the road's width) grows
  // evenly down the screen, and the sides with it.
  uint32_t before = V(-0x7DB4) + 6u * (kGameLines - 17);
  double step = (depth - (int16_t) ram16(md, before + 2)) / 16.0;
  // The distance, in lines of the road ($100 each), from the widths of its first two.
  uint32_t widths = ram32(md, V(-0x61EA));
  double w0 = (int16_t) any16(md, widths), w1 = (int16_t) any16(md, widths + 2);
  double k = w0 > w1 ? w1 / (w0 - w1) : 0;
  for(int n = 1; kFirst + kGameLines - 1 + n < kLines; n++) {
    double at = depth + step * n;
    int s = depth > 0 ? (int) (side * at / depth + (side < 0 ? -0.5 : 0.5)) : side;
    int dist = (int) (k * (w0 / at - 1) * 256) - 1;
    if(dist < -0xFFF) dist = -0xFFF;
    roadLine(d, &d->line[kFirst + kGameLines - 1 + n], s, textureRow(md, &t, (int) at), phaseAt(md, dist));
  }
}

// ---------------------------------------------------------------------------------------

static bool emptyTile(const MdVdp* v, int tile) {
  uint32_t o = (uint32_t) (tile & 0x7FF) * 32;
  for(uint32_t i = 0; i < 32; i++) if(v->vram[(o + i) & 0xFFFF]) return false;
  return true;
}

static uint16_t cell(const MdVdp* v, uint32_t base, int col, int row) {
  uint32_t o = base + 2u * (uint32_t) (row * 64 + col);
  return (uint16_t) (v->vram[o & 0xFFFF] << 8 | v->vram[(o + 1) & 0xFFFF]);
}

static uint32_t baseOf(const MdVdp* v, int plane) {
  return plane ? (uint32_t) (v->reg[4] & 0x07) << 13 : (uint32_t) (v->reg[2] & 0x38) << 10;
}

static void findFills(MdDraw* d) {
  const MdVdp* v = &d->md->vdp;
  uint32_t base = baseOf(v, 1);
  d->fillRows = 0;
  for(int r = 0; r < 64; r++) {
    uint16_t h[2] = {cell(v, base, 0, r), cell(v, base, 32, r)};
    bool even = true;
    for(int c = 0; c < 64 && even; c++) even = cell(v, base, c, r) == h[c >> 5];
    if(!even) continue;
    bool e0 = emptyTile(v, h[0]), e1 = emptyTile(v, h[1]);
    if(e0 == e1) continue;
    d->fillFrom[r] = h[e0 ? 0 : 1];
    d->fillTo[r] = h[e0 ? 1 : 0];
    d->fillRows |= UINT64_C(1) << r;
  }
}

static void take(MdDraw* d, const uint8_t* ram, const MdVdp* vdp, const uint32_t* dn, const uint32_t* an) {
  Md* md = d->md;
  memcpy(md->ram, ram, sizeof md->ram);
  md->vdp = *vdp;
  md->vdp.latchFull = false;
  md->dmaBusy = md->dmaFillPending = false;
  memcpy(md->cpu.d, dn, sizeof md->cpu.d);
  memcpy(md->cpu.a, an, sizeof md->cpu.a);
  md->cpu.a[3] = kA3;
  md->cpu.sr = 0x2700;
}

// The picture of the state taken. fall: the rows the rain has fallen; smooth: places finer
// than the game's (md_port_view).
static void build(MdDraw* d, MdDrawView view, int fall, bool smooth) {
  Md* md = d->md;
  if(view.margin < 0) view.margin = 0;
  if(view.margin > (kMaxWidth - 256) / 2) view.margin = (kMaxWidth - 256) / 2;
  d->view = view;
  md_port_view = (MdPortView) {.margin = view.margin, .bottom = view.full ? kLines - kFirst - kGameLines : 0,
                               .smooth = smooth};
  md_port_raceFrame(md);
  MdPortView made = md_port_view;
  md_port_view = (MdPortView) {0};
  d->list = ram32(md, V(-0x60F2)) & 0xFFFF;
  d->first = made.roomAll;
  d->dash = made.roomDash;
  d->world = made.roomWorld;

  // What each line shows, before the upload swaps the tables.
  uint32_t rows = (ram32(md, V(-0x60EE)) + 0x38) & 0xFFFF;
  int horizon = (int16_t) ram16(md, V(-0x6AA2));
  bool dash = ram16(md, V(-0x686C)) == 0, car = ram16(md, V(-0x60BE)) != 0;
  bool rain = md->ram[V(-0x5FF0)] != 0;
  memset(d->line, 0, sizeof d->line);
  d->nears = 0;
  for(int i = 0; i < kGameLines; i++) {
    DrawLine* l = &d->line[kFirst + i];
    int y = kFirst + i;
    l->hsA = (int16_t) ram16(md, V(-0x4B9E) + 4u * (uint32_t) i);
    l->hsB = (int16_t) ram16(md, V(-0x4B9C) + 4u * (uint32_t) i);
    l->rowA = (int16_t) ((y + ram16(md, rows + 8u * (uint32_t) i)) & 511);
    l->rowB = (int16_t) ((y + ram16(md, rows + 8u * (uint32_t) i + 2)) & 511);
    l->useA = dash && i >= 6 && i < 94 ? A_DASH : car && i >= 110 && i < 198 ? A_CAR
            : rain ? A_RAIN : A_STRIP;
  }
  if(view.full) {
    // Above the game's first line: the same line of sky, or the next rows up while the near
    // scenery reaches the top.
    for(int y = kFirst - 1; y >= 0; y--) {
      d->line[y] = d->line[y + 1];
      bool scenery = d->line[y + 2].rowB == d->line[y + 1].rowB + 1 && d->line[y + 1].rowB > 0x1C0;
      if(scenery) d->line[y].rowB--;
    }
  }
  if(rain) {
    // $87EA's streaks (weather.c) for every line: 256 rows of drops falling (31 rows a picture),
    // blown sideways by the wind.
    int32_t wind = (int32_t) (int16_t) ram16(md, V(-0x5FF6)) * 4;
    for(int y = view.full ? 0 : kFirst; y < (view.full ? kLines : kFirst + kGameLines); y++) {
      DrawLine* l = &d->line[y];
      if(l->useA == A_DASH || l->useA == A_CAR) continue;
      l->useA = A_RAIN;
      l->rowA = (int16_t) (0x81 + ((y - kFirst - fall) & 255));
      l->hsA = (int16_t) (((y - kFirst) * (int64_t) wind) >> 16);
    }
  }

  md->vdp.reg[1] |= 0x10;        // $4714 allows the DMAs before it calls the upload
  md->cpu.a[6] = 0xC00000;
  md_port_upload(md);
  roadLines(d, horizon);
  findFills(d);
  for(int i = 0; i < 64; i++) {
    uint32_t c = (uint32_t) (md->vdp.cram[2 * i] << 8 | md->vdp.cram[2 * i + 1]);
    d->colours[i] = (c >> 1 & 7) * 255 / 7 << 16 | (c >> 5 & 7) * 255 / 7 << 8 | (c >> 9 & 7) * 255 / 7;
  }
}

void md_draw_build(MdDraw* d, const Md* game, MdDrawView view) {
  take(d, game->ram, &game->vdp, game->cpu.d, game->cpu.a);
  build(d, view, ram16(d->md, V(-0x6054)) * 31 & 255, false);   // the count of pictures
}

// ---------------------------------------------------------------------------------------
// Between two states.

void md_draw_forget(MdDraw* d) { d->states = 0; }

void md_draw_keep(MdDraw* d, const Md* game) {
  double fall = d->states ? d->kept[d->last].fall : 0;
  d->last ^= 1;
  if(d->states < 2) d->states++;
  Kept* k = &d->kept[d->last];
  memcpy(k->ram, game->ram, sizeof k->ram);
  k->vdp = game->vdp;
  memcpy(k->d, game->cpu.d, sizeof k->d);
  memcpy(k->a, game->cpu.a, sizeof k->a);
  // 31 rows a picture, a picture every three states; -$60D6 stops them (the pause).
  if(k->ram[V(-0x60D6)] == 0 && k->ram[V(-0x60D6) + 1] == 0) fall += 31 / 3.0;
  k->fall = fall >= 256 ? fall - 256 : fall;
}

static uint32_t get(const uint8_t* ram, uint32_t at, int bytes) {
  uint32_t v = 0;
  for(int i = 0; i < bytes; i++) v = v << 8 | ram[(at + (uint32_t) i) & 0xFFFF];
  return v;
}
static void set(uint8_t* ram, uint32_t at, int bytes, uint32_t v) {
  for(int i = bytes; i-- > 0; v >>= 8) ram[(at + (uint32_t) i) & 0xFFFF] = (uint8_t) v;
}

// A word between the two states'. One that went further than `most` didn't move there (a car
// put back on the road, another object in its place): it stays until the whole way.
static void mixWord(MdDraw* d, uint32_t at, double part, int most) {
  const uint8_t *from = d->kept[d->last ^ 1].ram, *to = d->kept[d->last].ram;
  int16_t a = (int16_t) get(from, at, 2);
  int by = (int16_t) (uint16_t) (get(to, at, 2) - (uint16_t) a);
  if(by > most || by < -most) return;
  set(d->md->ram, at, 2, (uint16_t) (a + (int) lround(by * part)));
}

// A signed byte, as mixWord.
static void mixByte(MdDraw* d, uint32_t at, double part) {
  int a = (int8_t) d->kept[d->last ^ 1].ram[at & 0xFFFF], b = (int8_t) d->kept[d->last].ram[at & 0xFFFF];
  d->md->ram[at & 0xFFFF] = (uint8_t) (a + (int) lround((b - a) * part));
}

// A distance along the track (segment, fraction), which starts again at the track's length.
static void mixDistance(MdDraw* d, uint32_t at, double part) {
  const uint8_t *from = d->kept[d->last ^ 1].ram, *to = d->kept[d->last].ram;
  enum { kMost = 0x20000 };                // two segments: no car is that fast
  int64_t a = get(from, at, 4), by = (int64_t) get(to, at, 4) - a;
  int64_t track = (int64_t) get(from, V(-0x6D54), 2) << 16;
  bool round = by < -kMost, back = by > kMost;
  if(round) by += track;
  if(back) by -= track;
  if(by > kMost || by < -kMost) return;
  int64_t v = a + llround((double) by * part);
  if(round && v >= track) v -= track;
  if(back && v < 0) v += track;
  set(d->md->ram, at, 4, (uint32_t) v);
}

bool md_draw_between(MdDraw* d, double part, MdDrawView view) {
  if(d->states == 0) return false;
  const Kept *to = &d->kept[d->last], *from = d->states == 2 ? &d->kept[d->last ^ 1] : to;
  if(part >= 1 || d->states == 1) from = to;
  if(part < 0) part = 0;
  take(d, from->ram, &from->vdp, from->d, from->a);
  double fall = from->fall;
  // When the view lets go of the car or takes it back ($88A2: -$6B24 at 2, -$6BA2 negative;
  // past the finish line the car goes on alone) there is nothing in between.
  bool held = get(from->ram, V(-0x6B24), 2) != get(to->ram, V(-0x6B24), 2)
    || (from->ram[V(-0x6BA2)] & 0x80) != (to->ram[V(-0x6BA2)] & 0x80);
  if(from != to && !held) {
    // What the race frame reads of what the logic moves.
    mixDistance(d, V(-0x6B3E), part);      // the car: along the track,
    mixDistance(d, V(-0x6B36), part);      // ... its last place on it,
    mixWord(d, V(-0x6B3A), part, 0x80);    // across it,
    mixWord(d, V(-0x6B32), part, 0x80);
    mixWord(d, V(-0x6A9A), part, 0x80);
    mixByte(d, V(-0x6A98), part);          // up in the air,
    mixWord(d, V(-0x6B08), part, 0x200);   // and slanted there
    mixWord(d, V(-0x6B2A), part, 0x200);   // the near scenery's scroll and the sky's
    mixWord(d, V(-0x6B28), part, 0x200);
    // The opponents: an entry is the same car all along (when one is passed by another
    // the two swap speeds, not places).
    int cars = (int16_t) ram16(d->md, V(-0x628A)) + 1;
    for(int i = 0; i < cars && i < 32; i++) {
      mixDistance(d, V(-0x7ECC) + 12u * (uint32_t) i, part);
      mixWord(d, V(-0x7ECC) + 12u * (uint32_t) i + 4, part, 0x80);
    }
    // The track's moving objects: across it and their height.
    int objects = (int16_t) ram16(d->md, V(-0x5CD4));
    for(uint32_t i = 0; (int) i < objects && i < 16; i++) {
      mixWord(d, V(-0x5CD2) + 16 * i, part, 0x400);
      mixWord(d, V(-0x5CD2) + 16 * i + 2, part, 0x400);
    }
    double by = to->fall - from->fall;
    fall += (by < 0 ? by + 256 : by) * part;
  }
  build(d, view, (int) fall & 255, true);
  return true;
}

// ---------------------------------------------------------------------------------------
// Drawing. Each pixel keeps the highest of these, the higher in front.

enum { R_BACK, R_B, R_A, R_SPRITE, R_B_HIGH, R_A_HIGH, R_SPRITE_HIGH };

typedef struct Out { uint8_t rank[kMaxWidth], colour[kMaxWidth]; int width; } Out;

static void put(Out* o, int x, int rank, int colour) {
  if(x < 0 || x >= o->width || rank <= o->rank[x]) return;
  o->rank[x] = (uint8_t) rank;
  o->colour[x] = (uint8_t) colour;
}

// A plane's pixel: its colour, with bit 8 for the cell's priority, or -1.
static int planePixel(const MdDraw* d, int plane, uint32_t base, int x, int y) {
  const MdVdp* v = &d->md->vdp;
  int r = y >> 3;
  uint16_t e = cell(v, base, x >> 3, r);
  if(plane && (d->fillRows >> r & 1) && e == d->fillFrom[r]) e = d->fillTo[r];
  int tx = e & 0x0800 ? 7 - (x & 7) : x & 7, ty = e & 0x1000 ? 7 - (y & 7) : y & 7;
  uint8_t b = v->vram[((uint32_t) (e & 0x7FF) * 32 + (uint32_t) (ty * 4 + (tx >> 1))) & 0xFFFF];
  int px = tx & 1 ? b & 15 : b >> 4;
  return px == 0 ? -1 : (e >> 13 & 3) * 16 + px + (e & 0x8000 ? 0x100 : 0);
}

static void drawB(const MdDraw* d, const DrawLine* l, uint32_t base, Out* o) {
  int from = -d->view.margin - l->hsB;
  for(int x = 0; x < o->width; x++) {
    int px = from + x;
    // The road is around column 0 and the grass's middle at 256: past it the plane comes
    // round to the road again, so the line goes on with that column.
    if(l->road) px = px > 256 ? 256 : px < -256 ? -256 : px;
    int c = l->near ? l->near[px & 511] : planePixel(d, 1, base, px & 511, l->rowB);
    if(c >= 0) put(o, x, c & 0x100 ? R_B_HIGH : R_B, c & 63);
  }
}

static void drawA(const MdDraw* d, const DrawLine* l, uint32_t base, Out* o) {
  int margin = d->view.margin;
  if(l->useA == A_NONE) return;
  for(int x = 0; x < o->width; x++) {
    int px = x - margin;   // on the original screen
    switch(l->useA) {
      case A_DASH:         // each half at its side of the screen
        if(x < 128) px = x;
        else if(x >= 128 + 2 * margin) px = x - 2 * margin;
        else continue;
        break;
      case A_CAR:
        if(px < 0 || px > 255) continue;
        break;
      case A_STRIP:        // the game draws a structure only as far as its own screen's edges
        px = px < 0 ? 0 : px > 255 ? 255 : px;
        break;
      default: break;
    }
    int c = planePixel(d, 0, base, (px - l->hsA) & 511, l->rowA);
    if(c >= 0) put(o, x, c & 0x100 ? R_A_HIGH : R_A, c & 63);
  }
}

// The list, the nearest first, as the VDP goes through it: a sprite at x 0 after another one
// on the same line hides the rest of the list there (what a hill's crest covers).
static void drawSprites(const MdDraw* d, int y, Out* o) {
  const Md* md = d->md;
  int margin = d->view.margin;
  int drawn = 0;
  bool other = false;
  for(int n = d->first; n < 127; n++) {
    if(d->view.strict && (drawn == 16 || n - d->first >= 64)) return;
    uint32_t s = d->list + 8u * (uint32_t) n;
    int top = (ram16(md, s) & 0x1FF) - 128;
    uint16_t size = ram16(md, s + 2);
    int w = (size >> 10 & 3) + 1, h = (size >> 8 & 3) + 1;
    if(y < top || y >= top + h * 8) continue;
    int at = (int16_t) ram16(md, s + 6);
    if(at == 0) { if(other) return; } else other = true;
    drawn++;
    uint16_t tile = ram16(md, s + 4);
    int left = at - 128 + margin;
    if(n >= d->dash && n < d->world) left = at < 256 ? at - 128 : at - 128 + 2 * margin;
    int ty = tile & 0x1000 ? h * 8 - 1 - (y - top) : y - top;
    int rank = tile & 0x8000 ? R_SPRITE_HIGH : R_SPRITE;
    for(int x = 0; x < w * 8; x++) {
      int tx = tile & 0x0800 ? w * 8 - 1 - x : x;
      uint32_t t = (uint32_t) ((tile & 0x7FF) + (tx >> 3) * h + (ty >> 3)) * 32;
      uint8_t b = md->vdp.vram[(t + (uint32_t) ((ty & 7) * 4 + ((tx & 7) >> 1))) & 0xFFFF];
      int c = tx & 1 ? b & 15 : b >> 4;
      if(c) put(o, left + x, rank, (tile >> 13 & 3) * 16 + c);
    }
  }
}

void md_draw_render(MdDraw* d, uint32_t* pixels) {
  const MdVdp* v = &d->md->vdp;
  int width = 256 + 2 * d->view.margin;
  uint32_t a = baseOf(v, 0), b = baseOf(v, 1);
  Out o;
  o.width = width;
  for(int y = 0; y < kLines; y++, pixels += width) {
    if(!d->view.full && (y < kFirst || y >= kFirst + kGameLines)) {
      memset(pixels, 0, sizeof *pixels * (size_t) width);
      continue;
    }
    memset(o.rank, R_BACK, (size_t) width);
    memset(o.colour, v->reg[7] & 63, (size_t) width);
    drawB(d, &d->line[y], b, &o);
    drawA(d, &d->line[y], a, &o);
    drawSprites(d, y, &o);
    for(int x = 0; x < width; x++) pixels[x] = d->colours[o.colour[x]];
  }
}

bool md_draw_line(const MdDraw* d, int y, int* side, int* row) {
  if(y < 0 || y >= kLines || !d->line[y].road) return false;
  *side = d->line[y].hsB;
  *row = d->line[y].rowB;
  return true;
}
