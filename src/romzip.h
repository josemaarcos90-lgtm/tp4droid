// ROMs inside a .zip, for the launchers' import (Android's file picker, and the desktop and
// iPhone launchers): the shared part, so a zipped ROM works the same everywhere.
#pragma once
#include <stddef.h>

// A ROM inside a .zip: the .sfc/.smc entry (else the biggest), stored or deflated. Returns a
// new SDL_malloc'd buffer, or NULL if this isn't a zip or holds nothing usable.
void* tg_unzip_rom(const unsigned char* zip, size_t size, size_t* outSize);
