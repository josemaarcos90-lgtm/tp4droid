#include "game.h"
#include "apu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coverage.h"
#include "md/md.h"
#include "md/md_music.h"
#include "md/md_tg2.h"
#include "lockstep.h"
#include "snes.h"
#include "port/port.h"

struct TgGame {
  Snes* snes;
  uint8_t rom[TG_ROM_MAX];
  TgCoverage* coverage;
  FILE* trace;
  TgLockstep* lockstep;
  bool tg2;  // Top Gear 2
  bool tg3;  // Top Gear 3000
  MdMusic* md;  // Top Gear 2 with the Mega Drive game's music (or NULL)
  int mdRate;   // the rate tg_game_get_samples is asked for
  MdTg2* mdg;   // the Mega Drive Top Gear 2: the whole game on our Mega Drive (no SNES then)
};

// What the SNES games' extras read as their RAM while the Mega Drive game runs: nothing.
static const uint8_t kNoWram[0x20000];

TgGame* tg_game_create(const TgRom* rom) {
  TgGame* game = calloc(1, sizeof(TgGame));
  if(game == NULL) return NULL;
  if(rom->game == TG_GAME_MD_TOPGEAR2) {
    game->mdg = md_tg2_create(rom->data, rom->size);
    if(game->mdg == NULL) { free(game); return NULL; }
    // The app sets these only when they change, and they may have been set for another game.
    md_tg2_set_wide(game->mdg, tg_port_wide_margin);
    md_tg2_set_full_height(game->mdg, tg_port_full_view);
    return game;
  }
  game->snes = snes_init();
  snes_setPixelFormat(game->snes, pixelFormatXRGB);
  memcpy(game->rom, rom->data, rom->size);
  tg_rom_size = (uint32_t) rom->size;
  tg_port_select_game(rom->game);
  game->tg2 = rom->game == TG_GAME_TOPGEAR2;
  game->snes->ppu->hudStay = game->tg2;
  bool tg3 = rom->game == TG_GAME_TOPGEAR3000;
  game->snes->ppu->hudLayer = tg3 ? 2 : 0;  // Top Gear 3000's HUD is on BG3
  game->snes->ppu->winEdge = tg3 ? 1 : 0;   // and it borders the screen with its windows
  game->snes->ppu->hudMsgScaled = rom->game == TG_GAME_TOPGEAR;
  game->snes->ppu->hudLeft = tg3 ? 100 : 64;
  game->snes->ppu->hudRight = tg3 ? 152 : 160;
  game->tg3 = tg3;
  if(!snes_loadRom(game->snes, rom->data, (int) rom->size)) {
    tg_game_destroy(game);
    return NULL;
  }
  // Top Gear 3000's DSP-4 chip, done in C: no firmware needed (tg_game_set_dsp_firmware
  // swaps in the chip run from a dump, for comparing the two).
  if(tg3) snes_useDsp4(game->snes);
  return game;
}

bool tg_game_set_dsp_firmware(TgGame* game, const uint8_t* data, size_t size) {
  if(game->mdg) return false;
  return snes_setDspFirmware(game->snes, data, (int) size);
}

void tg_game_destroy(TgGame* game) {
  if(game == NULL) return;
  tg_lockstep_destroy(game->lockstep);
  md_music_free(game->md);
  md_tg2_free(game->mdg);
  if(game->snes) snes_free(game->snes);
  free(game);
}

void tg_game_reset(TgGame* game, bool hard) {
  if(game->mdg) { md_tg2_reset(game->mdg); return; }
  snes_reset(game->snes, hard);
  tg_lockstep_reset(game->lockstep);
}

int tg_game_save_state(TgGame* game, uint8_t* data) {
  if(game->mdg) return md_tg2_save_state(game->mdg, data);
  return snes_saveState(game->snes, data);
}

bool tg_game_load_state(TgGame* game, uint8_t* data, int size) {
  if(game->mdg) return md_tg2_load_state(game->mdg, data, size);
  if(!snes_loadState(game->snes, data, size)) return false;
  tg_lockstep_reset(game->lockstep);
  return true;
}

