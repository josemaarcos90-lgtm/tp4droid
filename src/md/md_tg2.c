#include "md_tg2.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "md.h"
#include "md_draw.h"
#include "md_lang.h"
#include "md_lockstep.h"
#include "md_music.h"
#include "md_port.h"
#include "md_race.h"

// Where the Mega Drive Top Gear 2 (USA) keeps what this file looks at.
enum {
  kFxDriver = 0x701F6,     // the effects driver the game copies into the Z80 for a race
  kFxProbeAt = 0x300,      // where in it to compare (its first $200 become variables;
  kFxProbe = 0x40,         // the music driver differs there), and how many bytes
  kRaceIndex = 0x16BE,     // RAM word ($FF16BE): which race of the country; the music
                           // setting plays song {1, 2, 3, 6}[index & 3] ($0251FA)
  kSumStart = 0x1D8C,      // where the game adds up the cartridge, starting
  kSumEnd = 0x1DAA,
  kPaused = 0x2332,        // RAM word ($FF2332): 1 while the race is paused
  kTwoPlayers = 0x189E,    // RAM word ($FF189E): not 0 in a race for two
  kRaceLoop = 0x65EE,      // the race's main loop, where the 68000 waits between its pictures
  kRaceLoopEnd = 0x6656,
  // The race's road, one player ($00692E-$00696A: segments $7F90, lines $8414, sky and
  // road $8548, ...). Its lines run from line 8 for as many as the RAM word $FF17BC says
  // (200, to line 207). The road's horizontal scroll goes to the table at $FF386A (line 8
  // first, two words a line: planes A and B), its vertical scroll to a list the horizontal
  // interrupt sends line by line: from the address in $FF231A, two words a line (A, B) and
  // a VDP command. The game builds one list while the other is shown, and swaps them.
  kRoadStart = 0x692E,
  kRoadBuilt = 0x694C,     // after the road ($8548): each line's row, in the first band
  kRoadEnd = 0x6952,       // after its stripes ($79D6): each line's band (colour phase)
  kRoadLines = 0x17BC,
  kRoadHscroll = 0x386A,
  kRoadList = 0x231A,
  kRoadRows = 0x222A,      // RAM long: the table of the road's texture rows, by depth / 16
  kFullLines = 216,        // lines 8..223
  kAfterRaceMenu = 0x1E570,  // return address of the menu after a race ($01E56C bsr $1F618)
  kPoints = 0x21A4,          // RAM: the drivers' championship points, a word every 6 bytes
  // The vertical interrupt ($004714) either sends a finished picture ($004768, then on to
  // the end at $004770) or, when none is ready, does the frame's other jobs from $004774:
  // the HUD ($00E4A0), the flashing colours, a few registers.
  // Player 1's car ($FF18CA). The pad's buttons become the car's actions at $00D872 (byte
  // +$30: bit 0 steers left, 1 right, 2 brakes, 3 accelerates; the buttons' actions are
  // words at +$E4.., the control setup). The steering ($00D186..) pushes the car's turn
  // (d6, kept at +$10) by +$FE an update, and from $00D2BA it is held within +-32.
  kCar1 = 0xFF18CA,
  kCar2 = 0xFF1D22,        // player 2's, in a race for two
  kCarActions = 0xD876,
  kCarTurnHeld = 0xD2BA,
  kVintSent = 0x4770,
  kVintJobs = 0x4774,
};
static const uint8_t kRaceSongs[4] = {1, 2, 3, 6};

// The game's sound raw is about a third as loud as the Mega Drive's (Genesis Plus GX puts out
// 3.1 to 3.4 times as much); the extra music sits a little under the effects.
#define GAME_GAIN 3.0f
#define MUSIC_GAIN 2.2f

struct MdTg2 {
  Md* md;
  MdLockstep* port;  // translated routines (md_tg2_set_port), or NULL
  bool h32;          // the screen is H32 this frame: the race's hooks are on
  MdMusic* extra;
  uint8_t* rom;
  size_t romSize;
  uint8_t* cart;             // what the console runs: the ROM, with the texts in Portuguese or not (md_lang.h)
  bool portuguese, portugueseWanted;
  bool withMusic;
  int song;                  // what the extra sound half was told to play
  uint32_t pixels[MD_TG2_WIDTH * MD_TG2_HEIGHT];
  // Widescreen: 256 + 2 * wideMargin; the buffer holds the widest case.
  int wideMargin;
  uint32_t* widePixels;
  // The observer's sprites (md_race_extraSprites): the ones gathered while the game builds
  // its sprite list, and the ones of the list it last sent to the VDP, which are drawn.
  uint16_t extraNext[256][4], extraShown[256][4];
  int extraNextCount, extraShownCount;
  bool extraBuilding;     // the game has started a list since the last one was sent
  uint32_t lastLoopA0, lastLoopSp;  // the last loop seen (an interrupt can show it twice)
  int raceLeft;           // frames the wide picture stays on after the last loop was seen
  bool smooth;            // the 68000 twice as fast in a race (md_tg2_set_smooth)
  int raceFrames;         // frames since the race (raceLeft) came on
  int afterRace;          // frames the menu after a race's results has been on
  bool raceLoop;          // the race's object loop ran this frame
  uint32_t raceUpdates;   // frames of races (md_tg2_race_updates)
  MdPortPad pad[2];       // the players' modern controls (md_tg2_set_player_analog)
  // Smooth motion for one player: the race run by its C routines (md_lockstep.h, native) and
  // drawn from the state after each frame (md_draw.h).
  bool drawn;             // this frame is run that way
  MdLockstep* native;
  int since;              // a loaded state's md_lockstep_since, for the next frame
  MdDraw* draw;
  bool drawable;          // the race's picture can be drawn from the last frame's state
  bool undrawn;           // ... and hasn't been
  bool picture;           // widePixels has been drawn since the race came on
  bool checkpoint;        // a new checkpoint (md_tg2_checkpoint)
  double hsFixAt0, hsFixSlope;  // the game's plane B scroll less the copy's, by line (onLine)
  int seam[4];            // for tests: plane B's scroll on lines 206, 207 (the game's, as drawn)
                          // and 208 (ours, and as the copy has it); seamValid
  bool seamValid;
  // Full height: a second Mega Drive the road's routines run on, from a copy of the game's
  // state, for all 224 lines. What they work out for the lines the game doesn't show is
  // kept for the list it goes with (the key: where the list is in the RAM).
  bool fullHeight;
  Md* shadow;
  uint8_t* shadowRom;       // the ROM it runs, with the texture row tables completed
  uint32_t rowTables[8];    // the tables completed so far
  int rowTableCount;
  uint8_t* state;
  int stateSize;
  unsigned long roadFrame;  // the frame the road was last worked out on, + 1
  int roadLast;             // the slot written last
  uint32_t roadShown;       // the list being shown this frame
  int nearBand;               // the band the last of those lines used
  bool nearBand2;             // the start line's band is on the game's lines just above
  int16_t nearRows[16][512];  // the road's rows nearer than the game's art has (see nearRow)
  int roadBand207, roadIdx207;  // the texture of line 207 this frame
  struct { uint32_t key; bool valid; uint16_t hsA[224], hsB[224], vsA[224], vsB[224]; } road[2];
  // The game's sound at the YM2612's rate, waiting to be resampled to the host's.
  int16_t* fifo;
  int fifoLen, fifoCap;
  double pos;                // where in the fifo the next output frame falls, fractional
};

