// Top Gear 3000: sending race objects to the DSP-4 chip (bank $02) and collecting the
// sprite pieces it sends back.
//
// The DSP-4 projects each object (a car, a roadside sign) for the view: the CPU writes the
// object's position and its shape (a list of pieces from the ROM), and the chip answers with
// the screen position and tile of each piece that shows, two words at a time, which are
// collected in the sprite buffer at $1574. The chip's data register is $8000 and its status
// register $C000 in the data bank the callers set ($30-$3F).

#include "../port/port.h"
#include "dsp4.h"
#include "ppu.h"

static uint16_t dp(const TgRegs* r, uint8_t o) { return ram16((uint16_t) (r->d + o)); }
static void dp_set(const TgRegs* r, uint8_t o, uint16_t v) { ram16_set((uint16_t) (r->d + o), v); }

static uint32_t g_dr;  // the chip's data register in the caller's data bank

static void dsp_put(uint16_t v) { tg_bus_write16(g_dr, v); }
static uint16_t dsp_get(void) { return (uint16_t) (tg_bus_read8(g_dr) | tg_bus_read8(g_dr + 1) << 8); }
// The original waits for the chip's request bit (status bit 15) before reading.
static void dsp_wait(void) {
  while(!(tg_bus_read8(g_dr + 0x4001) & 0x80)) {}
}

// Writes a word to the sprite buffer through the data bank (low RAM).
static void buf_set(uint8_t db, uint16_t y, uint16_t v) { tg_bus_write16((uint32_t) db << 16 | (uint16_t) (0x1574 + y), v); }

// Widescreen: the pieces of each object get one value in the PPU's ground table, which
// marks them as an object's rather than the HUD's. The PPU draws higher values in front, so
// they count down the list, which the game sends nearest first: the list's own order.
// High frame rate: they also get the object's identity (tg3_obj_ident, set by the sender:
// 0 for none) and its first piece's place, for the PPU to move them between pictures.
int tg3_obj_order;
uint16_t tg3_obj_ident;
bool tg3_obj_ghost;  // the ghost car's pieces: drawn see-through (scenery_loop.c)
bool tg3_obj_lifted;  // the object floats above the next one sent, its shadow (scenery.c)
static bool g_flat;  // the object lies flat on the road (Tg3SendObjectFlat)
static uint16_t g_first, g_anchor;
static bool g_anchored;
static void piece_line(uint16_t y, uint16_t pos) {
  (void) y;
  if(!g_anchored) g_anchor = pos, g_anchored = true;
}
// Widescreen: the pieces past the 128th of each sprite list, which the PPU shows after the
// list's own (ppu.h PpuObjExtra). While a pass of the race's objects goes on (scenery_loop.c)
// and the chip is roomy, a full buffer goes on into the list's extras instead of ending the
// pass; g_extra is that list once its buffer is full.
PpuObjExtra tg3_obj_extra[PPU_EXTRA_LISTS];
static PpuObjExtra* g_extraList;  // the pass's list, when it may have extras
static PpuObjExtra* g_extra;
static uint16_t g_xfirst;  // the object's first extra entry

void tg3_extra_pass(uint16_t limit, bool on) {
  g_extra = NULL;
  g_extraList = NULL;
  uint16_t k = (uint16_t) ((limit - 0x200) / 0x220);
  if(k >= PPU_EXTRA_LISTS) return;
  PpuObjExtra* e = &tg3_obj_extra[k];
  e->n = 0;
  e->at = (uint16_t) (0x1576 + limit - 0x200);
  if(on) g_extraList = e;
}

void tg3_extra_pass_end(void) {
  g_extra = NULL;
  g_extraList = NULL;
}

bool tg3_extra_on(void) { return g_extra != NULL; }

bool tg3_extra_begin(void) {
  if(g_extraList == NULL || !dsp4_roomy) return false;
  g_extra = g_extraList;
  return true;
}

bool tg3_extra_piece(uint16_t pos, uint16_t tile) {
  PpuObjExtra* e = g_extra;
  if(e->n >= PPU_EXTRA_OBJS) return false;
  // The chip's high table holds the buffer's 128 sprites, so its k-th sprite past them is
  // this list's k-th extra one (it may have placed it already, running on ahead).
  int k = e->n++, h = k;
  e->oam[k * 2] = pos;
  e->oam[k * 2 + 1] = tile;
  e->high[k] = h < dsp4_extras && h < DSP4_EXTRA ? dsp4_extraHigh[h] : 0;
  e->ground[k] = -32768;  // PPU_NO_GROUND, until object_lines
  e->flag[k] = 0;
  e->ident[k] = 0;
  e->anchorX[k] = e->anchorY[k] = 0;
  return e->n < PPU_EXTRA_OBJS;
}