// The SNES pad on the Mega Drive's by position, as the adapters of the day did: Y B A are
// A B C (B accelerates in both games), and the d-pad and START as they are.
static uint16_t mdButtons(uint32_t b) {
  uint16_t m = 0;
  if(b & TG_BTN_UP) m |= MD_UP;
  if(b & TG_BTN_DOWN) m |= MD_DOWN;
  if(b & TG_BTN_LEFT) m |= MD_LEFT;
  if(b & TG_BTN_RIGHT) m |= MD_RIGHT;
  if(b & TG_BTN_Y) m |= MD_A;
  if(b & TG_BTN_B) m |= MD_B;
  if(b & TG_BTN_A) m |= MD_C;
  if(b & TG_BTN_START) m |= MD_START;
  return m;
}

void tg_game_set_input(TgGame* game, int player, uint32_t buttons) {
  if(game->mdg) {
    md_tg2_set_player_buttons(game->mdg, player, mdButtons(buttons));
    md_tg2_set_player_analog(game->mdg, player, (int) ((buttons & TG_STEER_MASK) >> TG_STEER_SHIFT), (int) ((buttons & TG_GAS_MASK) >> TG_GAS_SHIFT),
                             (int) ((buttons & TG_BRAKE_MASK) >> TG_BRAKE_SHIFT));
    return;
  }
  for(int i = 0; i < 12; i++) snes_setButtonState(game->snes, player, i, (buttons >> i) & 1);
  if(player >= 1 && player <= 2) {
    tg_port_steer_level[player - 1] = (uint8_t) ((buttons & TG_STEER_MASK) >> TG_STEER_SHIFT);
    tg_port_gas_level[player - 1] = (uint8_t) ((buttons & TG_GAS_MASK) >> TG_GAS_SHIFT);
    tg_port_brake_level[player - 1] = (uint8_t) ((buttons & TG_BRAKE_MASK) >> TG_BRAKE_SHIFT);
  }
}

bool tg_game_set_music_keep(TgGame* game, bool on) {
  if(game->mdg) return false;
  if(!game->tg2) on = false;
  snes_setMusicKeep(game->snes, on);
  return on;
}

bool tg_game_set_md_music(TgGame* game, const uint8_t* mdRom, size_t size, int rate) {
  if(game->mdg) {
    // The Mega Drive game itself: music with its race's sound effects, or as it was.
    md_tg2_set_music_with_effects(game->mdg, mdRom != NULL);
    game->mdRate = rate;
    return mdRom != NULL;
  }
  md_music_free(game->md);
  game->md = game->tg2 && mdRom ? md_music_create(mdRom, size) : NULL;
  game->mdRate = rate;
  if(game->md) snes_setMusicKeep(game->snes, false);
  snes_setNoMusic(game->snes, game->md != NULL);
  return game->md != NULL;
}

void tg_game_run_frame(TgGame* game) {
  if(game->mdg) {
    md_tg2_run_frame(game->mdg);
    if(md_tg2_checkpoint(game->mdg)) tg_port_checkpoint_new = true;
    return;
  }
  snes_runFrame(game->snes);
  if(game->snes->dma->quick) game->snes->dma->quick--;
  if(game->md) {
    md_music_play(game->md, tg2_md_song);
    md_music_pause(game->md, tg2_md_paused);
  }
}

void tg_game_get_pixels(TgGame* game, uint8_t* pixels) {
  if(game->mdg) {
    // TG_FB_MD_WIDTH x TG_FB_HEIGHT, pixels doubled both ways, the 224 lines from y=16 as
    // the SNES games' (the picture tg_game_pic_width wide).
    int w = 0;
    const uint32_t* src = md_tg2_pixels(game->mdg, &w);
    uint32_t* out = (uint32_t*) pixels;
    memset(out, 0, (size_t) TG_FB_MD_WIDTH * 16 * 4);
    for(int y = 0; y < MD_TG2_HEIGHT; y++) {
      uint32_t* a = out + (size_t) (16 + 2 * y) * TG_FB_MD_WIDTH;
      const uint32_t* s = src + (size_t) y * MD_TG2_WIDTH;
      for(int x = 0; x < w; x++) a[2 * x] = a[2 * x + 1] = s[x];
      memset(a + 2 * w, 0, (size_t) (TG_FB_MD_WIDTH - 2 * w) * 4);
      memcpy(a + TG_FB_MD_WIDTH, a, (size_t) TG_FB_MD_WIDTH * 4);
    }
    memset(out + (size_t) (16 + 2 * MD_TG2_HEIGHT) * TG_FB_MD_WIDTH, 0, (size_t) TG_FB_MD_WIDTH * (TG_FB_HEIGHT - 16 - 2 * MD_TG2_HEIGHT) * 4);
    return;
  }
  snes_setPixels(game->snes, pixels);
}