static void applyWide(MdTg2* g);
static void onStep(void* ctx, Md* md);
static void onLine(void* ctx, Md* md, int line);
static void onDma(void* ctx, Md* md, uint32_t src, uint32_t len, uint16_t dest, bool fill);

MdTg2* md_tg2_create(const uint8_t* rom, size_t size) {
  if(rom == NULL || size < kFxDriver + kFxProbeAt + kFxProbe) return NULL;
  MdTg2* g = calloc(1, sizeof(MdTg2));
  if(g == NULL) return NULL;
  g->extra = md_music_create(rom, size);  // checks the ROM is the game
  g->rom = malloc(size);
  if(g->extra == NULL || g->rom == NULL) { md_tg2_free(g); return NULL; }
  memcpy(g->rom, rom, size);
  g->romSize = size;
  if(size == MD_LANG_ROM && (g->cart = malloc(MD_LANG_CART)) != NULL) md_lang_init(g->cart, rom);
  g->md = g->cart ? md_create(g->cart, MD_LANG_CART) : md_create(g->rom, size);
  if(g->md == NULL) { md_tg2_free(g); return NULL; }
  g->widePixels = malloc(448u * MD_TG2_HEIGHT * sizeof(uint32_t));
  if(g->widePixels == NULL) { md_tg2_free(g); return NULL; }
  g->md->pixels = g->pixels;
  g->md->dmaHook = onDma;
  g->md->dmaCtx = g;
  g->md->lineHook = onLine;
  g->md->lineCtx = g;
  applyWide(g);
  g->withMusic = true;
  return g;
}

// The texts in the language wanted, but not while the game, starting, adds up the cartridge.
static void applyLanguage(MdTg2* g) {
  uint32_t pc = g->md->cpu.pc;
  if(g->cart == NULL || g->portuguese == g->portugueseWanted || (pc >= kSumStart && pc < kSumEnd)) return;
  g->portuguese = g->portugueseWanted;
  md_lang_set(g->cart, g->rom, g->portuguese);
}

void md_tg2_set_portuguese(MdTg2* g, bool on) {
  g->portugueseWanted = on;
  applyLanguage(g);
}

void md_tg2_free(MdTg2* g) {
  if(g == NULL) return;
  // The base picture lives inside this object, not in a malloc that md_free should release.
  if(g->md) g->md->pixels = NULL;
  if(g->md) md_free(g->md);
  md_music_free(g->extra);
  free(g->rom);
  free(g->cart);
  free(g->fifo);
  free(g->widePixels);
  md_draw_free(g->draw);
  md_lockstep_destroy(g->native);
  md_free(g->shadow);
  free(g->shadowRom);
  free(g->state);
  free(g);
}

void md_tg2_set_port(MdTg2* g, MdLockstep* port) {
  g->port = port;
  md_lockstep_reset(port);
}

// What was drawn or kept of a race is no longer what the game does.
static void forget(MdTg2* g) {
  md_lockstep_reset(g->port);
  md_lockstep_reset(g->native);
  if(g->draw) md_draw_forget(g->draw);
  g->drawable = g->undrawn = false;
}

void md_tg2_reset(MdTg2* g) {
  md_reset(g->md);
  g->picture = false;
  g->since = 0;
  forget(g);
  md_music_play(g->extra, 0);
  md_music_pause(g->extra, false);
  g->song = 0;
  g->fifoLen = 0;
  g->pos = 0;
  g->extraShownCount = 0;
  g->extraBuilding = false;
  g->raceLeft = 0;
  g->road[0].valid = g->road[1].valid = false;
  applyWide(g);
}

void md_tg2_set_player_buttons(MdTg2* g, int player, uint16_t buttons) {
  if(player == 1 || player == 2) g->md->padButtons[player - 1] = buttons;
}

void md_tg2_set_buttons(MdTg2* g, uint16_t buttons) { md_tg2_set_player_buttons(g, 1, buttons); }

static uint16_t ramWord(const Md* md, int adr) {
  return (uint16_t) (md->ram[adr] << 8 | md->ram[adr + 1]);
}

// The race's effects driver in the Z80, and the game on its "sound effects" setting (with
// "music" a race keeps the music driver, and nothing is added).
static bool effectsDriverIn(const MdTg2* g) {
  return memcmp(g->md->zram + kFxProbeAt, g->rom + kFxDriver + kFxProbeAt, kFxProbe) == 0;
}

