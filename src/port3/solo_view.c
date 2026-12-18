// Top Gear 3000, one player's view of a 2-player race (a network race, "my view"): the view
// is drawn as the 1-player race draws it. The two halves of the split screen have the same
// perspective as the 1-player view, 112 lines lower, so their rows are the 1-player view's
// bottom 104; the rows above (the road over a hill, the hills, the sky) are worked out here,
// for each picture, by the game's own code run on a copy of its state: the 1-player road,
// HDMA tables and raster splits for that player. The race itself doesn't change.
#include <stdlib.h>
#include <string.h>
#include "../port/port.h"
#include "snes.h"
#include "cart.h"
#include "dsp4.h"
#include "ppu.h"

Snes* tg_port_snes(void);
void tg3_solo_scenery(TgRegs* r, int player);
void tg3_solo_finish(TgRegs* r, int player);
void tg3_obj_keep(bool restore);
extern int tg3_obj_order;
extern bool tg3_solo_passing;
extern PpuObjExtra tg3_obj_extra[PPU_EXTRA_LISTS];
void tg3_solo_road(TgRegs* r, int player);
void tg3_solo_hdma(TgRegs* r, int player);
void tg3_solo_splits(TgRegs* r, int player);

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
// What the object passes leave for the PPU (by low RAM address of a sprite list's entry),
// kept while the copy runs.
static struct {
  int16_t grounds[TG3_LISTS], ax[TG3_LISTS], ay[TG3_LISTS];
  uint16_t idents[TG3_LISTS];
  uint8_t flags[TG3_LISTS];
  PpuObjExtra extra[PPU_EXTRA_LISTS];
  uint8_t extraHigh[DSP4_EXTRA];
  int extras;
  bool roomy;
} g_objSave;

static void keepObjects(bool restore) {
  tg3_obj_keep(restore);
#define KEEP(a, b) if(restore) memcpy(a, b, sizeof(b)); else memcpy(b, a, sizeof(b))
  KEEP(tg_port_obj_grounds + 0x1576, g_objSave.grounds);
  KEEP(tg_port_obj_ax + 0x1576, g_objSave.ax);
  KEEP(tg_port_obj_ay + 0x1576, g_objSave.ay);
  KEEP(tg_port_obj_idents + 0x1576, g_objSave.idents);
  KEEP(tg_port_obj_flags + 0x1576, g_objSave.flags);
  KEEP(tg3_obj_extra, g_objSave.extra);
  KEEP(dsp4_extraHigh, g_objSave.extraHigh);
#undef KEEP
  if(restore) dsp4_extras = g_objSave.extras, dsp4_roomy = g_objSave.roomy;
  else g_objSave.extras = dsp4_extras, g_objSave.roomy = dsp4_roomy;
}

// The player's sprite list as the PPU would take it when it is sent to OAM (ppu_tagObj,
// ppu_loadExtras).
static void listObjects(uint16_t list, PpuSoloObjs* o) {
  memset(o, 0, sizeof(*o));
  for(int i = 0; i < 128; i++) {
    uint16_t a = (uint16_t) (list + 4 * i);
    o->oam[2 * i] = ram16(a);
    o->oam[2 * i + 1] = ram16((uint16_t) (a + 2));
    o->objGround[i] = tg_port_obj_grounds[a];
    o->objFlag[i] = tg_port_obj_flags[a];
    o->objIdent[i] = tg_port_obj_idents[a];
    o->objAnchorX[i] = tg_port_obj_ax[a];
    o->objAnchorY[i] = tg_port_obj_ay[a];
  }
  memcpy(o->highOam, g_ram + list + 0x200, 0x20);
  for(int i = 128; i < PPU_OBJS; i++) o->oam[2 * i] = 0xE0E0, o->objGround[i] = -32768;  // PPU_NO_GROUND
  const PpuObjExtra* e = NULL;
  for(int k = 0; k < PPU_EXTRA_LISTS; k++) if(tg3_obj_extra[k].at == list && tg3_obj_extra[k].n) e = &tg3_obj_extra[k];
  int n = e ? (e->n < PPU_EXTRA_OBJS ? e->n : PPU_EXTRA_OBJS) : 0;
  for(int k = 0; k < n; k++) {
    int i = 128 + k;
    o->oam[i * 2] = e->oam[k * 2];
    o->oam[i * 2 + 1] = e->oam[k * 2 + 1];
    o->highOam[i >> 2] |= (uint8_t) ((e->high[k] & 3) << ((i & 3) * 2));
    o->objGround[i] = e->ground[k];
    o->objFlag[i] = e->flag[k];
    o->objIdent[i] = e->ident[k];
    o->objAnchorX[i] = e->anchorX[k];
    o->objAnchorY[i] = e->anchorY[k];
  }
  o->objExtras = (uint8_t) n;
}