void tg_game_get_samples(TgGame* game, int16_t* samples, int count) {
  if(game->mdg) { md_tg2_get_samples(game->mdg, samples, count, game->mdRate ? game->mdRate : 48000); return; }
  snes_setSamples(game->snes, samples, count);
  // The Mega Drive's music is far quieter raw than the SNES game's (about 1000 RMS in a race
  // against 6600): made 7 times louder, with the SNES sound effects and engine at 70%, the
  // music leads a little more than the SNES game's own did.
  if(game->md) md_music_mix(game->md, samples, count, game->mdRate, 7.0f, 0.7f);
}

static uint8_t peek(TgGame* game, uint32_t adr) {
  int32_t off = tg_lorom_offset(adr);
  if(off >= 0) return game->rom[off];
  uint8_t bank = (uint8_t) (adr >> 16);
  if(bank == 0x7e || bank == 0x7f) return game->snes->ram[adr & 0x1ffff];
  if((bank & 0x40) == 0 && (adr & 0xffff) < 0x2000) return game->snes->ram[adr & 0x1fff];
  return 0;
}

static void traceOpcode(void* ctx, Cpu* cpu) {
  TgGame* game = ctx;
  uint32_t adr = ((uint32_t) cpu->k << 16) | cpu->pc;
  uint8_t bytes[4];
  for(int i = 0; i < 4; i++) bytes[i] = peek(game, (adr & 0xff0000) | ((adr + i) & 0xffff));
  if(game->coverage) tg_coverage_on_opcode(game->coverage, adr, bytes, cpu->mf, cpu->xf, cpu->e, cpu->db, cpu->dp);
  if(game->trace) {
    int len = tg_w65816_length(bytes[0], cpu->mf, cpu->xf);
    fprintf(game->trace, "%06X ", adr);
    for(int i = 0; i < 4; i++) fprintf(game->trace, i < len ? "%02X" : "  ", bytes[i]);
    fprintf(game->trace, " A=%04X X=%04X Y=%04X S=%04X D=%04X DB=%02X %c%c V=%d\n", cpu->a, cpu->x, cpu->y,
      cpu->sp, cpu->dp, cpu->db, cpu->mf ? 'm' : 'M', cpu->xf ? 'x' : 'X', game->snes->vPos);
  }
}

static void traceRead(void* ctx, uint32_t adr, uint8_t val) {
  TgGame* game = ctx;
  if(game->lockstep) tg_lockstep_on_read(game->lockstep, adr, val);
  if(game->lockstep && tg_lockstep_in_c(game->lockstep)) return;
  if(game->coverage) tg_coverage_on_read(game->coverage, adr);
}

static void traceWrite(void* ctx, uint32_t adr, uint8_t val) {
  TgGame* game = ctx;
  if(game->lockstep) tg_lockstep_on_write(game->lockstep, adr, val);
  if(game->trace) fprintf(game->trace, "  W %06X=%02X\n", adr, val);
}

static void hdmaWrite(void* ctx, uint8_t adr, uint8_t val) {
  TgGame* game = ctx;
  tg_lockstep_on_hdma_write(game->lockstep, adr, val);
}

static bool portCall(void* ctx, Cpu* cpu) {
  TgGame* game = ctx;
  return tg_lockstep_on_opcode(game->lockstep, cpu);
}

static void updateHooks(TgGame* game) {
  bool any = game->coverage || game->trace;
  game->snes->cpu->traceHook = any ? traceOpcode : NULL;
  game->snes->cpu->traceCtx = game;
  game->snes->readHook = game->coverage || game->lockstep ? traceRead : NULL;
  game->snes->writeHook = game->trace || game->lockstep ? traceWrite : NULL;
  game->snes->readHookCtx = game;
  game->snes->cpu->callHook = game->lockstep ? portCall : NULL;
  game->snes->hdmaWriteHook = game->lockstep ? hdmaWrite : NULL;
  game->snes->cpu->callCtx = game;
}

void tg_game_set_port_mode(TgGame* game, TgPortMode mode) {
  if(game->mdg) return;
  tg_lockstep_destroy(game->lockstep);
  game->lockstep = mode == TG_PORT_OFF ? NULL : tg_lockstep_create(game->snes, game->rom, mode);
  updateHooks(game);
}

int tg_game_port_report(TgGame* game, FILE* f) {
  return game->lockstep ? tg_lockstep_report(game->lockstep, f) : 0;
}