// The Top Gear 2 widescreen: plane A's HUD lines (scroll 0) have the left HUD in their left
// half and the right HUD in the right half; its car lines are centred. The HUD's sprites
// (the map markers, and the whole HUD while plane A draws a bridge) use tiles $000-$11F;
// every other sprite, the car's overlay included, is placed with the world, and so are the
// extra ones the observer finds (onStep).
static void applyWide(MdTg2* g) {
  Md* md = g->md;
  md->widePixels = g->widePixels;
  md->wide.margin = g->wideMargin;
  md->wide.two = ramWord(md, kTwoPlayers) != 0;
  md->wide.width = !g->drawn && (g->wideMargin > 0 || g->fullHeight) ? 256 + 2 * g->wideMargin : 0;
  md->wide.full = g->fullHeight && !md->wide.two;
  md->wide.tall = g->fullHeight && md->wide.two;
  md->wide.hudTile1 = 0x11F;
  md->wide.hudLine1 = 112;  // the HUD is in the top half (the car, in the air, uses its tiles)
}

// Plane B rows that are one tile repeated across half the row and one transparent tile
// across the other half (the horizon, row 55): the narrow screen only ever shows the first
// half, the wide one would show the hole. Looked for again every frame (64 rows, cheap): the
// game loads plane B in parts and changes it during a race.
static bool tileTransparent(const Md* md, int tile) {
  uint32_t o = (uint32_t) (tile & 0x7FF) * 32;
  for(int i = 0; i < 32; i++)
    if(md->vdp.vram[(o + (uint32_t) i) & 0xFFFF] != 0) return false;
  return true;
}

static int halfTile(const Md* md, int row, int c0) {
  uint16_t first = 0;
  for(int c = c0; c < c0 + 32; c++) {
    uint32_t o = (uint32_t) row + (uint32_t) c * 2;
    uint16_t e = (uint16_t) (md->vdp.vram[o & 0xFFFF] << 8 | md->vdp.vram[(o + 1) & 0xFFFF]);
    if(c == c0) first = e;
    else if(e != first) return -1;
  }
  return first;
}

static void findFills(MdTg2* g) {
  Md* md = g->md;
  MdWide* w = &md->wide;
  w->fillRows = 0;
  if((md->vdp.reg[16] & 0x03) != 1) return;  // the race's planes are 64 cells across
  int base = (md->vdp.reg[4] & 0x07) << 13;
  for(int r = 0; r < 64; r++) {
    int row = base + r * 128;
    int a = halfTile(md, row, 0), b = halfTile(md, row, 32);
    if(a < 0 || b < 0) continue;
    bool ta = tileTransparent(md, a), tb = tileTransparent(md, b);
    if(ta == tb) continue;
    w->fillFrom[r] = (uint16_t) (ta ? a : b);
    w->fillTo[r] = (uint16_t) (ta ? b : a);
    w->fillRows |= UINT64_C(1) << r;
  }
}

// At the entry of the object loop ($00B5D8): the sprites only the wide screen shows, from the
// same state. The game's own loop then runs as always.
static void runRoad(MdTg2* g, Md* md);

static void tg2Step(MdTg2* g, Md* md);

static void onStep(void* ctx, Md* md) {
  MdTg2* g = ctx;
  if(g->h32) tg2Step(g, md);
  MdLockstep* port = g->drawn ? g->native : g->port;
  if(port) md_lockstep_step(port, md);
}

static void tg2Step(MdTg2* g, Md* md) {
  // Smooth motion: a picture is ready every frame, so the other jobs would never run (the
  // HUD would stay still). They run after the picture, in the same interrupt.
  if(md->cpu.pc == kVintSent && md->overclock > 1) { md->cpu.pc = kVintJobs; return; }
  if(md->cpu.pc == kRoadStart && g->fullHeight && !g->drawn && ramWord(md, kTwoPlayers) == 0 && g->roadFrame != md->frame + 1) {
    g->roadFrame = md->frame + 1;  // once a frame: an interrupt brings the CPU back here
    runRoad(g, md);
  }
  uint32_t car = md->cpu.a[4] & 0xFFFFFF;
  bool player = car == kCar1 || car == kCar2;
  if(md->cpu.pc == kCarActions && player) {
    // Modern controls (md_port.h).
    uint8_t* act = &md->ram[(car + 0x30) & 0xFFFF];
    *act = md_port_padActions(g->pad, car, *act);
    return;
  }
  if(md->cpu.pc == kCarTurnHeld && player && g->pad[car == kCar2].steer > 0) {
    int16_t turn = md_port_padTurn(g->pad, car, md->ram[(car + 0x30) & 0xFFFF], (int16_t) md->cpu.d[6]);
    md->cpu.d[6] = (md->cpu.d[6] & 0xFFFF0000u) | (uint16_t) turn;
    return;
  }
  if(md->cpu.pc != 0x00B5D8u) return;
  g->raceLeft = 30;
  g->raceLoop = true;
  // Taking an interrupt here comes back to the same entry: count the loop once.
  if(g->extraBuilding && md->cpu.a[0] == g->lastLoopA0 && md->cpu.a[7] == g->lastLoopSp) return;
  if(!g->extraBuilding) g->extraNextCount = 0;
  g->extraBuilding = true;
  g->lastLoopA0 = md->cpu.a[0];
  g->lastLoopSp = md->cpu.a[7];
  if(g->drawn || (g->wideMargin == 0 && !g->fullHeight)) return;   // no wide picture: no extras
  g->extraNextCount += md_race_extraSprites(md, g->wideMargin, md->wide.tall ? MD_TALL_SKY2 : 0, md->wide.full ? 224 - 208 : 0,
                                            g->extraNext + g->extraNextCount,
                                            256 - g->extraNextCount);
}

