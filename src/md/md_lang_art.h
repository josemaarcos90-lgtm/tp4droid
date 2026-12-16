// The Mega Drive Top Gear 2's texts that are pictures, in Brazilian Portuguese: the menus'
// words, the cities' plates, the dashboard, the race's messages, the ending screens.
//
// The pictures are redrawn in memory from the player's cartridge: the letters are cut out of
// the game's own pictures, and only the shapes it doesn't have (a few letters, the accents)
// are drawn here. Part of md_lang.c.

#pragma once

#include <stdbool.h>
#include <stdint.h>

// The game's packed data (see md_lang.c).
int md_lang_unpack(const uint8_t* rom, uint32_t at, uint8_t* out, int cap);
uint32_t md_lang_pack(const uint8_t* in, int size, uint8_t* out);
// `text` in the fonts' codes; how many letters.
int md_lang_encode(const char* text, uint8_t* out);

// Draws all the pictures into `cart` from `at` on and notes where each is in `cart` at
// `table`; the fonts are the Portuguese ones, unpacked (the first tile on). The end, or 0 if
// the cartridge doesn't have the pictures expected.
uint32_t md_lang_art_init(uint8_t* cart, const uint8_t* rom, const uint8_t* small, const uint8_t* tall,
  uint32_t table, uint32_t at);

// Is `rom` the one these changes are for?
bool md_lang_art_fits(const uint8_t* rom);

// Makes the game's code use them, or the original ones.
void md_lang_art_set(uint8_t* cart, const uint8_t* rom, uint32_t table, bool portuguese);
