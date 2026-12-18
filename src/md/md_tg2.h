#ifndef TG_MD_TG2_H
#define TG_MD_TG2_H

// The Mega Drive Top Gear 2, as the app runs it: our Mega Drive (md.h) with the player's
// ROM, plus the one thing the original couldn't do: music and sound effects in a race at
// the same time. The game is left on its "sound effects" race sound (its default); while a
// race runs with the effects driver in the Z80, a second sound half (md_music.h, the same
// music driver from the same ROM) plays the song the game would have played in its
// "music" setting, pausing with the game.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "md.h"

#define MD_TG2_WIDTH 320
#define MD_TG2_HEIGHT 224

typedef struct MdTg2 MdTg2;

// NULL when the ROM isn't the Mega Drive Top Gear 2 (USA). The ROM is copied.
MdTg2* md_tg2_create(const uint8_t* rom, size_t size);
void md_tg2_free(MdTg2* g);
void md_tg2_reset(MdTg2* g);

// The game's routines translated to C (md_lockstep.h): run in their place (native), beside
// them to check them (verify), or not at all (NULL, the default). Kept, not owned.
typedef struct MdLockstep MdLockstep;
void md_tg2_set_port(MdTg2* g, MdLockstep* port);

// The texts the game writes letter by letter in Brazilian Portuguese, or in English as they
// are (the default): from the next screen on. Nothing else in the game changes.
void md_tg2_set_portuguese(MdTg2* g, bool on);

// Player 1's pad, as MD_* bits (md.h); md_tg2_set_player_buttons: player 1's or 2's.
void md_tg2_set_buttons(MdTg2* g, uint16_t buttons);
void md_tg2_set_player_buttons(MdTg2* g, int player, uint16_t buttons);
void md_tg2_run_frame(MdTg2* g);

// The picture: MD_TG2_WIDTH x MD_TG2_HEIGHT XRGB pixels, of which the first `*width`
// columns are the screen (320, or 256 in the game's race and menus).
const uint32_t* md_tg2_pixels(const MdTg2* g, int* width);

// The race's own picture: (256 + 2 * margin) x 224 XRGB, wider with a margin, all 224 lines
// at full height (md_tg2_set_full_height), or both. It is drawn by the app's renderer from
// what the game does (nothing in the game changes): its picture is black outside the
// race, where the app shows the game's own picture.
void md_tg2_set_wide(MdTg2* g, int margin);
// Full height in a race: all 224 lines, without the black bands. The road below the game's
// last line is the game's own: its projection runs again, on a copy of the machine, for the
// lines it doesn't show. The game itself is not changed.
void md_tg2_set_full_height(MdTg2* g, bool on);
// A race for two with only this player's view (1 or 2; 0: both), drawn as that player's race
// alone would be (the road's perspective, the horizon, the whole screen); inset: the other's
// half of the screen for two, 256 x 104, in md_tg2_inset_pixels (NULL when there is none).
void md_tg2_set_solo(MdTg2* g, int player, bool inset);
const uint32_t* md_tg2_inset_pixels(const MdTg2* g);
// For tests: what a line of the last picture drawn from the state shows of the road
// (md_draw_line). False above the horizon, or with no such picture.
bool md_tg2_draw_line(const MdTg2* g, int y, int* side, int* row);
// For tests: sprite n of that picture (md_draw_sprite).
bool md_tg2_draw_sprite(const MdTg2* g, int n, uint16_t w[4], bool* dash);
// Smooth motion: a new picture of the race every frame instead of about 20 a second. For one
// player the race is run by its routines in C and the picture (md_tg2_wide_pixels, wide or
// not) is drawn from its state after each frame (md_draw.h): the race moves as the console's.
// For two the 68000 runs twice as fast, and the game, which moves things by the time gone
// by, builds its pictures sooner: that one is no longer the console's, frame by frame.
void md_tg2_set_smooth(MdTg2* g, bool on);
// A race for two with smooth motion at the console's pace: the original's code at the console's
// speed (the race is the console's, to the frame), drawn from its state with pictures in between
// (md_tg2_between), a frame behind the race. Off: the 68000 runs twice as fast and draws every
// other frame itself, as before. It changes how the race runs: both devices of a network race
// must have it alike.
void md_tg2_set_two_paced(MdTg2* g, bool on);
// With smooth motion, the race drawn `part` (0 to 1) of the way from the frame before the last
// to the last, for displays faster than the game: then in md_tg2_wide_pixels. False, and
// nothing changed, outside a race and in one for two.
bool md_tg2_between(MdTg2* g, double part);
// The menu after a race's results came on since the last call (the championship's
// checkpoint: a saved state from then carries the season on).
bool md_tg2_checkpoint(MdTg2* g);
// The title and its menus are on: no championship is under way.
bool md_tg2_front_end(const MdTg2* g);
// The next race of the championship, 0-63: four to a country.
int md_tg2_course(const MdTg2* g);
// How many frames of races have run (not the attract demo): changes while a race is on.
uint32_t md_tg2_race_updates(const MdTg2* g);
// Modern controls for player 1: how far the stick steers (1..255) and the accelerator and
// brake are pressed (1..63), with the buttons held; 0 is all the way (as a button).
void md_tg2_set_analog(MdTg2* g, int steer, int gas, int brake);
void md_tg2_set_player_analog(MdTg2* g, int player, int steer, int gas, int brake);
// The pad buttons (MD_*) a player's control setup accelerates and brakes with.
void md_tg2_race_buttons(const MdTg2* g, int player, uint16_t* gas, uint16_t* brake);
// What the second run worked out for a line of the picture being shown (horizontal scroll
// of planes A and B, then vertical), for tests. False if there is none.
bool md_tg2_full_line(const MdTg2* g, int line, uint16_t values[4]);
// For tests: plane B's horizontal scroll where the game's lines meet ours, as the last frame
// drew them: lines 206 and 207 (the game's), 208 (ours) and 208 as the copy worked it out.
// False if there was none since the last call.
bool md_tg2_seam(MdTg2* g, int values[4]);
int md_tg2_wide_margin(const MdTg2* g);
const uint32_t* md_tg2_wide_pixels(MdTg2* g, int* width);
// The Mega Drive, for tests and tools that need the VDP as well as the RAM.
const Md* md_tg2_md(const MdTg2* g);

// The sound for one frame of the host: `frames` stereo frames at `rate` Hz.
void md_tg2_get_samples(MdTg2* g, int16_t* stereo, int frames, int rate);

// Music with the race's sound effects (on by default).
void md_tg2_set_music_with_effects(MdTg2* g, bool on);
// The song the extra sound half plays now (0: none), for tools.
int md_tg2_extra_song(const MdTg2* g);

int md_tg2_save_state(const MdTg2* g, uint8_t* data);
bool md_tg2_load_state(MdTg2* g, const uint8_t* data, int size);

// The 68000's 64 KiB of RAM, for tools and achievements.
const uint8_t* md_tg2_ram(const MdTg2* g);

#endif