static uint32_t ramLong(const Md* md, uint32_t adr) {
  adr &= 0xFFFF;
  return (uint32_t) md->ram[adr] << 24 | (uint32_t) md->ram[(adr + 1) & 0xFFFF] << 16 |
         (uint32_t) md->ram[(adr + 2) & 0xFFFF] << 8 | md->ram[(adr + 3) & 0xFFFF];
}

// The road for all 224 lines. The game's state is copied to the second machine, which runs
// the road's routines with 216 lines instead of 200 (with no interrupts; they only work in
// the RAM), and the values for every line are kept with the list they belong to. The game
// goes on as if nothing happened: nothing of its own is touched.
// The road's texture rows by depth: a table of 256 words of which the game fills as many as
// its 200 lines reach (177 for the first track, (3349 i + 384) >> 12, a straight line), and
// zeros after them. The nearer lines need the rest: they go on with the slope of the last
// 16 entries, in the second machine's ROM only.
static void completeRowTable(MdTg2* g, uint32_t tab) {
  for(int i = 0; i < g->rowTableCount; i++)
    if(g->rowTables[i] == tab) return;
  if(g->rowTableCount < 8) g->rowTables[g->rowTableCount++] = tab;
  if(tab + 512 > g->romSize) return;
  uint8_t* t = g->shadowRom + tab;
  int v[256];
  for(int i = 0; i < 256; i++) v[i] = (int16_t) (t[2 * i] << 8 | t[2 * i + 1]);
  int n = 256;
  while(n > 2 && v[n - 1] == 0) n--;
  if(n < 32 || n == 256) return;  // not a table like that one
  for(int i = n; i < 256; i++) {
    int w = v[n - 1] + ((v[n - 1] - v[n - 17]) * (i - n + 1)) / 16;
    t[2 * i] = (uint8_t) (w >> 8);
    t[2 * i + 1] = (uint8_t) w;
  }
}

static void runRoad(MdTg2* g, Md* md) {
  if(g->shadow == NULL) {
    g->shadowRom = malloc(g->romSize);
    if(g->shadowRom == NULL) { g->fullHeight = false; return; }
    memcpy(g->shadowRom, g->rom, g->romSize);
    g->shadow = md_create(g->shadowRom, g->romSize);
    g->stateSize = md_save_state(md, NULL);
    g->state = malloc((size_t) g->stateSize);
    if(g->shadow == NULL || g->state == NULL) { g->fullHeight = false; return; }
  }
  Md* s = g->shadow;
  md_save_state(md, g->state);
  md_load_state(s, g->state, g->stateSize);
  s->cpu.irqLine = 0;
  completeRowTable(g, ramLong(md, kRoadRows) & 0xFFFFFF);
  s->ram[kRoadLines] = (uint8_t) (kFullLines >> 8);
  s->ram[kRoadLines + 1] = (uint8_t) kFullLines;
  uint32_t key = ramLong(md, kRoadList) & 0xFFFF;
  for(int guard = 0; guard < 2000000 && s->cpu.pc != kRoadBuilt; guard++) m68k_step(&s->cpu);
  if(s->cpu.pc != kRoadBuilt) return;
  // Each line's row as the road has it, before the stripes put it in its band: the stripes
  // leave some of the lines past the game's last with rows of something else.
  static uint16_t built[224];
  for(int line = 1; line < 224; line++) built[line] = (uint16_t) ramLong(s, key + 8u * (uint32_t) (line - 1));
  for(int guard = 0; guard < 2000000 && s->cpu.pc != kRoadEnd; guard++) m68k_step(&s->cpu);
  if(s->cpu.pc != kRoadEnd) return;
  // The slot of this list, or else the one not written last.
  int slot = g->road[0].valid && g->road[0].key == key ? 0
           : g->road[1].valid && g->road[1].key == key ? 1 : g->roadLast ^ 1;
  g->roadLast = slot;
  g->road[slot].key = key;
  g->road[slot].valid = true;
  for(int line = 1; line < 224; line++) {
    uint32_t v = ramLong(s, key + 8u * (uint32_t) (line - 1));
    g->road[slot].vsA[line] = (uint16_t) (v >> 16);
    g->road[slot].vsB[line] = (uint16_t) v;
  }
  // Below the game's last line: the row the road gave, in the band the stripes gave, or in
  // the band of the line before if the stripes' row is not that row in some band. A band
  // with see-through or black pixels in its last row is not one to go on with: the game fills it
  // with something else at times (black at the sides, a road of another shape), which on
  // its last lines hardly shows but would on the 16 more.
  bool usable[3];
  for(int b = 0; b < 3; b++) {
    usable[b] = true;
    for(int x = 0; x < 512 && usable[b]; x += 2) {
      int c = md_planePixelAt(&md->vdp, 1, x, b * 144 + 143);
      if(c < 0) { usable[b] = false; break; }
      c &= 0x3F;
      usable[b] = ((md->vdp.cram[2 * c] << 8 | md->vdp.cram[2 * c + 1]) & 0xEEE) != 0;
    }
  }
  // In a tunnel the game draws all its nearer lines with black at the sides: then it's the
  // band to go on with.
  int band200 = ((200 + g->road[slot].vsB[200]) & 511) / 144;
  if(band200 < 3) usable[band200] = true;
  int band = 0;
  for(int line = 200; line < 224; line++) {
    int row = (line + built[line]) & 511;
    int striped = (line + g->road[slot].vsB[line]) & 511;
    int k = (striped - row + 72 + 512) % 512 / 144;
    int off = striped - row - 144 * k;
    if(k < 3 && off >= -3 && off <= 3 && usable[k]) band = k;
    g->road[slot].vsB[line] = (uint16_t) ((row + 144 * band - line) & 511);
  }
  for(int line = 8; line < 224; line++) {
    uint32_t h = ramLong(s, kRoadHscroll + 4u * (uint32_t) (line - 8));
    g->road[slot].hsA[line] = (uint16_t) (h >> 16);
    g->road[slot].hsB[line] = (uint16_t) h;
  }
}