void tg_game_dump_ppu(TgGame* game, const char* path) {
  if(game->mdg) return;
  FILE* f = fopen(path, "wb");
  if(f == NULL) return;
  Ppu* ppu = game->snes->ppu;
  fwrite(ppu->vram, sizeof(ppu->vram), 1, f);
  fwrite(ppu->cgram, sizeof(ppu->cgram), 1, f);
  fwrite(ppu->oam, sizeof(ppu->oam), 1, f);
  fwrite(ppu->highOam, sizeof(ppu->highOam), 1, f);
  fclose(f);
}

static void updateRedraw(TgGame* game) {
  if(game->mdg) return;
  bool on = tg_port_full_view || tg_port_wide_margin > 0 || tg_port_interp;
  tg_port_race_frame = 0;
  game->snes->ppu->objGrounds = on ? tg_port_obj_grounds : NULL;
  game->snes->ppu->raceFrame = on ? &tg_port_race_frame : NULL;
  game->snes->ppu->wideMargin = tg_port_wide_margin;
  // Top Gear 2's tunnels say where their edges are on the wider screen (port2/windows.c).
  bool winWide = game->tg2 && tg_port_wide_margin > 0;
  game->snes->ppu->winWide = winWide ? tg_port_win_wide : NULL;
  game->snes->ppu->winKey = winWide ? tg_port_win_key : NULL;
}

void tg_game_set_full_view(TgGame* game, bool on) {
  tg_port_full_view = on;
  if(game->mdg) { md_tg2_set_full_height(game->mdg, on); return; }
  updateRedraw(game);
}

void tg_game_set_md_portuguese(TgGame* game, bool on) {
  if(game->mdg) md_tg2_set_portuguese(game->mdg, on);
}

void tg_game_set_md_smooth(TgGame* game, bool on) {
  if(game->mdg) md_tg2_set_smooth(game->mdg, on);
}

void tg_game_set_interp(TgGame* game, bool on) {
  if(game->mdg) return;
  Ppu* ppu = game->snes->ppu;
  if(on && !tg_port_interp) for(int i = 0; i < 0x2000; i++) tg_port_line_depth[i] = PPU_NOT_ENTRY;
  tg_port_interp = on;
  ppu->interp = on;
  ppu->objIdents = on ? tg_port_obj_idents : NULL;
  ppu->objAnchorXs = tg_port_obj_ax;
  ppu->objAnchorYs = tg_port_obj_ay;
  ppu->lineDepths = on && !game->tg2 && !game->tg3 ? tg_port_line_depth : NULL;  // Top Gear 2 and 3000: blended by scroll
  ppu->interpSpans = on && game->tg3;  // Top Gear 3000's pictures last two or three frames
  ppu->lineCams = tg_port_line_cam;
  updateRedraw(game);
}

bool tg_game_interp(TgGame* game, float t) { return game->mdg ? md_tg2_between(game->mdg, t) : ppu_interpCompose(game->snes->ppu, t); }

void tg_game_set_tall_road(TgGame* game, bool on) { if(game->snes) game->snes->ppu->roadScale = on ? 2.0f : 0; }
void tg_game_set_hud_layout(TgGame* game, bool mapTop, bool speedBottom) {
  if(game->mdg) return;
  game->snes->ppu->hudMapTop = mapTop;
  game->snes->ppu->hudSpeedBottom = speedBottom;
}

void tg_game_progress(TgGame* game, uint8_t open[3]) {
  if(game->mdg) { open[0] = open[1] = open[2] = 0; return; }
  const uint8_t* ram = game->snes->ram;
  for(int i = 0; i < 3; i++) open[i] = (uint8_t) (ram[0x1F0A + i * 2] & 7);
  // The game marks a country open ($1F0A) only after its first race, but a country is
  // reached as soon as its password shows: the course ($1F06) is then already the new
  // country's first. Counted from then, so quitting during that race keeps it. Not in the
  // attract demo or the end screens ($1FF6), which race other countries' courses.
  uint16_t level = (uint16_t) (ram[0x1F10] | ram[0x1F11] << 8);
  uint16_t course = (uint16_t) (ram[0x1F06] | ram[0x1F07] << 8);
  bool warm = (ram[0x1FF6] | ram[0x1FF7]) != 0;
  if(!warm && level < 3 && course < 0x20 && ram[0x1F0B + level * 2] == 0) {
    uint8_t country = (uint8_t) ((course & 0x1C) >> 2);
    if(country > open[level]) open[level] = country;
  }
}