// An HDMA table of BG scroll (h, v for each line), indirect, in bank $83: each row's values,
// and whether its h comes from the hills' slots (which the game fills in later each frame).
static void scrollTable(uint16_t adr, int layer, PpuSoloRow* rows) {
  int line = 0;
  for(int guard = 0; guard < 64 && line < ROWS; guard++) {
    uint8_t c = tg_read8(0x830000 | adr);
    if(c == 0) break;
    uint16_t ind = (uint16_t) (tg_read8(0x830000 | (uint16_t) (adr + 1)) | tg_read8(0x830000 | (uint16_t) (adr + 2)) << 8);
    adr = (uint16_t) (adr + 3);
    int count = c == 0x80 ? 128 : c & 0x7f;
    bool rep = c & 0x80;
    for(int k = 0; k < count && line < ROWS; k++, line++) {
      uint16_t a = rep ? (uint16_t) (ind + k * 4) : ind;
      PpuSoloRow* o = &rows[line];
      o->h[layer] = (uint16_t) (tg_read8(0x830000 | a) | tg_read8(0x830000 | (uint16_t) (a + 1)) << 8);
      o->v[layer] = (uint16_t) (tg_read8(0x830000 | (uint16_t) (a + 2)) | tg_read8(0x830000 | (uint16_t) (a + 3)) << 8);
      if(a >= 0x1536 && a < 0x1576) o->hills |= (uint8_t) (1 << layer);
      o->used = true;
    }
  }
}

// The raster splits ($03:8A26, and $03:8BE3 for the second player): at each split's line,
// the far road's colours (CGRAM $21-$24), the near road's ($31-$34) and BGMODE, from the
// lists MergeSplits made.
static void splits(int player, PpuSoloRow* rows) {
  bool two = player == 2;
  uint16_t at = two ? 0x050E : 0x0486, mask = two ? 0x061E : 0x0596;
  uint16_t fp = ram16(two ? 0x00CA : 0x00C8), np = ram16(two ? 0x00CE : 0x00CC);
  uint16_t mp = two ? (ram16(0x00B6) ? 0x0482 : 0x0484) : (ram16(0x00B4) ? 0x047E : 0x0480);
  uint16_t x = ram16(two ? 0x00C6 : 0x00C0);
  PpuSoloRow b = {0};
  int line = 0;
  for(int guard = 0; guard < 64; guard++) {
    uint8_t y = g_ram[(uint16_t) (at + x)];
    if(y == 0) break;
    for(; line < y && line < ROWS; line++) {
      memcpy(rows[line].farColour, b.farColour, sizeof(b.farColour));
      memcpy(rows[line].nearColour, b.nearColour, sizeof(b.nearColour));
      rows[line].mode = b.mode;
      rows[line].have = b.have;
    }
    uint8_t m = g_ram[(uint16_t) (mask + x)];
    if(m & 0x02) {
      for(int i = 0; i < 4; i++) b.farColour[i] = ram16((uint16_t) (fp + 2 * i));
      fp = (uint16_t) (fp + 8);
      b.have |= PPU_SOLO_FAR;
    }
    if(m & 0x08) {
      for(int i = 0; i < 4; i++) b.nearColour[i] = ram16((uint16_t) (np + 2 * i));
      np = (uint16_t) (np + 8);
      b.have |= PPU_SOLO_NEAR;
    }
    if(m & 0x80) {
      b.mode = g_ram[mp++];
      b.have |= PPU_SOLO_MODE;
    }
    x++;
  }
  for(; line < ROWS; line++) {
    memcpy(rows[line].farColour, b.farColour, sizeof(b.farColour));
    memcpy(rows[line].nearColour, b.nearColour, sizeof(b.nearColour));
    rows[line].mode = b.mode;
    rows[line].have = b.have;
  }
}