// The road's texture in plane B is a trapezoid, in bands of 144 rows (one for each colour
// phase of the stripes): row i of a band is the road at the width it has at some depth,
// and every boundary in it (the road's edges, its stripes, the grass) moves in a straight
// line from row to row. The lines nearer than the game's 200 need rows past the band's
// last (143): each boundary goes on along its line, measured between rows 103 and 143.
// A band that is not like that gives its last row instead.
static int runsOf(const Md* md, int row, int16_t* colour, int16_t* start) {
  int n = 0;
  int prev = -2;
  for(int x = 0; x < 512; x++) {
    int c = md_planePixelAt(&md->vdp, 1, x, row);
    if(c != prev) {
      if(n == 64) return -1;
      colour[n] = (int16_t) c;
      start[n++] = (int16_t) x;
      prev = c;
    }
  }
  return n;
}

static void nearRow(const Md* md, int band, int idx, int16_t* out) {
  int16_t ca[64], sa[64], cb[64], sb[64];
  int na = runsOf(md, band * 144 + 103, ca, sa);
  int nb = runsOf(md, band * 144 + 143, cb, sb);
  bool same = na > 0 && na == nb;
  for(int i = 0; same && i < na; i++) same = ca[i] == cb[i];
  if(!same) {
    for(int x = 0; x < 512; x++) out[x] = (int16_t) md_planePixelAt(&md->vdp, 1, x, band * 144 + 143);
    return;
  }
  int prevEnd = 0;
  for(int i = 0; i < nb; i++) {
    int from = i == 0 ? 0 : sb[i] + ((sb[i] - sa[i]) * (idx - 143) + (sb[i] >= sa[i] ? 20 : -20)) / 40;
    int to = i + 1 < nb ? sb[i + 1] + ((sb[i + 1] - sa[i + 1]) * (idx - 143) + (sb[i + 1] >= sa[i + 1] ? 20 : -20)) / 40 : 512;
    if(from < prevEnd) from = prevEnd;
    if(to > 512) to = 512;
    for(int x = from; x < to; x++) out[x] = cb[i];
    if(to > prevEnd) prevEnd = to;
  }
  for(int x = prevEnd; x < 512; x++) out[x] = cb[nb - 1];
}

// Before every line is drawn: at full height, the lines the game doesn't show (the top one,
// whose values are left over from the frame before, and those after its last) take the
// values worked out for the list being shown. The list being shown is the one the
// horizontal interrupt is going through: a5 has gone 8 bytes a line from its start.
static void onLine(void* ctx, Md* md, int line) {
  MdTg2* g = ctx;
  if(line < 0 || line >= 224) return;
  md->wide.line[line].set = false;
  if(!md->wide.full || !md->wide.race) return;
  static const int kFirstOwn = 208;
  if(line >= 8 && line < kFirstOwn) return;
  if(line == 0) g->roadShown = md->cpu.a[5] & 0xFFFF;
  int slot = g->road[0].valid && g->road[0].key == g->roadShown ? 0
           : g->road[1].valid && g->road[1].key == g->roadShown ? 1 : -1;
  if(slot < 0) return;
  if(line == kFirstOwn) {
    // The copy sees the road a little to one side of where the game drew it at times (what
    // the game changes in its interrupts while it builds the picture), by an amount that
    // grows down the screen. That difference, measured on lines the game shows and the copy
    // matches (168..199) as a straight line, carries on into the lines below 207.
    int base = (md->vdp.reg[13] & 0x3F) << 10;
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    for(int L = 168; L < 200; L++) {
      uint32_t o = (uint32_t) (base + L * 4 + 2) & 0xFFFF;
      uint16_t game = (uint16_t) (md->vdp.vram[o] << 8 | md->vdp.vram[(o + 1) & 0xFFFF]);
      int d = (int16_t) ((uint16_t) (game - g->road[slot].hsB[L]) << 6) >> 6;  // 10 bits
      n++; sx += L; sy += d; sxx += (double) L * L; sxy += (double) L * d;
    }
    double den = n * sxx - sx * sx;
    g->hsFixSlope = den != 0 ? (n * sxy - sx * sy) / den : 0;
    g->hsFixAt0 = (sy - g->hsFixSlope * sx) / n;
    // Line 207's texture row, as the game drew it: the nearer lines go on from it.
    int r = (207 + g->road[slot].vsB[207]) & 511;
    g->roadBand207 = r / 144;
    g->roadIdx207 = r % 144;
  }
  md->wide.line[line].rowB = NULL;
  if(line >= kFirstOwn && g->roadBand207 < 3) {
    // Which band this line's row is in: the one that puts it just past line 207's.
    int r = (line + g->road[slot].vsB[line]) & 511;
    int idx = -1, band = 0;
    for(int b = 0; b < 3; b++) {
      int i = r - 144 * b;
      if(i >= g->roadIdx207 - 4 && i <= g->roadIdx207 + 4 * (line - 207) + 4) { idx = i; band = b; break; }
    }
    // The third band is the start line's light road: only when the game's own lines below
    // 150 already show it coming. Otherwise (the stripes' routine leaves odd values on these
    // lines at times) the line keeps the band of the one before.
    if(line == kFirstOwn) {
      g->nearBand = g->roadBand207;
      g->nearBand2 = false;
      for(int L = 150; L < 208; L++)
        if(((L + g->road[slot].vsB[L]) & 511) >= 288) g->nearBand2 = true;
    }
    if(idx >= 0 && band == 2 && !g->nearBand2) {
      band = g->nearBand;
      g->road[slot].vsB[line] = (uint16_t) ((idx + 144 * band - line) & 511);
    }
    if(idx >= 0) g->nearBand = band;
    if(idx > 143 && line - kFirstOwn < 16) {
      int16_t* out = g->nearRows[line - kFirstOwn];
      nearRow(md, band, idx, out);
      md->wide.line[line].rowB = out;
    }
  }
  // The top lines show the same rows of the planes as line 8 (the sky, which the game
  // draws that way down to the HUD).
  int from = line < 8 ? 8 : line;
  int up = from - line;
  md->wide.line[line].set = true;
  // Below the game's last line its list has no plane A of its own (the black band's row).
  md->wide.line[line].noA = line >= kFirstOwn;
  md->wide.line[line].vsA = (uint16_t) (g->road[slot].vsA[from] + up);
  md->wide.line[line].vsB = (uint16_t) (g->road[slot].vsB[from] + up);
  md->wide.line[line].hsA = g->road[slot].hsA[from];
  md->wide.line[line].hsB = g->road[slot].hsB[from];
  if(line >= kFirstOwn) {
    double fix = g->hsFixAt0 + g->hsFixSlope * line;
    md->wide.line[line].hsB = (uint16_t) (g->road[slot].hsB[from] + (int) (fix < 0 ? fix - 0.5 : fix + 0.5));
  }
  if(line == kFirstOwn) {
    int base = (md->vdp.reg[13] & 0x3F) << 10;
    for(int k = 0; k < 2; k++) {
      uint32_t o = (uint32_t) (base + (206 + k) * 4 + 2) & 0xFFFF;
      g->seam[k] = md->vdp.vram[o] << 8 | md->vdp.vram[(o + 1) & 0xFFFF];
    }
    g->seam[2] = md->wide.line[line].hsB;
    g->seam[3] = g->road[slot].hsB[line];
    g->seamValid = true;
  }
}

