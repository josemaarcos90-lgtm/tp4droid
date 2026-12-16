// RetroAchievements (an enhancement): the achievement sets of the original games, through the
// rcheevos library, in casual (softcore) mode only, as RetroAchievements asks of ports.
// The game is identified by the hash of the player's own ROM, and the achievements read the
// game's RAM, which the port keeps laid out exactly as the original's.
#ifndef TG_CHEEVOS_H
#define TG_CHEEVOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Starts the client and logs in with the saved user name and token (from the login screen;
// the password itself is never kept). Does nothing without them. os: shown in the
// User-Agent, e.g. "Android 14".
void cheevos_start(const char* user, const char* token, const char* os);
// The game: its ROM (copier header removed) and its RAM, read by the achievements. md: a Mega
// Drive game (its 64 KiB, as the 68000 sees them), else a SNES one (128 KiB).
void cheevos_load_game(const uint8_t* rom, size_t size, const uint8_t* ram, bool md);
// After each frame the game runs, and while it's paused (menus).
void cheevos_frame(void);
void cheevos_idle(void);
// The game was reset (or a championship carried on).
void cheevos_reset(void);
void cheevos_stop(void);
bool cheevos_active(void);
// Its own messages in Portuguese (with the app's language).
extern bool cheevos_portuguese;

// Messages to show over the game, oldest first: a title line and a second line.
typedef struct CheevosPopup {
  char title[96];
  char text[160];
  uint32_t points;
  bool unlock;  // an achievement earned (else a notice)
} CheevosPopup;
// The message showing now (and how far through it, 0..1), or false when there's none.
bool cheevos_popup(CheevosPopup* out, float* progress);

// ---- The menus' RetroAchievements pages (the launcher's and the game's) --------------------

// A network library is built in (else nothing reaches the server).
bool cheevos_online(void);
// Logs in with a password (from the login form; the password isn't kept): starts the client
// if needed. cheevos_login_state says how it went; then cheevos_user_name and cheevos_token
// give what to save (cheevos_write_login).
void cheevos_login(const char* user, const char* password, const char* os);
enum { CHEEVOS_LOGIN_NONE, CHEEVOS_LOGIN_WAITING, CHEEVOS_LOGIN_DONE, CHEEVOS_LOGIN_FAILED };
int cheevos_login_state(char* error, size_t size);
const char* cheevos_user_name(void);
const char* cheevos_token(void);
// The saved login (cheevos.txt in the settings folder): "user" and "token" lines.
bool cheevos_read_login(const char* path, char* user, size_t userSize, char* token, size_t tokenSize);
bool cheevos_write_login(const char* path, const char* user, const char* token);
// The game's set, once cheevos_load_game has been called.
enum { CHEEVOS_GAME_NONE, CHEEVOS_GAME_LOADING, CHEEVOS_GAME_LOADED, CHEEVOS_GAME_NO_SET, CHEEVOS_GAME_ERROR };
int cheevos_game_state(char* error, size_t size);
typedef struct CheevosAch {
  uint32_t id;
  char title[96];
  char description[256];
  uint32_t points;
  bool unlocked;
  char badge[256];  // the badge picture's address (the grey one while locked)
} CheevosAch;
int cheevos_list(CheevosAch* out, int max);
int cheevos_score(void);  // the player's casual points, or -1
// A plain GET (badges): done(user, data, size) later, on the thread that calls cheevos_idle
// or cheevos_frame (size 0: it failed).
void cheevos_get(const char* url, void (*done)(void* user, const void* data, size_t size), void* user);

#endif
