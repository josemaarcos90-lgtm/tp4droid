// Whether this is a Steam Deck (Linux only): Steam sets SteamDeck=1 in Game Mode, and the
// machine's DMI names it in Desktop Mode too (Valve's "Jupiter" LCD and "Galileo" OLED).
// The launcher and the game then start with handheld defaults, as on Android.
#ifndef TG_STEAMDECK_H
#define TG_STEAMDECK_H

#include <stdbool.h>
#include <string.h>

#include <SDL3/SDL.h>

static inline bool tg_is_steam_deck(void) {
#ifdef SDL_PLATFORM_LINUX
  const char* env = SDL_getenv("SteamDeck");
  if(env && strcmp(env, "1") == 0) return true;
  char* name = SDL_LoadFile("/sys/devices/virtual/dmi/id/product_name", NULL);
  bool deck = name && (strncmp(name, "Jupiter", 7) == 0 || strncmp(name, "Galileo", 7) == 0);
  SDL_free(name);
  return deck;
#else
  return false;
#endif
}

// Whether Steam's own language is Portuguese (Linux): on a Steam Deck the system often stays
// in English (LANG=en_US) while Steam, which the player set up, is in Portuguese. Read from
// ~/.steam/registry.vdf ("language" "brazilian" or "portuguese").
static inline bool tg_steam_language_pt(void) {
#ifdef SDL_PLATFORM_LINUX
  const char* home = SDL_getenv("HOME");
  if(home == NULL) return false;
  char path[1024];
  SDL_snprintf(path, sizeof(path), "%s/.steam/registry.vdf", home);
  char* text = SDL_LoadFile(path, NULL);
  if(text == NULL) return false;
  bool pt = false;
  const char* p = strstr(text, "\"language\"");
  if(p) {
    p += 10;
    while(*p == ' ' || *p == '\t') p++;
    pt = strncmp(p, "\"brazilian\"", 11) == 0 || strncmp(p, "\"portuguese\"", 12) == 0;
  }
  SDL_free(text);
  return pt;
#else
  return false;
#endif
}

#endif