// At the end of a picture's work (the top half's SpriteFinish, with 2 players; with 1 the
// only one): the 1-player view's rows for that picture.
void tg3_solo_pass(TgRegs* r, int player) {
  Snes* s = tg_port_snes();
  if(s == NULL || s->cart->dsp4 == NULL) return;
  Picture* p = &g_ring[g_next];
  g_next = (g_next + 1) % RING;
  p->player = (uint8_t) player;
  memset(p->rows, 0, sizeof(p->rows));
  // The player's sprite list this picture (road.c mark_race_frame): the half's, as it goes to
  // OAM, tells the picture on show; the pass below makes it again with the 1-player view.
  uint16_t list = (uint16_t) ((player == 2 ? 0x19B6 : 0x1576) + (ram16((uint16_t) (r->d + 0x8E)) ? TG3_LISTS / 4 : 0));
  for(int i = 0; i < 0x100; i++) p->key[i] = ram16((uint16_t) (list + 2 * i));
  memcpy(g_save, g_ram, sizeof(g_save));
  Dsp4 dsp = *s->cart->dsp4;
  keepObjects(false);
  TgRegs q = *r;
  tg3_solo_road(&q, player);
  tg3_solo_hdma(&q, player);
  tg3_solo_splits(&q, player);
  // The objects, placed by the chip in the 1-player view.
  for(uint16_t a = list; a < list + TG3_LISTS / 4; a++) {
    tg_port_obj_grounds[a] = -32768;  // PPU_NO_GROUND
    tg_port_obj_idents[a] = 0;
    tg_port_obj_flags[a] = 0;
  }
  tg3_obj_order = 0x7000;
  tg3_solo_passing = true;
  tg3_solo_scenery(&q, player);
  tg3_solo_finish(&q, player);
  tg3_solo_passing = false;
  // A list SpriteFinish wouldn't finish (the original would run on through memory): no
  // picture, and the declining mustn't reach the game's own SpriteFinish.
  bool whole = !tg_port_take_declined();
  listObjects(list, &p->objs);
  scrollTable(ram16(0x00D0), 0, p->rows);
  scrollTable(ram16(0x00D2), 1, p->rows);
  splits(player, p->rows);
  memcpy(g_ram, g_save, sizeof(g_save));
  *s->cart->dsp4 = dsp;
  keepObjects(true);
  p->used = whole;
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

// The PPU's soloRows: the rows and sprites of the picture on show, told by the half's OAM,
// else by the half's rows (the 1-player view's rows 116 on: BG1 h, v, BG2 h, v each), which
// are the same but for the DSP-4's rounding: the picture with the most rows the same, then
// within 1, the latest of equals. The hills' h is what the game writes for this player each
// frame ($03:8909), as it is now.
bool tg3_solo_rows(const uint16_t* half, const uint16_t* oam, int player, PpuSoloRow* rows, PpuSoloObjs* objs) {
  const Picture* best = NULL;
  int bestScore = -1;
  for(int k = 1; k <= RING && best == NULL; k++) {
    const Picture* p = &g_ring[(g_next - k + RING) % RING];
    if(p->used && p->player == player && sameList(p, oam)) best = p;
  }
  const Picture* listed = best;
  for(int k = 1; k <= RING && listed == NULL; k++) {
    const Picture* p = &g_ring[(g_next - k + RING) % RING];
    if(!p->used || p->player != player) continue;
    int score = 0, near = 0, n = 0;
    for(int y = 0; y < 104; y++) {
      const PpuSoloRow* r = &p->rows[116 + y];
      if(r->hills) continue;
      n++;
      int worst = 0;
      for(int l = 0; l < 2; l++) {
        int dh = abs((((r->h[l] - half[y * 4 + l * 2]) + 512) & 0x3ff) - 512);
        int dv = abs((((r->v[l] - half[y * 4 + l * 2 + 1]) + 512) & 0x3ff) - 512);
        if(dh > worst) worst = dh;
        if(dv > worst) worst = dv;
      }
      if(worst <= 1) near++;
      if(worst == 0) score++;
    }
    if(near < n - n / 8) continue;
    score = score * 2 + near;
    if(score > bestScore) bestScore = score, best = p;
  }
  if(best == NULL) return false;
  memcpy(rows, best->rows, sizeof(best->rows));
  memcpy(objs, &best->objs, sizeof(*objs));
  uint16_t d = ram16(player == 2 ? 0x00D8 : 0x00D5);
  uint16_t hills[2] = {(uint16_t) (d + 0x3C), (uint16_t) (d + 0x3C)};
  if(ram16(0x1F32) & 0x8000) hills[0] = (uint16_t) (d - (d >> 3));
  for(int y = 0; y < ROWS; y++) {
    for(int l = 0; l < 2; l++) if(rows[y].hills & (1 << l)) rows[y].h[l] = hills[l];
  }
  return true;
}

void tg3_solo_forget(void) {
  for(int i = 0; i < RING; i++) g_ring[i].used = false;
}