// The sprite list going to the VDP: the wide screen's extra sprites of that list go with it.
static void onDma(void* ctx, Md* md, uint32_t src, uint32_t len, uint16_t dest, bool fill) {
  MdTg2* g = ctx;
  (void) src;
  (void) len;
  if(fill) return;
  uint16_t sat = (uint16_t) ((md->vdp.reg[5] & 0x7F) << 9);
  if(dest == sat && g->extraBuilding) {
    memcpy(g->extraShown, g->extraNext, sizeof(g->extraNext[0]) * (size_t) g->extraNextCount);
    g->extraShownCount = g->extraNextCount;
    g->extraBuilding = false;
  }
}

void md_tg2_set_wide(MdTg2* g, int margin) {
  if(g == NULL || g->md == NULL) return;
  if(margin < 0) margin = 0;
  if(margin > 96) margin = 96;
  g->wideMargin = margin;
  g->picture = g->undrawn = g->drawable;   // the picture there is has another shape
  g->extraShownCount = 0;
  g->extraBuilding = false;
  applyWide(g);
  findFills(g);
}

int md_tg2_wide_margin(const MdTg2* g) {
  return g != NULL ? g->wideMargin : 0;
}

void md_tg2_set_player_analog(MdTg2* g, int player, int steer, int gas, int brake) {
  if(g == NULL || player < 1 || player > 2) return;
  MdPortPad* pad = &g->pad[player - 1];
  pad->steer = steer;
  pad->gas = gas;
  pad->brake = brake;
}

void md_tg2_set_analog(MdTg2* g, int steer, int gas, int brake) { md_tg2_set_player_analog(g, 1, steer, gas, brake); }

void md_tg2_race_buttons(const MdTg2* g, int player, uint16_t* gas, uint16_t* brake) {
  static const uint16_t kButtons[7] = {MD_UP, MD_DOWN, MD_LEFT, MD_RIGHT, MD_B, MD_A, MD_C};
  *gas = *brake = 0;
  if(g == NULL) return;
  for(int i = 0; i < 7; i++) {
    int action = ramWord(g->md, ((player == 2 ? kCar2 : kCar1) + 0xE4 + 2 * i) & 0xFFFF);
    if(action == 3) *gas |= kButtons[i];
    if(action == 2) *brake |= kButtons[i];
  }
}

uint32_t md_tg2_race_updates(const MdTg2* g) {
  return g ? g->raceUpdates : 0;
}

bool md_tg2_checkpoint(MdTg2* g) {
  bool c = g != NULL && g->checkpoint;
  if(g) g->checkpoint = false;
  return c;
}

void md_tg2_set_smooth(MdTg2* g, bool on) {
  if(g != NULL) g->smooth = on;
}

void md_tg2_set_full_height(MdTg2* g, bool on) {
  if(g == NULL) return;
  g->fullHeight = on;
  g->picture = g->undrawn = g->drawable;
  g->road[0].valid = g->road[1].valid = false;
  applyWide(g);
}

bool md_tg2_seam(MdTg2* g, int values[4]) {
  if(g == NULL || !g->seamValid) return false;
  memcpy(values, g->seam, sizeof g->seam);
  g->seamValid = false;
  return true;
}

bool md_tg2_full_line(const MdTg2* g, int line, uint16_t values[4]) {
  if(g == NULL || line < 0 || line >= 224) return false;
  for(int slot = 0; slot < 2; slot++) {
    if(!g->road[slot].valid || g->road[slot].key != g->roadShown) continue;
    values[0] = g->road[slot].hsA[line];
    values[1] = g->road[slot].hsB[line];
    values[2] = g->road[slot].vsA[line];
    values[3] = g->road[slot].vsB[line];
    return true;
  }
  return false;
}

bool md_tg2_between(MdTg2* g, double part) {
  if(g == NULL || !g->drawable) return false;
  MdDrawView view = {.margin = g->wideMargin, .full = g->fullHeight};
  if(!md_draw_between(g->draw, part, view)) return false;
  md_draw_render(g->draw, g->widePixels);
  g->undrawn = false;
  g->picture = true;
  return true;
}

