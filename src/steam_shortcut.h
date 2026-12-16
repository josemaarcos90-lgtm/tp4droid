// "Add to Steam" for the Linux launcher (Steam Deck): puts TP4Droid in the Steam library as a
// non-Steam game, with its name, icon and library art, so it starts from Game Mode.
#ifndef TG_STEAM_SHORTCUT_H
#define TG_STEAM_SHORTCUT_H

#include <stdbool.h>
#include <stddef.h>

#include <SDL3/SDL.h>

#ifdef SDL_PLATFORM_LINUX
// Steam is installed (with an account) and this isn't already running from Steam.
bool tg_steam_available(void);
// A "steam" process is running (it rewrites shortcuts.vdf when it quits, so it must be closed
// while the shortcut is added).
bool tg_steam_running(void);
// Adds the shortcut to every Steam account here (once; again only refreshes the art). exe is
// the program Steam starts (the AppImage), artDir the folder with capsule.png, header.png,
// hero.png, logo.png and icon.png (with a trailing slash). False with the reason in why.
bool tg_steam_add(const char* exe, const char* startDir, const char* artDir, char* why, size_t whySize);
#endif

#endif