static void object_lines(uint16_t end) {
  uint16_t ident = tg3_obj_ident;
  tg3_obj_ident = 0;
  uint16_t xn = g_extra ? g_extra->n : 0;
  if(end == g_first && xn == g_xfirst) return;
  uint8_t flags = (uint8_t) ((tg3_obj_ghost ? 1 : 0) | (g_flat ? 8 : 0) | (tg3_obj_lifted ? 16 : 0));  // PPU_OBJ_GHOST, _FLAT, _LIFTED
  for(uint16_t y = g_first; y != end && y < TG3_LISTS; y = (uint16_t) (y + 4)) {
    uint16_t a = (0x1576 + y) & 0x1FFF;
    tg_port_obj_grounds[a] = (int16_t) tg3_obj_order;
    tg_port_obj_idents[a] = ident;
    tg_port_obj_ax[a] = (int16_t) (g_anchor & 0xFF);
    tg_port_obj_ay[a] = (int16_t) (g_anchor >> 8);
    tg_port_obj_flags[a] = flags;
  }
  for(uint16_t k = g_xfirst; k < xn; k++) {
    g_extra->ground[k] = (int16_t) tg3_obj_order;
    g_extra->ident[k] = ident;
    g_extra->anchorX[k] = (int16_t) (g_anchor & 0xFF);
    g_extra->anchorY[k] = (int16_t) (g_anchor >> 8);
    g_extra->flag[k] = flags;
  }
  tg3_obj_order--;
}

// One run of the shape list: each entry (three words) is sent, and the pieces the chip
// answers with are collected until it sends 0. A zero entry ends the run. Returns false
// when the buffer filled up (at the limit in $1A; widescreen: and the extra entries after
// it): the rest of the answer is read and dropped.
static bool send_run(TgRegs* r, uint32_t list, uint16_t* x, uint16_t* y) {
  uint16_t w = tg_read16(list + *x);
  dsp_put(w);
  while(w != 0) {
    dsp_put(tg_read16(list + (uint16_t) (*x + 2)));
    dsp_put(tg_read16(list + (uint16_t) (*x + 4)));
    dsp_wait();
    while(dsp_get() != 0) {
      if(g_extra) {
        uint16_t pos = dsp_get();
        piece_line(*y, pos);
        if(!tg3_extra_piece(pos, dsp_get())) return false;
        dsp_wait();
        continue;
      }
      *y = (uint16_t) (*y + 2);
      uint16_t pos = dsp_get();
      buf_set(r->db, *y, pos);
      piece_line(*y, pos);
      *y = (uint16_t) (*y + 2);
      buf_set(r->db, *y, dsp_get());
      if(*y == dp(r, 0x1A) && !tg3_extra_begin()) return false;
      dsp_wait();
    }
    r->v = *x < 0x8000 && (uint16_t) (*x + 6) >= 0x8000;  // TXA; CLC; ADC #6
    *x = (uint16_t) (*x + 6);
    w = tg_read16(list + *x);
    dsp_put(w);
  }
  return true;
}

// Drains what the chip still has to say after the buffer filled.
static void drain(void) {
  for(;;) {
    dsp_wait();
    if(dsp_get() == 0) return;
    dsp_get();
    dsp_get();
  }
}

// The two runs of a shape (the near pieces, then the far ones), from the list at
// list + X; the pieces go after Y ($84) in the buffer. Carry set: the buffer is full.
static void send_shape(TgRegs* r, uint32_t list) {
  g_dr = (uint32_t) r->db << 16 | 0x8000;
  uint16_t x = r->x, y = dp(r, 0x84);
  g_first = y;
  g_xfirst = g_extra ? g_extra->n : 0;
  g_anchored = false;
  if(!send_run(r, list, &x, &y)) {
    drain();
    dsp_put(0);
    dsp_put(0);
    r->c = true;
  } else {
    x = (uint16_t) (x + 2);
    if(!send_run(r, list, &x, &y)) {
      drain();
      dsp_put(0);
      r->c = true;
    } else {
      r->c = false;
    }
  }
  dp_set(r, 0x84, y);
  if(tg_port_wide_margin || tg_port_interp || tg_port_ghost || tg_port_solo_view || tg_port_smooth_hills) object_lines(y);
  else tg3_obj_ident = 0;
  r->x = x;
  r->y = y;
  r->a = 0;
  r->n = false;
  r->z = true;
}

