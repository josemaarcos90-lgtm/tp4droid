#ifndef TG_GAME_H
#define TG_GAME_H

#include <stdbool.h>
#include <stdint.h>

#include "rom.h"

// The game, as seen by a frontend. Today every frame runs the original ROM on the
// embedded reference emulator. As routines are translated to C, they take over here
// and the emulator remains as the fallback and as the lockstep referee.

#define TG_FB_WIDTH 512
#define TG_FB_HEIGHT 480
// The Mega Drive game's framebuffer: up to 320 pixels across, doubled (tg_game_fb_width).
#define TG_FB_MD_WIDTH 640

// SNES joypad bits, in the order the hardware shifts them out.
enum {
  TG_BTN_B = 1 << 0,
  TG_BTN_Y = 1 << 1,
  TG_BTN_SELECT = 1 << 2,
  TG_BTN_START = 1 << 3,
  TG_BTN_UP = 1 << 4,
  TG_BTN_DOWN = 1 << 5,
  TG_BTN_LEFT = 1 << 6,
  TG_BTN_RIGHT = 1 << 7,
  TG_BTN_A = 1 << 8,
  TG_BTN_X = 1 << 9,
  TG_BTN_L = 1 << 10,
  TG_BTN_R = 1 << 11,
};
// Above the 12 SNES buttons, how far analog controls are pushed (modern controls): the
// steering stick in 1-255 of 256, the accelerator and brake triggers in 1-63 of 64, with 0
// meaning all the way (a d-pad, key or button). Top Gear's C race code scales by them; the
// SNES never sees them. Riding in the button word, they reach the other copy of a network
// race and recordings with the rest.
#define TG_STEER_SHIFT 12
#define TG_STEER_MASK 0x000FF000u
#define TG_GAS_SHIFT 20
#define TG_GAS_MASK 0x03F00000u
#define TG_BRAKE_SHIFT 26
#define TG_BRAKE_MASK 0xFC000000u

typedef struct TgGame TgGame;

TgGame* tg_game_create(const TgRom* rom);
// Top Gear 3000's DSP-4 chip is built in (done in C). Given its firmware (8192 bytes), the
// chip runs from that instead, to compare the two. False if not valid.
bool tg_game_set_dsp_firmware(TgGame* game, const uint8_t* data, size_t size);
void tg_game_destroy(TgGame* game);
void tg_game_reset(TgGame* game, bool hard);
// The whole machine's state (a saved state): its size with data NULL, else written to data.
// Loading checks the state was made by this build for this game; false if not.
int tg_game_save_state(TgGame* game, uint8_t* data);
bool tg_game_load_state(TgGame* game, uint8_t* data, int size);

// player is 1 or 2; buttons is a mask of TG_BTN_*, with the analog levels above them.
void tg_game_set_input(TgGame* game, int player, uint32_t buttons);
void tg_game_run_frame(TgGame* game);

// XRGB8888, TG_FB_WIDTH x TG_FB_HEIGHT (each SNES pixel is 2x2; 224 visible lines start at y=16).
void tg_game_get_pixels(TgGame* game, uint8_t* pixels);
// Interleaved stereo int16, count samples per channel.
void tg_game_get_samples(TgGame* game, int16_t* samples, int count);

// Starts recording execution coverage into cov (NULL stops). cov must outlive the game.
typedef struct TgCoverage TgCoverage;
void tg_game_set_coverage(TgGame* game, TgCoverage* cov);

// Writes an instruction-level trace (every instruction and every bus write) to f
// while set; NULL stops. Used to see what a routine reads and writes in one frame.
void tg_game_set_trace(TgGame* game, void* file);

// Whether translated routines (src/port) run, and whether each call is checked against
// the original. See lockstep.h.
#include <stddef.h>
#include <stdio.h>
#include "lockstep.h"
void tg_game_set_port_mode(TgGame* game, TgPortMode mode);
// The full-screen 1-player race view (an enhancement, off by default).
void tg_game_set_full_view(TgGame* game, bool on);
// Mega Drive Top Gear 2 smooth motion: a picture of the race every frame, and the ones in
// between (tg_game_interp) with it on (md_tg2_set_smooth). Nothing for the other games.
void tg_game_set_md_smooth(TgGame* game, bool on);
// A race for two at the console's pace, with pictures in between (md_tg2_set_two_paced).
void tg_game_set_md_two_paced(TgGame* game, bool on);
// Its letter texts in Portuguese (md_tg2_set_portuguese). Nothing for the other games.
void tg_game_set_md_portuguese(TgGame* game, bool on);
// Full view and side by side draw the road 1.3 times taller, with the horizon low as in the
// original; tall road draws it twice as tall, filling the screen.
void tg_game_set_tall_road(TgGame* game, bool on);
// Camera smoothing: hills move the horizon gently. Top Gear: in the full view; Top Gear 2 and
// 3000: in 1-player races.
void tg_game_set_camera_smoothing(TgGame* game, bool on);
// Full view: the map at the top left (else just above the gear), and the speedometer and
// timer at the bottom right under the position and fuel gauge (else at the top right).
void tg_game_set_hud_layout(TgGame* game, bool mapTop, bool speedBottom);
// High frame rate: keeps what is needed to draw in-between race frames; tg_game_interp
// then redraws the picture (pixels or wide pixels) t (0-1) of the way from the frame
// before the last to the last. False (picture unchanged) outside races.
void tg_game_set_interp(TgGame* game, bool on);
bool tg_game_interp(TgGame* game, float t);
// Auto-save: the countries open at each skill level (0-7), and opening them up to the
// given ones (never closing any).
void tg_game_progress(TgGame* game, uint8_t open[3]);
void tg_game_unlock(TgGame* game, const uint8_t open[3]);
// Widescreen (an enhancement, off by default): races are drawn margin pixels wider on each
// side (at most 96), other screens in the middle with black borders. The picture is then
// tg_game_wide_pixels: XRGB, (256 + 2 * margin) x 224, one pixel per SNES pixel (NULL
// before the first frame).
void tg_game_set_wide(TgGame* game, int margin);
// 2-player races in widescreen with the views side by side, each full height (an
// enhancement, off by default).
void tg_game_set_side_by_side(TgGame* game, bool on);
// Network races: only the given player's view (1 or 2), over the whole screen; 0: both. With
// inset, tg_game_inset_pixels has the other player's, for a small window: XRGB,
// TG_INSET_W x TG_INSET_H, NULL when the frame on show has none. Drawing only: the game's
// memory stays the same. Top Gear.
enum { TG_INSET_W = 256, TG_INSET_H = 104 };
void tg_game_set_solo_view(TgGame* game, int player, bool inset);
const uint32_t* tg_game_inset_pixels(const TgGame* game);
// Where that window goes, in game pixels from the picture's top left (the picture is 256 +
// 2 * wide margin across): in the sky, clear of each game's HUD.
void tg_game_inset_rect(const TgGame* game, float* x, float* y, float* w, float* h);