void tg_game_unlock(TgGame* game, const uint8_t open[3]) {
  if(game->mdg) return;
  for(int i = 0; i < 3; i++) {
    uint8_t* p = &game->snes->ram[0x1F0A + i * 2];
    if(p[1] != 0 || p[0] > 7) continue;  // not set up yet
    if(open[i] > p[0]) p[0] = open[i];
  }
}

static void updateFlags(TgGame* game) {
  if(game->mdg) return;
  game->snes->ppu->objFlags = tg_port_ghost || tg_port_wide_margin > 0 ? tg_port_obj_flags : NULL;
}

void tg_game_set_ghost(TgGame* game, bool on) {
  tg_port_ghost = on;
  updateFlags(game);
}

bool tg_game_ghosts_changed(TgGame* game) {
  (void) game;
  bool c = tg_port_ghosts_changed;
  tg_port_ghosts_changed = false;
  return c;
}

// File: "TGGHOST2", then per course with a lap: course byte, lap time word, sample count
// word, samples (5 little-endian words each; "TGGHOST1" files have 4, no section).
bool tg_game_save_ghosts(TgGame* game, const char* path) {
  (void) game;
  FILE* f = fopen(path, "wb");
  if(f == NULL) return false;
  fwrite("TGGHOST2", 1, 8, f);
  for(int c = 0; c < TG_GHOST_COURSES; c++) {
    const TgGhostLap* l = &tg_port_ghosts[c];
    if(l->count == 0) continue;
    uint8_t h[5] = {(uint8_t) c, (uint8_t) l->time, (uint8_t) (l->time >> 8), (uint8_t) l->count, (uint8_t) (l->count >> 8)};
    fwrite(h, 1, 5, f);
    for(int i = 0; i < l->count; i++) {
      const TgGhostSample* s = &l->samples[i];
      uint16_t w[5] = {s->time, s->pos, s->side, s->kind, s->pos_hi};
      for(int k = 0; k < 5; k++) {
        uint8_t b[2] = {(uint8_t) w[k], (uint8_t) (w[k] >> 8)};
        fwrite(b, 1, 2, f);
      }
    }
  }
  return fclose(f) == 0;
}

bool tg_game_load_ghosts(TgGame* game, const char* path) {
  (void) game;
  FILE* f = fopen(path, "rb");
  if(f == NULL) return false;
  char magic[8];
  bool ok = fread(magic, 1, 8, f) == 8 && memcmp(magic, "TGGHOST", 7) == 0 && (magic[7] == '1' || magic[7] == '2');
  int words = ok && magic[7] == '2' ? 5 : 4;
  uint8_t h[5];
  while(ok && fread(h, 1, 5, f) == 5) {
    int c = h[0], count = h[3] | h[4] << 8;
    if(c >= TG_GHOST_COURSES || count > TG_GHOST_SAMPLES) { ok = false; break; }
    TgGhostLap* l = &tg_port_ghosts[c];
    l->time = (uint16_t) (h[1] | h[2] << 8);
    for(int i = 0; i < count && ok; i++) {
      uint8_t b[10] = {0};
      ok = fread(b, 1, (size_t) words * 2, f) == (size_t) words * 2;
      l->samples[i] = (TgGhostSample) {(uint16_t) (b[0] | b[1] << 8), (uint16_t) (b[2] | b[3] << 8),
                                       (uint16_t) (b[4] | b[5] << 8), (uint16_t) (b[6] | b[7] << 8),
                                       (uint16_t) (b[8] | b[9] << 8)};
    }
    l->count = ok ? count : 0;
  }
  fclose(f);
  return ok;
}

void tg_game_set_side_by_side(TgGame* game, bool on) {
  (void) game;
  tg_port_side_by_side = on;
}

void tg_game_set_wide(TgGame* game, int margin) {
  if(margin < 0) margin = 0;
  if(margin > PPU_WIDE_MAX) margin = PPU_WIDE_MAX;
  tg_port_wide_margin = margin;
  if(game->mdg) { md_tg2_set_wide(game->mdg, margin); return; }
  updateRedraw(game);
  updateFlags(game);
}

int tg_game_wide_margin(const TgGame* game) {
  (void) game;
  return tg_port_wide_margin;
}

const uint32_t* tg_game_wide_pixels(TgGame* game) {
  if(game->mdg) {
    // Races only: the rest of the game is shown as it is.
    if(!md_tg2_md(game->mdg)->wide.race) return NULL;
    int width = 0;
    const uint32_t* p = md_tg2_wide_pixels(game->mdg, &width);
    return width > 0 ? p : NULL;
  }
  return tg_port_wide_margin > 0 && game->snes ? game->snes->ppu->wideBuffer : NULL;
}

