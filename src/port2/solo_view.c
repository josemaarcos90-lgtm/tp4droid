// Top Gear 2, one player's view of a 2-player race (a network race, "my view"): the view is
// drawn as the 1-player race draws it. Each half of the split screen is the bottom of the
// 1-player view for that player (its rows 4-107 are that view's rows 120-223, the same
// line for line, drawn only half as far ahead); the rows above, and the objects whole, are
// worked out here, for each picture, by the game's own code run on a copy of its state:
// the 1-player road and object pass for that player, and what the 1-player frame's HDMA
// and raster split would write to the PPU on each line. The race itself doesn't change.
#include <stdlib.h>
#include <string.h>
#include "../port/port.h"
#include "snes.h"
#include "ppu.h"

Snes* tg_port_snes(void);
void tg2_solo_road(TgRegs* r, int p);
void tg2_solo_objects(TgRegs* r, int p, bool two);
void tg2_sprite_keep(bool restore);
void tg2_win_keep(bool restore);

#define ROWS 224
#define RING 6
typedef struct {
  bool used;
  uint8_t player;
  uint16_t key[0x100];  // the half's own sprite list (low table), which the PPU gets with the picture
  PpuSoloRow rows[ROWS];
  PpuSoloObjs objs;
} Picture;
static Picture g_ring[RING];
static int g_next;
static uint8_t g_save[0x20000];
static Picture* g_pending;  // made before the frame's own work, told after it (tg2_solo_key)

static uint8_t rd(uint8_t bank, uint16_t adr) { return tg_read8((uint32_t) bank << 16 | adr); }

static void put(uint8_t* n, uint8_t* adr, uint8_t* val, uint8_t a, uint8_t v) {
  if(*n < PPU_SOLO_WRITES) adr[*n] = a, val[*n] = v, (*n)++;
}
static void row(PpuSoloRow* r, uint8_t a, uint8_t v) {
  if(r->writes < PPU_SOLO_WRITES) r->wWide[r->writes] = PPU_SOLO_NO_WIDE, r->wFrom[r->writes] = 0;
  put(&r->writes, r->wAdr, r->wVal, a, v);
}
static void rowFrom(PpuSoloRow* r, uint8_t a, uint8_t bank, uint16_t from) {
  uint8_t v = rd(bank, from), n = r->writes;
  row(r, a, v);
  if(r->writes == n) return;
  r->wFrom[n] = bank == 0x7E ? from : 0;
  // A window edge's wide place, as the pass marked its byte (windows.c): the marks are put
  // back after the pass, so it is kept with the write (ppu.c ppu_wideEdge).
  if(bank == 0x7E && a >= 0x26 && a <= 0x29 && tg_port_win_key[from] == (0x100 | v)) r->wWide[n] = tg_port_win_wide[from];
}
static void start(PpuSoloObjs* o, uint8_t a, uint8_t v) { put(&o->writes, o->wAdr, o->wVal, a, v); }

// The HDMA channels of the 1-player race (race.c race_hdma, nmi.c race_vblank_1p).
typedef struct {
  uint8_t bAdr, mode, bank, indBank;
  uint16_t table;
  // while it runs
  uint16_t at, ind;
  uint8_t count;
  bool transfer, done;
} Channel;
static const uint8_t kLength[8] = {1, 2, 2, 4, 4, 4, 2, 4};
static const uint8_t kOffset[8][4] = {{0}, {0, 1}, {0, 0}, {0, 0, 1, 1}, {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0}, {0, 0, 1, 1}};


// The PPU writes of the channels, line by line, into the rows (a write between lines y - 1
// and y is the row y's): what the SNES's HDMA does with them (lakesnes dma.c).
static void runHdma(Channel* ch, int n, PpuSoloRow* rows) {
  for(int i = 0; i < n; i++) {
    Channel* c = &ch[i];
    c->at = c->table;
    c->count = rd(c->bank, c->at++);
    c->done = c->count == 0;
    c->ind = (uint16_t) (rd(c->bank, c->at) | rd(c->bank, (uint16_t) (c->at + 1)) << 8);
    c->at = (uint16_t) (c->at + 2);
    c->transfer = true;
  }
  for(int y = 0; y < ROWS; y++) {
    int last = 0;
    for(int i = 0; i < n; i++) if(!ch[i].done) last = i;
    for(int i = 0; i < n; i++) {
      Channel* c = &ch[i];
      if(c->done || !c->transfer) continue;
      for(int j = 0; j < kLength[c->mode]; j++) rowFrom(&rows[y], (uint8_t) (c->bAdr + kOffset[c->mode][j]), c->indBank, c->ind++);
    }
    for(int i = 0; i < n; i++) {
      Channel* c = &ch[i];
      if(c->done) continue;
      c->count--;
      c->transfer = c->count & 0x80;
      if((c->count & 0x7f) == 0) {
        c->count = rd(c->bank, c->at++);
        if(c->count == 0 && i == last) {
          c->ind = (uint16_t) (rd(c->bank, c->at++) << 8);
        } else {
          c->ind = (uint16_t) (rd(c->bank, c->at) | rd(c->bank, (uint16_t) (c->at + 1)) << 8);
          c->at = (uint16_t) (c->at + 2);
        }
        c->done = c->count == 0;
        c->transfer = true;
      }
    }
  }
}