const uint32_t* md_tg2_wide_pixels(MdTg2* g, int* width) {
  if(g && g->undrawn) md_tg2_between(g, 1);
  if(g == NULL || (g->wideMargin <= 0 && !g->fullHeight && !(g->drawn && g->picture))) {
    if(width) *width = 0;
    return NULL;
  }
  if(width) *width = 256 + 2 * g->wideMargin;
  return g->widePixels;
}

const Md* md_tg2_md(const MdTg2* g) {
  return g != NULL ? g->md : NULL;
}

static void pullAudio(MdTg2* g) {
  for(;;) {
    if(g->fifoCap - g->fifoLen < 2048) {
      int cap = g->fifoCap ? g->fifoCap * 2 : 8192;
      int16_t* p = realloc(g->fifo, (size_t) cap * 2 * sizeof(int16_t));
      if(p == NULL) return;
      g->fifo = p;
      g->fifoCap = cap;
    }
    int n = md_takeAudio(g->md, g->fifo + 2 * g->fifoLen, g->fifoCap - g->fifoLen);
    if(n <= 0) return;
    g->fifoLen += n;
  }
}

// Whether this frame is run in C and drawn from its state: smooth motion, one player, on the
// race's kind of screen (its setup and some menus share it: nothing is drawn there).
static bool runsDrawn(MdTg2* g, bool h32) {
  if(!g->smooth || !h32 || ramWord(g->md, kTwoPlayers) != 0) return false;
  if(g->native == NULL) g->native = md_lockstep_create(MD_PORT_NATIVE);
  if(g->draw == NULL) g->draw = md_draw_create(g->rom, g->romSize);
  return g->native != NULL && g->draw != NULL;
}

// After a frame run that way: keeps the state if the 68000 is waiting in the race's loop (it
// always is, from the race's first picture to its last, paused or not).
static void keepDrawn(MdTg2* g) {
  Md* md = g->md;
  bool screen = (md->vdp.reg[12] & 0x01) == 0 && (md->vdp.reg[1] & 0x40) != 0;
  g->drawable = screen && md->cpu.pc >= kRaceLoop && md->cpu.pc < kRaceLoopEnd;
  g->undrawn = g->drawable;
  if(g->drawable) {
    md_draw_keep(g->draw, md);
    g->raceLeft = 30;
    g->raceLoop = ramWord(md, kPaused) == 0;
  } else {
    // Smooth motion turned on halfway through one of the 68000's own pictures: the last one
    // stays until it is done.
    md_draw_forget(g->draw);
    if(!screen) g->raceLeft = 0;
    g->raceLoop = false;
  }
  if(g->raceLeft == 0) g->picture = false;
  md->wide.race = g->drawable || (g->picture && g->raceLeft > 0);
}

void md_tg2_run_frame(MdTg2* g) {
  Md* md = g->md;
  applyLanguage(g);
  bool drawn = runsDrawn(g, (md->vdp.reg[12] & 0x01) == 0);
  if(drawn != g->drawn) forget(g);
  g->drawn = drawn;
  if(drawn && g->since > 0) md_lockstep_set_since(g->native, md, g->since - 1);
  g->since = 0;
  applyWide(g);
  // The game runs as it is, wide or not. The race (its object loop, in H32) turns the wide
  // picture on; it stays on through a pause and goes when the screen goes back to H40.
  bool h32 = (md->vdp.reg[12] & 0x01) == 0;
  bool enhanced = g->wideMargin > 0 || g->fullHeight || g->smooth;
  if(!h32 || !enhanced) g->raceLeft = 0;
  else if(g->raceLeft > 0 && ramWord(md, kPaused) == 0) g->raceLeft--;
  // Smooth motion: in a race the 68000 runs twice as fast. The game moves everything by the
  // frames gone by and builds its next picture as soon as one is done, so it then draws
  // every frame instead of every second or third (about 22 a second). Only once the race
  // has been on for a second: faster through the race's first frames (its setup), the game
  // keeps the screen black for some 13 seconds.
  g->raceFrames = g->raceLeft > 0 ? g->raceFrames + 1 : 0;
  // (In a race for two. For one, its C routines take no time, and the pictures in between are
  // drawn from what they leave: the race stays the console's.)
  md->overclock = g->smooth && !drawn && g->raceFrames > 60 ? 2 : 1;
  // (A race for two with neither keeps the game's own picture.)
  md->wide.race = g->raceLeft > 0 && !drawn && (g->wideMargin > 0 || g->fullHeight || !md->wide.two);
  md->wide.extras = (const uint16_t (*)[4]) g->extraShown;
  md->wide.extraCount = g->extraShownCount;
  // (Always in H32: the race's object loop says when a race is on, for the app's aids.)
  g->h32 = h32;
  md->stepHook = h32 || g->port ? onStep : NULL;
  bool inC = drawn || (g->port && md_lockstep_mode(g->port) == MD_PORT_NATIVE);
  md_port_pad = inC ? g->pad : NULL;
  g->raceLoop = false;
  md->lineHook = onLine;
  md->lineCtx = g;
  md->stepCtx = g;
  md->dmaHook = onDma;
  md->dmaCtx = g;
  md_runFrame(md);
  md->stepHook = NULL;
  md_port_pad = NULL;
  if(drawn) keepDrawn(g);
  else g->picture = md->wide.race && (g->wideMargin > 0 || g->fullHeight);
  // A frame of a race (the attract demo's too: nothing found yet tells them apart).
  if(g->raceLoop) g->raceUpdates++;
  // The championship's checkpoint: the menu after a race's results and standings is on
  // (called at $01E56C, after $02147E's results; its return address is on the stack).
  bool after = false;
  for(uint32_t a = md->cpu.a[7] & 0xFFFFFE; a >= 0xFF0000 && a < 0xFFFFFC && !after; a += 2)
    after = ramLong(md, a & 0xFFFF) == kAfterRaceMenu;
  // The same menu opens a new season: only once some driver has points (20 words, 6 bytes
  // apart, at $FF21A4).
  bool points = false;
  for(int k = 0; k < 20 && !points; k++) points = ramWord(md, kPoints + 6 * k) != 0;
  // Half a second in: the button that closed the standings is let go by then.
  g->afterRace = after ? g->afterRace + 1 : 0;
  if(g->afterRace == 30 && points) g->checkpoint = true;
  if(md->wide.race && !drawn) findFills(g);
  pullAudio(g);
  int song = 0;
  if(g->withMusic && effectsDriverIn(g)) song = kRaceSongs[ramWord(g->md, kRaceIndex) & 3];
  if(song != g->song) {
    md_music_play(g->extra, song);
    g->song = song;
  }
  md_music_pause(g->extra, song != 0 && ramWord(g->md, kPaused) != 0);
}