void tg_game_set_coverage(TgGame* game, TgCoverage* cov) {
  if(game->mdg) return;
  game->coverage = cov;
  updateHooks(game);
}

void tg_game_set_trace(TgGame* game, void* file) {
  if(game->mdg) return;
  game->trace = file;
  updateHooks(game);
}

const uint8_t* tg_game_wram(const TgGame* game) {
  return game->mdg ? kNoWram : game->snes->ram;
}

const uint8_t* tg_game_aram(const TgGame* game) {
  return game->mdg ? kNoWram : game->snes->apu->ram;
}

uint32_t tg_game_frame_count(const TgGame* game) {
  return game->mdg ? 0 : game->snes->frames;
}

void tg_game_dump_lines(TgGame* game, FILE* out) { if(game->snes) ppu_fullDump(game->snes->ppu, out); }

bool tg_game_is_md(const TgGame* game) { return game->mdg != NULL; }

int tg_game_fb_width(const TgGame* game) { return game->mdg ? TG_FB_MD_WIDTH : TG_FB_WIDTH; }

int tg_game_pic_width(const TgGame* game) {
  int w = 256;
  if(game->mdg) md_tg2_pixels(game->mdg, &w);
  return w;
}

void tg_game_md_race_buttons(const TgGame* game, int player, uint32_t* gas, uint32_t* brake) {
  uint16_t g = 0, b = 0;
  if(game->mdg) md_tg2_race_buttons(game->mdg, player, &g, &b);
  // MD buttons back to the TG_BTN_* ones that press them (mdButtons)
  static const struct { uint16_t md; uint32_t tg; } kMap[] = {{MD_UP, TG_BTN_UP}, {MD_DOWN, TG_BTN_DOWN}, {MD_LEFT, TG_BTN_LEFT},
    {MD_RIGHT, TG_BTN_RIGHT}, {MD_A, TG_BTN_Y}, {MD_B, TG_BTN_B}, {MD_C, TG_BTN_A}};
  *gas = *brake = 0;
  for(size_t i = 0; i < sizeof kMap / sizeof kMap[0]; i++) {
    if(g & kMap[i].md) *gas |= kMap[i].tg;
    if(b & kMap[i].md) *brake |= kMap[i].tg;
  }
}

const uint8_t* tg_game_md_ram(const TgGame* game) { return game->mdg ? md_tg2_ram(game->mdg) : NULL; }
uint32_t tg_game_md_race_updates(const TgGame* game) { return game->mdg ? md_tg2_race_updates(game->mdg) : 0; }

// The RAM each SNES game draws from and the screen's width changes: the sprite lists, the
// drawing's own working values and, in Top Gear 3000, the road's line table (the DSP-4 leaves
// it off by one here and there, by what it was asked before) and the stack's unused end.
// tests/net_wide_test.c checks that nothing else changes.
typedef struct { uint32_t from, to; } Range;
static const Range kDrawing1[] = {{0x00C8, 0x00DC}, {0x00F7, 0x00FA}, {0x0F0E, 0x178F}, {0x1B92, 0x1B97}, {0, 0}};
static const Range kDrawing2[] = {{0x0400, 0x043F}, {0x0BF0, 0x1BEF}, {0, 0}};
static const Range kDrawing3[] = {{0x0110, 0x013F}, {0x0184, 0x0189}, {0x0796, 0x1DF5}, {0x1FC0, 0x1FFF}, {0, 0}};

bool tg_game_net_drawing(const TgGame* game, uint32_t adr) {
  if(game->mdg) return false;
  const Range* r = game->tg3 ? kDrawing3 : game->tg2 ? kDrawing2 : kDrawing1;
  for(; r->to; r++) if(adr >= r->from && adr <= r->to) return true;
  return false;
}

uint32_t tg_game_net_hash(const TgGame* game) {
  const uint8_t* ram = game->mdg ? md_tg2_ram(game->mdg) : game->snes->ram;
  int size = game->mdg ? 0x10000 : 0x20000;
  uint32_t h = 2166136261u;
  for(int i = 0; i < size; i++) if(i >= 0x2000 || !tg_game_net_drawing(game, (uint32_t) i)) h = (h ^ ram[i]) * 16777619u;
  return h;
}