// The 1-player frame's registers for player p (0 or 1), from the copy's tables: what the
// vertical blank sets (nmi.c race_vblank_1p), the HDMA of each line, and the dashboard's
// raster split, which sets BGMODE at the horizon.
static void frameWrites(int p, Picture* pic) {
  PpuSoloObjs* o = &pic->objs;
  // The window and colour-math settings from what the object pass saw (window_values).
  uint8_t seen = g_ram[p ? 0x015C : 0x015A];
  uint16_t x = 0x00F0, y = 0x00F0, a = 0xFF08;
  if(seen == 0 || (seen & 0x01)) {
  } else if(seen & 0x06) {
    a = 0xE608;
  } else if(seen & 0x18) {
    y = 0x0000;
    a = 0xE000;
  } else if(seen & 0x20) {
    x = 0x0020;
    y = 0x0002;
    a = 0xE000;
  }
  // What the vertical blank latches for the picture (nmi.c): the scenery band's v ($023A,
  // player 2's $0276) from the road's horizon scroll.
  ram16_set(0x023A, ram16(0x023C));
  ram16_set(0x0276, ram16(0x0278));
  uint16_t view = ram16(0x010C);
  if(view == 1) {
    // The hills' scroll, which the vertical blank takes from the road's ($023E, player 2's $027A).
    ram16_set(0x0142, (uint16_t) (ram16(0x023E) + 0x0034));
    ram16_set(0x0146, (uint16_t) (ram16(0x027A) + 0x0034));
    start(o, 0x23, (uint8_t) x);
    start(o, 0x24, (uint8_t) (x >> 8));
    start(o, 0x25, (uint8_t) y);
    start(o, 0x2A, (uint8_t) (y >> 8));
    start(o, 0x2B, (uint8_t) a);
    start(o, 0x32, (uint8_t) (a >> 8));
    uint16_t c = ram16(p ? 0x011E : 0x011A);
    start(o, 0x21, 0x1D);
    start(o, 0x22, (uint8_t) c);
    start(o, 0x22, (uint8_t) (c >> 8));
  }
  // The dashboard's line, from where the horizon is (as for its two halves, nmi.c view_line).
  uint16_t line = (uint16_t) (0x00E0 - ram16(p ? 0x0282 : 0x0280)), m = 0x2101;
  if(line & 0x8000) line = 0x0070, m = 0x2121;
  else if(line >= 0x00E0) line = 0x0070, m = 0x0101;
  m |= ram16(0x012C);
  start(o, 0x05, (uint8_t) m);
  if(line < ROWS) row(&pic->rows[line], 0x05, (uint8_t) (m >> 8));
  Channel ch[7];
  memset(ch, 0, sizeof(ch));
  ch[0] = (Channel) {0x0F, 3, 0x7E, 0x7E, ram16(0x028E)};
  for(int i = 1; i < 5; i++) ch[i] = (Channel) {0x21, 3, 0x7E, (uint8_t) (i == 1 ? 0x7E : 0x8C + i - 1), ram16(0x028C)};
  ch[5] = (Channel) {0x26, 4, 0x87, 0x87, 0xF5FA};
  ch[6] = (Channel) {0x11, 3, 0x87, 0x87, 0xF5FA};
  switch(view) {
    case 1:
      ch[5].bank = ch[5].indBank = ch[6].bank = ch[6].indBank = 0x7E;
      ch[5].table = ram16(0x049A);
      ch[6].table = ram16(0x04C4);
      break;
    case 4:
    case 5:
      ch[5].table = 0xF5FB;
      ch[6].table = 0xF637;
      break;
    case 6:
      ch[6].table = 0xF637;
      break;
    default:
      ch[6].bank = ch[6].indBank = 0x7E;
      ch[6].table = ram16(0x028E);
      break;
  }
  runHdma(ch, 7, pic->rows);
  for(int k = 0; k < ROWS; k++) pic->rows[k].used = true;
}

extern uint8_t tg2_solo_drawn[0x2000];
extern bool tg2_solo_marking;

// The player's sprite list after the pass. The entries the objects didn't write are the
// HUD's (the map's marks, the car), placed for the player's half: they move up with the
// HUD's rows (by `up`).
static void listObjects(uint16_t list, PpuSoloObjs* o, int up) {
  for(int i = 0; i < 128; i++) {
    uint16_t a = (uint16_t) (list + 4 * i);
    o->oam[2 * i] = ram16(a);
    int y = o->oam[2 * i] >> 8;
    if(up && !tg2_solo_drawn[a & 0x1FFF] && y < 224) o->oam[2 * i] = (uint16_t) ((o->oam[2 * i] & 0xFF) | ((y - up) & 0xFF) << 8);
    o->oam[2 * i + 1] = ram16((uint16_t) (a + 2));
    o->objGround[i] = tg_port_obj_grounds[a & 0x1FFF];
    o->objFlag[i] = tg_port_obj_flags[a & 0x1FFF];
    o->objIdent[i] = tg_port_obj_idents[a & 0x1FFF];
    o->objAnchorX[i] = tg_port_obj_ax[a & 0x1FFF];
    o->objAnchorY[i] = tg_port_obj_ay[a & 0x1FFF];
  }
  memcpy(o->highOam, g_ram + (uint16_t) (list + 0x200), 0x20);
  for(int i = 128; i < PPU_OBJS; i++) o->oam[2 * i] = 0xE0E0, o->objGround[i] = -32768;  // PPU_NO_GROUND
  o->objExtras = 0;
}

