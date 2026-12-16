// The launcher built into the game (iOS; Linux, for the AppImage and Steam's Game Mode): see
// src/launcher.c. Elsewhere it is a program of its own (topgear-launcher).
#ifndef TG_LAUNCHER_H
#define TG_LAUNCHER_H

#include <stdbool.h>
#include <stddef.h>

#include <SDL3/SDL.h>

// Shows the launcher: choose the game, its ROM and the options (saved in settings.txt). True
// with the ROM's path when Play was pressed. With keepWindow and keepRenderer, the launcher's
// window and renderer are handed over for the game to use (else they are closed).
bool tg_launcher_run(char* romOut, size_t romSize, SDL_Window** keepWindow, SDL_Renderer** keepRenderer);

// After tg_launcher_run: a 2-player race chosen on the launcher's 2 players page: "host" to
// create one and wait, "address:port" to join one, or empty for a game on this device.
extern char tg_launcher_net[96];

#endif