// $02:DDBF: a shape from the list in bank $7F (X: its offset there).
void Tg3SendShapeRam(TgRegs* r) { send_shape(r, 0x7F0000); }

// $02:DEA8: the same for a shape from the ROM (bank $86).
void Tg3SendShapeRom(TgRegs* r) { send_shape(r, 0x860000); }

// The identities given in this picture so far (send_object).
static struct { uint16_t used[96]; int usedCount, lastOrder; } g_ids = { {0}, 0, -1 }, g_idsKept;

// One player's view of a 2-player race (solo_view.c) runs the scenery again for that
// player's 1-player view, on a copy of the game's state: what the passes here keep goes
// back afterwards.
void tg3_obj_keep(bool restore) {
  static int order;
  static uint16_t ident;
  static bool ghost, lifted;
  if(restore) {
    g_ids = g_idsKept;
    tg3_obj_order = order;
    tg3_obj_ident = ident;
    tg3_obj_ghost = ghost;
    tg3_obj_lifted = lifted;
    return;
  }
  g_idsKept = g_ids;
  order = tg3_obj_order;
  ident = tg3_obj_ident;
  ghost = tg3_obj_ghost;
  lifted = tg3_obj_lifted;
}

// An object: four words from its slot ($14) in the tables at $7E:35EC-39EC, the view
// offsets ($20, $22), its flags, then its shape (frame $24's entry, through the object's
// model table).
static void send_object(TgRegs* r, uint32_t t0, uint32_t t1, uint32_t t2, uint32_t t3, uint16_t flags) {
  uint16_t x = dp(r, 0x14);
  g_dr = (uint32_t) r->db << 16 | 0x8000;
  dsp_put(tg_read16(t0 + x));
  dsp_put(tg_read16(t1 + x));
  dsp_put(tg_read16(t2 + x));
  dsp_put(tg_read16(t3 + x));
  dsp_put(dp(r, 0x20));
  dsp_put(dp(r, 0x22));
  dsp_put(flags);
  uint16_t frame = dp(r, 0x24);
  uint16_t base = tg_read16(0x7E6591 + tg_read16(0x860000 + frame));
  tg_push16(base);
  uint16_t model = tg_read16(0x848000 + tg_read16(0x7E39EC + x));
  uint16_t i = (uint16_t) (model + frame);
  base = tg_pull16();
  r->c = false;
  r->x = adc16(r, base, tg_read16(0x860002 + i));
  // A piece of scenery: its record in the track's list and its side offset. Two objects of
  // a picture can come to the same (a tree on each side of the road), and the PPU would take
  // them for one, its pieces spread across the road, and move them by that: the trees jumped
  // about and bits of them flew. The second gets its own, the same in each picture (they
  // come in the same order).
  if(tg3_obj_order > g_ids.lastOrder) g_ids.usedCount = 0;  // a new picture (the order counts down)
  g_ids.lastOrder = tg3_obj_order;
  uint16_t key = (uint16_t) ((dp(r, 0x1C) * 31u + dp(r, 0x20)) & 0x7FFF);
  unsigned same = 0;
  for(int i = 0; i < g_ids.usedCount; i++) same += g_ids.used[i] == key;
  if(g_ids.usedCount < 96) g_ids.used[g_ids.usedCount++] = key;
  tg3_obj_ident = (uint16_t) (0x8000 | ((key + same * 0x2E5Bu) & 0x7FFF));
  send_shape(r, 0x7F0000);
}

// $02:D934: an object standing on the road.
void Tg3SendObject(TgRegs* r) {
  send_object(r, 0x7E386C, 0x7E38EC, 0x7E35EC, 0x7E37EC, dp(r, 0x26) | dp(r, 0x3A));
}

// $02:CAE5: the same with the first word from $7E:37EC (solo_view.c's pass, scenery_loop.c).
void tg3_send_object_cae5(TgRegs* r) {
  send_object(r, 0x7E37EC, 0x7E38EC, 0x7E35EC, 0x7E37EC, dp(r, 0x26) | dp(r, 0x3A));
}

// $02:D988: the same object flat on the road (flag $1000), placed by the road's own height.
void Tg3SendObjectFlat(TgRegs* r) {
  g_flat = true;
  send_object(r, 0x7E386C, 0x7E38EC, 0x7E366C, 0x7E386C, dp(r, 0x26) | 0x1000);
  g_flat = false;
}