static uint16_t listOf(int p) {
  bool hi = (ram16(0x0124) & 0x8000) != 0;
  return p ? (hi ? 0x17F0 : 0x13F0) : (hi ? 0x0FF0 : 0x0BF0);
}

// Before a frame's object work (port2/objects.c): the 1-player view of player p (0 or 1) for
// that picture, made on a copy of the state, from the state the frame's own work starts
// from. two: the race is a 2-player one (else a 1-player race, for TG_SOLO_CHECK).
void tg2_solo_pass(TgRegs* r, int p, bool two) {
  Snes* s = tg_port_snes();
  if(s == NULL || (p != 0 && p != 1)) return;
  Picture* pic = &g_ring[g_next];
  g_next = (g_next + 1) % RING;
  memset(pic, 0, sizeof(*pic));
  pic->player = (uint8_t) (p + 1);
  uint16_t list = listOf(p);
  memcpy(g_save, g_ram, sizeof(g_save));
  int16_t m7[2] = {s->ppu->m7matrix[0], s->ppu->m7matrix[1]};
  uint8_t m7prev = s->ppu->m7prev, mulA = s->multiplyA;
  uint16_t mul = s->multiplyResult, divA = s->divideA, div = s->divideResult;
  tg2_sprite_keep(false);
  tg2_win_keep(false);
  TgRegs q = *r;
  tg2_solo_road(&q, p);
  memset(tg2_solo_drawn, 0, sizeof(tg2_solo_drawn));
  tg2_solo_marking = true;
  tg2_solo_objects(&q, p, two);
  tg2_solo_marking = false;
  frameWrites(p, pic);
  listObjects(list, &pic->objs, p ? 112 : 0);  // VIEW_STEP (ppu_full.c)
  memcpy(g_ram, g_save, sizeof(g_save));
  tg2_win_keep(true);
  tg2_sprite_keep(true);
  s->ppu->m7matrix[0] = m7[0], s->ppu->m7matrix[1] = m7[1], s->ppu->m7prev = m7prev;
  s->multiplyA = mulA, s->multiplyResult = mul, s->divideA = divA, s->divideResult = div;
  g_pending = pic;
}

// After the frame's own work (objects.c): the picture is told by the list the frame made
// for the player's half.
void tg2_solo_key(void) {
  Picture* pic = g_pending;
  if(pic == NULL) return;
  g_pending = NULL;
  uint16_t list = listOf(pic->player - 1);
  for(int i = 0; i < 0x100; i++) pic->key[i] = ram16((uint16_t) (list + 2 * i));
  pic->used = true;
}

// Whether the picture's half list is this OAM: every entry's place, and the rest of those on
// the screen (the game changes hidden ones' tiles later in the frame).
static bool sameList(const Picture* p, const uint16_t* oam) {
  for(int i = 0; i < 128; i++) {
    if(p->key[2 * i] != oam[2 * i]) return false;
    if((oam[2 * i] >> 8) < 224 && p->key[2 * i + 1] != oam[2 * i + 1]) return false;
  }
  return true;
}

// The PPU's soloRows: the rows and sprites of the picture on show, told by the half's OAM.
bool tg2_solo_rows(const uint16_t* half, const uint16_t* oam, int player, PpuSoloRow* rows, PpuSoloObjs* objs) {
  (void) half;
  for(int k = 1; k <= RING; k++) {
    const Picture* p = &g_ring[(g_next - k + RING) % RING];
    if(!p->used || p->player != player || !sameList(p, oam)) continue;
    memcpy(rows, p->rows, sizeof(p->rows));
    // The scenery band's h, which the HDMA reads as the picture is drawn: the car's turning
    // moves it on after the picture's work.
    for(int y = 0; y < ROWS; y++) {
      for(int k = 0; k < rows[y].writes; k++) {
        uint16_t a = rows[y].wFrom[k];
        if(a == 0x0238 || a == 0x0239 || a == 0x0274 || a == 0x0275) rows[y].wVal[k] = g_ram[a];
      }
    }
    memcpy(objs, &p->objs, sizeof(*objs));
    return true;
  }
  return false;
}

// TG_SOLO_CHECK (a test, tools/tg2_solo_view.py): in a 1-player race, the pass is made for
// each picture and the PPU checks it against what the game draws (ppu_full.c soloCheck).
bool tg2_solo_checking(void) {
  static int on = -1;
  if(on < 0) on = getenv("TG_SOLO_CHECK") != NULL;
  return on;
}

void tg2_solo_forget(void) {
  for(int i = 0; i < RING; i++) g_ring[i].used = false;
  g_pending = NULL;
}
