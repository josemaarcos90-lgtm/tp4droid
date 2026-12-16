#ifndef TG_MD_LANG_H
#define TG_MD_LANG_H

// The Mega Drive Top Gear 2 in Brazilian Portuguese: the texts the game writes letter by
// letter, changed in the copy of the cartridge it runs from (in memory; the player's file and
// the game's code stay as they are).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { MD_LANG_ROM = 0x100000, MD_LANG_CART = 0x200000 };

// Fill `cart` (MD_LANG_CART bytes) from the game's ROM: the ROM itself, in English, then its
// mirror, as the console sees it, with the Portuguese fonts and credits at $180000, where the
// game never looks by itself. They are there in both languages, so a change in the middle of
// a screen finds what it was reading.
void md_lang_init(uint8_t* cart, const uint8_t* rom);
// The texts, and where the game finds its fonts and credits, in Portuguese or as they were.
void md_lang_set(uint8_t* cart, const uint8_t* rom, bool portuguese);

#endif