// A checksum of the game's RAM for network races, where each screen draws its own width: what
// the width changes (the lists of what to draw) is left out of it.
uint32_t tg_game_net_hash(const TgGame* game);
bool tg_game_net_drawing(const TgGame* game, uint32_t adr);  // left out of it?
// Ghost car (an enhancement, off by default): the best lap on each course replayed as a
// see-through car in 1-player races. Best laps can be saved and loaded; changed reports
// (once) that a new best lap was recorded.
void tg_game_set_ghost(TgGame* game, bool on);
bool tg_game_ghosts_changed(TgGame* game);
bool tg_game_save_ghosts(TgGame* game, const char* path);
bool tg_game_load_ghosts(TgGame* game, const char* path);
// Best times (an enhancement, off by default, Top Gear only): the course preview's lap record
// shows the players' own best race on the course. Times are noted with it on or off (player:
// only that one's, in a network race; 0 for both); changed reports, once, that a new best was.
void tg_game_set_best_times(TgGame* game, bool on, int player);
bool tg_game_best_times_changed(TgGame* game);
bool tg_game_save_best_times(TgGame* game, const char* path);
bool tg_game_load_best_times(TgGame* game, const char* path);
int tg_game_wide_margin(const TgGame* game);
void tg_game_dump_lines(TgGame* game, FILE* out);  // debugging: last race frame, line by line
const uint32_t* tg_game_wide_pixels(TgGame* game);
// Debugging: VRAM, CGRAM and OAM to a file.
void tg_game_dump_ppu(TgGame* game, const char* path);
// Prints what the translated routines did; returns the number of mismatches found.
int tg_game_port_report(TgGame* game, FILE* f);

// Top Gear 2 (Mega Drive): the championship's next race, 0-63 (four to a country).
int tg_game_md_course(const TgGame* game);
const uint8_t* tg_game_wram(const TgGame* game);  // 128 KiB
// How the race picture on show is laid out, for what is drawn over it: ppu.h's PPU_RACE_FRAME,
// PPU_FULL_VIEW, PPU_SIDE_BY_SIDE and PPU_PIT_* bits, 0 when it is the original's own. (The
// port's tg_port_race_frame is for the next frame, and is taken back as soon as it is read.)
uint8_t tg_game_race_view(const TgGame* game);
// Top Gear 2 only: keeps the music playing under the sound effects (a second, music-only
// copy of the sound chip). Returns whether it is on.
bool tg_game_set_music_keep(TgGame* game, bool on);
// Top Gear 2 with the Mega Drive game's music (an enhancement): the player's Mega Drive Top
// Gear 2 ROM (NULL: off). Its songs play in place of this game's music, whose notes are
// silenced while the sound effects and the engine play on (and no longer cut the music).
// Turns the kept music off. False when the ROM isn't that game or this isn't Top Gear 2.
// rate: the rate tg_game_get_samples is asked for.
bool tg_game_set_md_music(TgGame* game, const uint8_t* mdRom, size_t size, int rate);
const uint8_t* tg_game_aram(const TgGame* game);  // the sound chip's 64 KiB
uint32_t tg_game_frame_count(const TgGame* game);

// The Mega Drive Top Gear 2 (TG_GAME_MD_TOPGEAR2) runs on our Mega Drive, not the SNES: the
// SNES games' extras do nothing for it, tg_game_wram reads as zeros, and its framebuffer is
// tg_game_fb_width (640) across, of which the picture is tg_game_pic_width (256 or 320)
// pixels doubled. tg_game_set_md_music turns its music with the race's sound effects on
// (any non-NULL ROM) or off (NULL); tg_game_get_samples uses the rate given there.
bool tg_game_is_md(const TgGame* game);
int tg_game_fb_width(const TgGame* game);
int tg_game_pic_width(const TgGame* game);
const uint8_t* tg_game_md_ram(const TgGame* game);  // its 64 KiB, or NULL
uint32_t tg_game_md_race_updates(const TgGame* game);  // frames of Mega Drive races so far
void tg_game_md_race_buttons(const TgGame* game, int player, uint32_t* gas, uint32_t* brake);  // TG_BTN_* the race accelerates / brakes with

#endif