const uint32_t* md_tg2_pixels(const MdTg2* g, int* width) {
  if(width) *width = (g->md->vdp.reg[12] & 0x01) ? 320 : 256;
  return g->pixels;
}

static int16_t clip(float v) {
  return (int16_t) (v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
}

void md_tg2_get_samples(MdTg2* g, int16_t* stereo, int frames, int rate) {
  // Linear resampling, the step nudged by up to half a percent to keep about two host frames
  // of sound waiting: the game's 59.92 Hz and the host's frame rate never quite agree.
  double step = MD_AUDIO_RATE / rate;
  double target = 2.0 * MD_AUDIO_RATE / 60.0;
  double drift = (g->fifoLen - g->pos - frames * step - target) / target;
  if(drift > 1) drift = 1;
  if(drift < -1) drift = -1;
  step *= 1.0 + 0.005 * drift;
  for(int i = 0; i < frames; i++) {
    int j = (int) g->pos;
    if(j + 1 >= g->fifoLen) {  // ran dry: hold the last sample
      int k = g->fifoLen > 0 ? g->fifoLen - 1 : -1;
      stereo[2 * i] = k >= 0 ? clip(g->fifo[2 * k] * GAME_GAIN) : 0;
      stereo[2 * i + 1] = k >= 0 ? clip(g->fifo[2 * k + 1] * GAME_GAIN) : 0;
      continue;
    }
    float t = (float) (g->pos - j);
    const int16_t* s = g->fifo + 2 * j;
    stereo[2 * i] = clip((s[0] + (s[2] - s[0]) * t) * GAME_GAIN);
    stereo[2 * i + 1] = clip((s[1] + (s[3] - s[1]) * t) * GAME_GAIN);
    g->pos += step;
  }
  int used = (int) g->pos;
  if(used > g->fifoLen) used = g->fifoLen;
  memmove(g->fifo, g->fifo + 2 * used, (size_t) (g->fifoLen - used) * 2 * sizeof(int16_t));
  g->fifoLen -= used;
  g->pos -= used;
  if(g->fifoLen > (int) (target * 4)) {  // far behind (a pause of the host): catch up
    int drop = g->fifoLen - (int) target;
    memmove(g->fifo, g->fifo + 2 * drop, (size_t) (g->fifoLen - drop) * 2 * sizeof(int16_t));
    g->fifoLen -= drop;
    g->pos = 0;
  }
  // Always run, silent or not: its driver starts up the first time it runs and clears its
  // variables then, a song asked for before that included.
  md_music_mix(g->extra, stereo, frames, rate, MUSIC_GAIN, 1.0f);
}

void md_tg2_set_music_with_effects(MdTg2* g, bool on) {
  g->withMusic = on;
}

int md_tg2_extra_song(const MdTg2* g) {
  return g->song;
}

// A state: the machine, then the extra music, then the song, then (smooth motion) how long ago
// the race's last picture was begun.
int md_tg2_save_state(const MdTg2* g, uint8_t* data) {
  int a = md_save_state(g->md, NULL), b = md_music_save(g->extra, NULL);
  if(data) {
    md_save_state(g->md, data);
    md_music_save(g->extra, data + a);
    memcpy(data + a + b, &g->song, sizeof g->song);
    int since = md_lockstep_since(g->drawn ? g->native : NULL, g->md);
    memcpy(data + a + b + sizeof g->song, &since, sizeof since);
  }
  return a + b + (int) (sizeof g->song + sizeof(int));
}

bool md_tg2_load_state(MdTg2* g, const uint8_t* data, int size) {
  int a = md_save_state(g->md, NULL), b = md_music_save(g->extra, NULL);
  // A state from before the machine's overclock is that much shorter (md_load_state).
  int older = (int) (sizeof(Md) - offsetof(Md, overclock));
  // ... and one from before the line's fraction and the refresh, shorter by those.
  int noRefresh = (int) (sizeof(Md) - offsetof(Md, lineFrac));
  int since = md_port_pace;
  if(size == a + b + (int) (sizeof g->song + sizeof since)) {
    size -= (int) sizeof since;
    memcpy(&since, data + size, sizeof since);
  }
  // ... and all those, from before the last picture's time.
  if(size == a - older + b + (int) sizeof g->song) a -= older;
  else if(size == a - noRefresh + b + (int) sizeof g->song) a -= noRefresh;
  else if(size != a + b + (int) sizeof g->song) return false;
  if(!md_load_state(g->md, data, a) || !md_music_load(g->extra, data + a, b)) return false;
  memcpy(&g->song, data + a + b, sizeof g->song);
  g->fifoLen = 0;
  g->pos = 0;
  g->extraShownCount = 0;
  g->extraBuilding = false;
  g->road[0].valid = g->road[1].valid = false;
  forget(g);
  g->since = since + 1;   // 0: none
  findFills(g);
  return true;
}

const uint8_t* md_tg2_ram(const MdTg2* g) {
  return g->md->ram;
}
