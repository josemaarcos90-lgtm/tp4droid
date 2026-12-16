#ifndef TG_MD_MUSIC_H
#define TG_MD_MUSIC_H

// The Mega Drive Top Gear 2's music (an enhancement for the SNES Top Gear 2): the game's own
// sound driver ("Genesis Music / FX by Sound Images" v1.4, a Z80 program in the player's
// Mega Drive ROM) run on our Z80 with our YM2612 and PSG, the way the Mega Drive's sound
// half would run it. Only the music: the Mega Drive game's 68000 code isn't run, the few
// things it does for the music (load the driver, name a song) are done here.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct MdMusic MdMusic;

// The Mega Drive Top Gear 2 (USA) ROM, or NULL when it isn't that game (the driver and its
// music not where that ROM has them). The ROM is copied.
MdMusic* md_music_create(const uint8_t* rom, size_t size);
void md_music_free(MdMusic* m);

// Starts a song (1-6), or stops the music (0). The same song again carries on.
void md_music_play(MdMusic* m, int song);
int md_music_song(const MdMusic* m);
void md_music_pause(MdMusic* m, bool paused);

// Adds the next `frames` stereo frames at `rate` Hz into `stereo` (interleaved int16),
// scaled by `gain` (1: about the loudness of the SNES game's music).
void md_music_mix(MdMusic* m, int16_t* stereo, int frames, int rate, float gain, float under);  // under: the level the buffer's own sound is kept at

// Renders without mixing (tools): `frames` stereo frames at `rate` into `stereo`.
void md_music_render(MdMusic* m, int16_t* stereo, int frames, int rate);

// The state, for save states: md_music_save(m, NULL) gives the size.
int md_music_save(const MdMusic* m, uint8_t* data);
bool md_music_load(MdMusic* m, const uint8_t* data, int size);

#endif
