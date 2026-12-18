// Launcher: the TP4Droid home screen, as on Android (LauncherActivity.java), drawn with SDL
// (src/ui.c): the game to play and its ROM, Settings, Controls, Achievements
// (RetroAchievements), 2 players over the network, ROMs and About.
//
// Works with a mouse, the keyboard, a gamepad or touch. The options are the ones the game
// keeps in settings.txt (in the settings folder), so the game starts with them and its own
// options menu still changes them. The chosen files are remembered in launcher.txt.

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>
#ifdef SDL_PLATFORM_IOS
#define TG_LAUNCHER_INPROCESS 1
#endif
// TG_LAUNCHER_INPROCESS: the launcher is built into the game (iOS, and Linux, where the game
// then starts in the launcher's own window: Steam's Game Mode follows one window, and an
// AppImage stays mounted while its one program runs). tg_launcher_run (launcher.h) is then
// its entry point, called by src/main.c, in place of main().
#include "launcher.h"
#ifdef SDL_PLATFORM_IOS
// iPhone / iPad: the launcher is the app's first screen, its files live in the app's
// Documents folder, and "Import ROM" opens the system's file picker, which copies the ROM in.
#include "ios_support.h"
#define SDL_GetBasePath tg_ios_base_path
#define SDL_GetPrefPath tg_ios_pref_path
#elif !defined(TG_LAUNCHER_INPROCESS)
#include <SDL3/SDL_main.h>
#endif

#include "cheevos.h"
#include "netplay.h"
#include "rom.h"
#include "steamdeck.h"
#include "steam_shortcut.h"
#include "ui.h"

#ifdef _WIN32
#define GAME_EXE "topgear.exe"
#else
#define GAME_EXE "topgear"
#endif
#include "app_version.h"

#define NGAMES TG_GAME_COUNT

#define GITHUB_URL "https://github.com/cricastrocoli/tp4droid"
#define YOUTUBE_URL "https://www.youtube.com/@cricas"
#define PCPORT_URL "https://github.com/thebradshaw/topgear-pc"
#define SIGNUP_URL "https://retroachievements.org/createaccount.php"

char tg_launcher_net[96];

// ---- Settings (settings.txt: "name value" lines, shared with the game) ----------------------

typedef struct { char key[32]; int value; } Setting;

typedef enum { P_HOME, P_SETTINGS, P_CONTROLS, P_CHEEVOS, P_NET, P_ABOUT, P_LOGIN } Page;

// The home screen's focusable things, in order.
enum { H_CHIP0, H_PLAY = H_CHIP0 + NGAMES, H_SETTINGS, H_CONTROLS, H_CHEEVOS, H_NET, H_ROMS, H_ABOUT, H_GITHUB, H_YOUTUBE, H_COUNT };

static struct {
  SDL_Window* window;
  SDL_Renderer* renderer;
  SDL_Gamepad* pads[4];
  Setting set[64];
  int setCount;
  char settingsPath[2400];
  char launcherPath[2400];
  char cheevosPath[2400];
  int game;  // the game Play starts
  char romPath[NGAMES][2048];
  bool romOk[NGAMES];
  Page page;
  int homeFocus;
  bool homeFocusShown;  // a key or button moved it (a mouse over nothing shows none)
  SDL_FRect homeRect[H_COUNT];
  SDL_FRect backRect;  // the page's back arrow (for a mouse or a finger)
  UiList list;
  bool dialogOpen;
  SDL_Mutex* lock;
  char picked[2048];  // set by the file dialog's callback
  bool pickedReady;
  char message[400];  // a passing note
  bool messageGood;
  Uint64 messageUntil;
  bool touchDown, touchDragged;  // a finger (or the mouse button) down, and whether it scrolls
  float touchY, touchScroll;
  bool started;  // Play pressed
  bool steamShown;  // Linux with Steam: Add to Steam
  bool steamAdded;
  int heldDir;
  Uint64 nextRepeat;
  bool usingPad;  // the last input was a gamepad's (the hints and the back arrow follow it)
  bool keyboardUsed;
  bool wideScreen;  // the screen is wider than about 3:2 (else no widescreen, nor side by side)
  // RetroAchievements
  char cheevosUser[128], cheevosToken[128];
  bool cheevosStarted;
  int cheevosTab;
  int cheevosLoadedGame;  // the game whose set was asked for, -1: none
  bool logoutArmed;
  char loginUser[128], loginPass[128];
  int editing;  // the text field taking typing (a row id), or -1
  // 2 players
  bool lobby;
  char netAddress[96];
} L;

// Row ids on the list pages.
enum {
  R_NONE = 1000, R_STEAM, R_VIEW, R_MAP, R_SPEED, R_CAMERA, R_SIDE, R_NETVIEW, R_LAPS, R_RIVAL, R_REAR, R_GHOST, R_BEST, R_LANGUAGE, R_AUTOSAVE, R_MUSIC,
  R_FULLSCREEN, R_WIDE, R_BLUR, R_ASPECT, R_FILTER, R_INTEGER, R_TV, R_SMOOTH, R_HIGHFPS, R_VSYNC,
  R_MODERN, R_DEADZONE, R_RUMBLE,
  R_LOGIN, R_SIGNUP, R_LOGOUT, R_RETRY, R_FIELD_USER, R_FIELD_PASS, R_LOGIN_GO,
  R_HOST, R_JOIN_ADDRESS, R_JOIN_GO, R_SOURCE, R_PCPORT,
  R_ACH = 2000,    // + the achievement's place
  R_RACE = 3000,   // + the race's place on the list
};

static const int kDeadZones[] = {1, 2, 4, 6, 8, 10, 12, 15, 20, 25};

static int get(const char* key, int def) {
  for(int i = 0; i < L.setCount; i++) if(strcmp(L.set[i].key, key) == 0) return L.set[i].value;
  return def;
}

static void put(const char* key, int value) {
  for(int i = 0; i < L.setCount; i++) if(strcmp(L.set[i].key, key) == 0) { L.set[i].value = value; return; }
  if(L.setCount < (int) SDL_arraysize(L.set)) {
    SDL_strlcpy(L.set[L.setCount].key, key, sizeof(L.set[0].key));
    L.set[L.setCount++].value = value;
  }
}

static bool on(const char* key) { return get(key, 0) != 0; }

static void saveSettings(void) {
  if(!L.settingsPath[0]) return;
  FILE* f = fopen(L.settingsPath, "w");
  if(f == NULL) return;
  for(int i = 0; i < L.setCount; i++) fprintf(f, "%s %d\n", L.set[i].key, L.set[i].value);
  fclose(f);
}

static void loadSettings(void) {
  L.setCount = 0;
  // The game's defaults (src/main.c), for the options settings.txt doesn't have yet.
  put("aspect", 0);
  put("filter", 0);
  put("stick_deadzone", 4);
  put("vsync", 1);
  put("blur_fill", 1);
  put("rival_highlight", 1);
  put("lap_counter", 1);
  put("rear_warning", 1);
  put("net_own_view", 1);
  put("net_window", 1);
  put("modern_controls", 1);
  // The same defaults as the game's (src/main.c).
  const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
  bool wideScreen = !mode || mode->w <= 0 || mode->h <= 0 || SDL_max(mode->w, mode->h) > SDL_min(mode->w, mode->h) * 1.45f;
  L.wideScreen = wideScreen;
  put("wide", wideScreen);  // a 4:3 screen has no room for widescreen
  put("full_view", 1);
  put("smooth", 1);
  put("rumble", 1);
  put("auto_save", 1);
  put("high_fps", tg_is_steam_deck() || (mode && mode->refresh_rate >= 89.0f));
  if(tg_is_steam_deck()) put("fullscreen", 1);
  int n = 0;  // the language follows the system's (or Steam's) until chosen
  SDL_Locale** locales = SDL_GetPreferredLocales(&n);
  if(locales && n > 0 && locales[0]->language && strcmp(locales[0]->language, "pt") == 0) put("language", 1);
  if(tg_steam_language_pt()) put("language", 1);
  SDL_free(locales);
  char* text = L.settingsPath[0] ? SDL_LoadFile(L.settingsPath, NULL) : NULL;
  if(text) {
    for(char* line = text; line && *line; ) {
      char* next = strchr(line, '\n');
      if(next) *next++ = 0;
      char name[32];
      int v;
      if(sscanf(line, "%31s %d", name, &v) == 2) put(name, v);
      line = next;
    }
    SDL_free(text);
  }
  if(!L.wideScreen) put("wide", 0);  // even when saved on (the game does the same)
  ui_portuguese = on("language");
}

// ---- Files ---------------------------------------------------------------------------------

static const char* const kRomKeys[NGAMES] = {"rom", "rom2", "rom3", "rom4"};

static void saveLauncher(void) {
  FILE* f = L.launcherPath[0] ? fopen(L.launcherPath, "w") : NULL;
  if(f == NULL) return;
  fprintf(f, "game %d\n", L.game);
  for(int g = 0; g < NGAMES; g++) if(L.romOk[g]) fprintf(f, "%s %s\n", kRomKeys[g], L.romPath[g]);
  fclose(f);
}

static void note(bool good, const char* s) {
  SDL_strlcpy(L.message, s, sizeof(L.message));
  L.messageGood = good;
  L.messageUntil = SDL_GetTicks() + 6000;
}

typedef enum { FILE_ROM, FILE_DSP, FILE_BAD_ROM, FILE_UNREADABLE } FileKind;

static FileKind identify(const char* path, int* game) {
  TgRom rom;
  TgRomStatus status = tg_rom_load_any(path, &rom);
  if(status == TG_ROM_OK) {
    *game = rom.game;
    tg_rom_free(&rom);
    return FILE_ROM;
  }
  tg_rom_free(&rom);
  if(status == TG_ROM_NOT_FOUND || status == TG_ROM_READ_ERROR) return FILE_UNREADABLE;
  size_t size = 0;
  Uint8* data = SDL_LoadFile(path, &size);
  if(data == NULL) return FILE_UNREADABLE;
  FileKind kind = size == 8192 ? FILE_DSP : FILE_BAD_ROM;
  SDL_free(data);
  return kind;
}

#ifdef TG_HAVE_ZLIB
#include "romzip.h"

// The game's name on screen: the Mega Drive one has its console's, Genesis in English.
static const char* gameName(int g) { return g == TG_GAME_MD_TOPGEAR2 ? S(S_credits_md_title) : tg_games[g].name; }

// A ROM inside a .zip: unpacked into the launcher's folder (next to launcher.txt), named after
// its game, so the game opens it from there. The new file's path, or false if the .zip holds
// no ROM of the three games (it's then reported like any other wrong file).
static bool unzipImport(const char* path, char* out, size_t outSize) {
  size_t size = 0;
  Uint8* data = SDL_LoadFile(path, &size);
  if(data == NULL) return false;
  size_t romSize = 0;
  void* rom = tg_unzip_rom(data, size, &romSize);
  SDL_free(data);
  if(rom == NULL) return false;
  char dir[sizeof(L.launcherPath)];
  SDL_strlcpy(dir, L.launcherPath, sizeof(dir));
  char* slash = SDL_strrchr(dir, '/');
  if(slash == NULL) slash = SDL_strrchr(dir, '\\');
  if(slash) slash[1] = 0; else dir[0] = 0;
  char tmp[sizeof(L.launcherPath) + 32];
  SDL_snprintf(tmp, sizeof(tmp), "%sunzipped.sfc", dir);
  bool saved = SDL_SaveFile(tmp, rom, romSize);
  SDL_free(rom);
  int g = 0;
  if(!saved || identify(tmp, &g) != FILE_ROM) { SDL_RemovePath(tmp); return false; }
  SDL_snprintf(out, outSize, g == TG_GAME_MD_TOPGEAR2 ? "%s%s.md" : "%s%s (USA).sfc", dir, tg_games[g].name);
  SDL_RemovePath(out);
  if(!SDL_RenamePath(tmp, out)) { SDL_RemovePath(tmp); return false; }
  return true;
}
#endif

// A file chosen or dropped: it goes to the game it belongs to.
static void importFile(const char* path) {
  int g = 0;
#ifdef TG_HAVE_ZLIB
  char unzipped[sizeof(L.launcherPath) + 64];
  size_t n = SDL_strlen(path);
  if(n > 4 && SDL_strcasecmp(path + n - 4, ".zip") == 0 && unzipImport(path, unzipped, sizeof(unzipped)))
    path = unzipped;
#endif
  FileKind kind = identify(path, &g);
  if(kind == FILE_ROM && g == TG_GAME_MD_TOPGEAR2) {
    // Also where the SNES Top Gear 2 looks for its Mega Drive music.
    char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
    if(pref) {
      char copy[2400];
      SDL_snprintf(copy, sizeof(copy), "%sTop Gear 2 (Mega Drive).md", pref);
      SDL_free(pref);
      size_t size = 0;
      void* data = SDL_LoadFile(path, &size);
      if(data && SDL_strcmp(copy, path) != 0) SDL_SaveFile(copy, data, size);
      SDL_free(data);
    }
  }
  if(kind == FILE_ROM) {
    SDL_strlcpy(L.romPath[g], path, sizeof(L.romPath[g]));
    L.romOk[g] = true;
    L.game = g;
    char msg[256];
    SDL_snprintf(msg, sizeof(msg), S(S_import_found), gameName(g));
    note(true, msg);
    saveLauncher();
    if(L.page == P_HOME) L.homeFocus = H_PLAY;
    L.cheevosLoadedGame = -1;
    return;
  }
  note(kind == FILE_DSP, S(kind == FILE_UNREADABLE ? S_import_unreadable : kind == FILE_DSP ? S_import_dsp_not_needed : S_import_not_rom));
}

static void consider(const char* path) {
  int g = 0;
  if(identify(path, &g) == FILE_ROM && !L.romOk[g]) {
    SDL_strlcpy(L.romPath[g], path, sizeof(L.romPath[g]));
    L.romOk[g] = true;
  }
}

static bool allFound(void) {
  for(int g = 0; g < NGAMES; g++) if(!L.romOk[g]) return false;
  return true;
}

// The remembered files, then any ROMs sitting next to the launcher.
static void findFiles(void) {
  L.game = TG_GAME_TOPGEAR;
  char* text = L.launcherPath[0] ? SDL_LoadFile(L.launcherPath, NULL) : NULL;
  if(text) {
    for(char* line = text; line && *line; ) {
      char* next = strpbrk(line, "\r\n");
      if(next) { *next++ = 0; while(*next == '\r' || *next == '\n') next++; }
      char* space = strchr(line, ' ');
      if(space && space[1]) {
        *space = 0;
        const char* value = space + 1;
        if(strcmp(line, "game") == 0) {
          int g = SDL_atoi(value);
          if(g >= 0 && g < NGAMES) L.game = g;
        } else if(strcmp(line, "rom") == 0 || strcmp(line, "rom2") == 0 || strcmp(line, "rom3") == 0 || strcmp(line, "rom4") == 0) {
          consider(value);
        }
      }
      line = next;
    }
    SDL_free(text);
  }
  const char* base = SDL_GetBasePath();
  if(base && !allFound()) {
    int count = 0;
    char** names = SDL_GlobDirectory(base, "*", SDL_GLOB_CASEINSENSITIVE, &count);
    for(int i = 0; names && i < count && !allFound(); i++) {
      char path[2400];
      SDL_snprintf(path, sizeof(path), "%s%s", base, names[i]);
      SDL_PathInfo info;
      if(!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) continue;
      if(info.size < 0x80000 || info.size > 0x100200) continue;
      consider(path);
    }
    SDL_free(names);
  }
  if(!L.romOk[L.game])
    for(int g = 0; g < NGAMES; g++) if(L.romOk[g]) { L.game = g; break; }
}

static void SDLCALL onPicked(void* user, const char* const* files, int filter) {
  (void) user;
  (void) filter;
  SDL_LockMutex(L.lock);
  if(files && files[0]) {
    SDL_strlcpy(L.picked, files[0], sizeof(L.picked));
    L.pickedReady = true;
  }
  L.dialogOpen = false;
  SDL_UnlockMutex(L.lock);
}

static void chooseFile(void) {
  if(L.dialogOpen) return;
  static const SDL_DialogFileFilter romFilters[] = {{"ROM", "sfc;smc;md;bin;gen;zip"}, {"All files", "*"}};
  const char* start = L.romOk[L.game] ? L.romPath[L.game] : NULL;
  L.dialogOpen = true;
#ifdef SDL_PLATFORM_IOS
  (void) romFilters;
  (void) start;
  tg_ios_pick_file(L.window, onPicked);
#else
  SDL_ShowOpenFileDialog(onPicked, NULL, L.window, romFilters, 2, start, false);
#endif
}

static void openLink(const char* url) {
  if(!SDL_OpenURL(url)) {
    char msg[300];
    SDL_snprintf(msg, sizeof(msg), S(S_link_failed), url);
    note(false, msg);
  }
}

// ---- Launching -----------------------------------------------------------------------------

static int padDirection(void);
static void stopLobby(void);

// net: NULL for this device alone, "host", or "address:port".
static bool launch(const char* net) {
  if(!L.romOk[L.game]) {
    chooseFile();
    return false;
  }
  saveSettings();
  saveLauncher();
  stopLobby();
  SDL_strlcpy(tg_launcher_net, net ? net : "", sizeof(tg_launcher_net));
#ifdef TG_LAUNCHER_INPROCESS
  L.started = true;  // tg_launcher_run hands the ROM to the game
  return true;
#else
  char exe[2400];
  const char* base = SDL_GetBasePath();
  SDL_snprintf(exe, sizeof(exe), "%s%s", base ? base : "", GAME_EXE);
  const char* args[6] = {exe, L.romPath[L.game], NULL, NULL, NULL, NULL};
  if(net && strcmp(net, "host") == 0) args[2] = "--net-host";
  else if(net && net[0]) { args[2] = "--net-join"; args[3] = net; }
  // No standard input or output: the launcher is a windowed program and has none to pass
  // on (on Windows, asking to inherit them makes starting the game fail).
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*) args);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
  SDL_Process* p = SDL_CreateProcessWithProperties(props);
  SDL_DestroyProperties(props);
  if(p == NULL) {
    char msg[300];
    SDL_snprintf(msg, sizeof(msg), S(S_launch_failed), SDL_GetError());
    note(false, msg);
    return false;
  }
  SDL_DestroyProcess(p);  // the game keeps running on its own
  return true;
#endif
}

static void play(const char* net) {
  if(launch(net)) {
    SDL_Event q = {.type = SDL_EVENT_QUIT};
    SDL_PushEvent(&q);
  }
}

// ---- Add to Steam (Linux) ------------------------------------------------------------------

static void drawAll(void);

static void addToSteam(void) {
#ifdef SDL_PLATFORM_LINUX
  const char* base = SDL_GetBasePath();
  char exe[2048], dir[2048], art[2100];
  const char* image = SDL_getenv("APPIMAGE");  // the AppImage file, set by its runtime
  if(image && image[0]) SDL_strlcpy(exe, image, sizeof(exe));
  else SDL_snprintf(exe, sizeof(exe), "%stp4droid", base ? base : "");
  SDL_strlcpy(dir, exe, sizeof(dir));
  char* slash = strrchr(dir, '/');
  if(slash) slash[1] = 0;
  SDL_snprintf(art, sizeof(art), "%s../share/tp4droid/steam/", base ? base : "");
  bool closed = false;
  if(tg_steam_running()) {
    // Steam rewrites its shortcuts when it quits: close it first, then open it again.
    note(true, S(S_steam_closing));
    drawAll();
    SDL_RenderPresent(L.renderer);
    const char* args[] = {"steam", "-shutdown", NULL};
    SDL_Process* p = SDL_CreateProcess(args, false);
    if(p) { SDL_WaitProcess(p, true, NULL); SDL_DestroyProcess(p); }
    Uint64 until = SDL_GetTicks() + 30000;
    while(tg_steam_running() && SDL_GetTicks() < until) {
      SDL_PumpEvents();
      drawAll();
      SDL_RenderPresent(L.renderer);
      SDL_Delay(250);
    }
    if(tg_steam_running()) {
      note(false, S(S_steam_not_closed));
      return;
    }
    closed = true;
  }
  char why[256];
  if(tg_steam_add(exe, dir, art, why, sizeof(why))) {
    L.steamAdded = true;
    note(true, S(S_steam_done));
  } else {
    // steam_shortcut.c's reasons, in the menu's language.
    static const struct { const char* en; int id; } kWhy[] = {
      {"Steam isn't installed.", S_steam_no_steam}, {"Steam has no account here yet.", S_steam_no_account},
      {"Steam's shortcuts.vdf isn't in the expected format.", S_steam_bad_format},
      {"Steam's shortcuts.vdf couldn't be read.", S_steam_unreadable}, {"Couldn't write Steam's shortcuts.vdf.", S_steam_unwritable},
    };
    const char* shown = why;
    for(size_t i = 0; i < SDL_arraysize(kWhy); i++) if(strcmp(why, kWhy[i].en) == 0) shown = S(kWhy[i].id);
    note(false, shown);
  }
  if(closed) {
    const char* args[] = {"steam", NULL};
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*) args);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if(p) SDL_DestroyProcess(p);
  }
#endif
}

// ---- RetroAchievements ---------------------------------------------------------------------

static const char* osName(void) {
#if defined(SDL_PLATFORM_IOS)
  return "iOS";
#elif defined(__APPLE__)
  return "macOS";
#elif defined(_WIN32)
  return "Windows";
#else
  return tg_is_steam_deck() ? "SteamOS" : "Linux";
#endif
}

// Each achievement badge, fetched once and kept while the launcher runs.
typedef struct { char url[256]; SDL_Texture* tex; bool asked; } Badge;
static Badge badges[96];

static void SDLCALL badgeArrived(void* user, const void* data, size_t size) {
  Badge* b = user;
  if(size) b->tex = ui_png(data, size, false);
}

static SDL_Texture* badge(const char* url) {
  if(!url[0]) return NULL;
  Badge* free = NULL;
  for(size_t i = 0; i < SDL_arraysize(badges); i++) {
    if(badges[i].asked && strcmp(badges[i].url, url) == 0) return badges[i].tex;
    if(!badges[i].asked && free == NULL) free = &badges[i];
  }
  if(free) {
    SDL_strlcpy(free->url, url, sizeof(free->url));
    free->asked = true;
    cheevos_get(url, badgeArrived, free);
  }
  return NULL;
}

static void cheevosLoadTab(void) {
  int g = L.cheevosTab;
  if(!L.cheevosUser[0] || L.cheevosLoadedGame == g || !L.romOk[g]) return;
  if(!L.cheevosStarted) {
    cheevos_start(L.cheevosUser, L.cheevosToken, osName());
    L.cheevosStarted = true;
  }
  TgRom rom;
  if(tg_rom_load_any(L.romPath[g], &rom) == TG_ROM_OK) cheevos_load_game(rom.data, rom.size, NULL, false);
  tg_rom_free(&rom);
  L.cheevosLoadedGame = g;
}

static void cheevosLoginSubmit(void) {
  if(!L.loginUser[0] || !L.loginPass[0]) return;
  L.editing = -1;
  SDL_StopTextInput(L.window);
  cheevos_login(L.loginUser, L.loginPass, osName());
  SDL_memset(L.loginPass, 0, sizeof(L.loginPass));  // the password isn't kept
}

// The login's answer: the token is saved and the page shows the achievements.
static void cheevosPollLogin(void) {
  char err[200];
  int state = cheevos_login_state(err, sizeof(err));
  static int last = -1;
  if(state == last) return;
  last = state;
  if(state == CHEEVOS_LOGIN_DONE && cheevos_token()) {
    SDL_strlcpy(L.cheevosUser, cheevos_user_name(), sizeof(L.cheevosUser));
    SDL_strlcpy(L.cheevosToken, cheevos_token(), sizeof(L.cheevosToken));
    cheevos_write_login(L.cheevosPath, L.cheevosUser, L.cheevosToken);
    L.cheevosStarted = true;
    L.cheevosLoadedGame = -1;
    char msg[300];
    SDL_snprintf(msg, sizeof(msg), S(S_cheevos_welcome), L.cheevosUser);
    note(true, msg);
    if(L.page == P_LOGIN) { L.page = P_CHEEVOS; L.list.sel = 0; L.list.scroll = 0; }
  } else if(state == CHEEVOS_LOGIN_FAILED) {
    char msg[300];
    SDL_snprintf(msg, sizeof(msg), S(S_cheevos_login_failed), err[0] ? err : S(S_cheevos_no_answer));
    note(false, msg);
  }
}

static void cheevosLogout(void) {
  cheevos_stop();
  L.cheevosStarted = false;
  L.cheevosUser[0] = L.cheevosToken[0] = 0;
  L.cheevosLoadedGame = -1;
  if(L.cheevosPath[0]) SDL_RemovePath(L.cheevosPath);
}

// ---- 2 players: the races announced on the network -----------------------------------------

static void startLobby(void) {
  if(!L.lobby) L.lobby = net_lobby_start();
}

static void stopLobby(void) {
  if(L.lobby) net_lobby_stop();
  L.lobby = false;
}

// ---- Pages ---------------------------------------------------------------------------------

static const char* onOff(bool b) { return S(b ? S_on : S_off); }

static void option(int id, int label, int desc, const char* value, bool dim) {
  UiRow* r = ui_list_add(&L.list, UI_ROW_OPTION, id, S(label), desc >= 0 ? S(desc) : NULL);
  SDL_strlcpy(r->value, value, sizeof(r->value));
  r->keepDesc = true;
  r->dim = dim;
}

static void toggle(int id, int label, int desc, const char* key) { option(id, label, desc, onOff(on(key)), false); }

static void section(int title) { ui_list_add(&L.list, UI_ROW_SECTION, 0, S(title), NULL); }

static UiRow* noteRow(const char* text, float size, UiColor c) {
  UiRow* r = ui_list_add(&L.list, UI_ROW_NOTE, 0, text, NULL);
  r->noteSize = size;
  r->noteColor = c;
  return r;
}

static UiRow* action(int id, const char* label, const char* desc) {
  UiRow* r = ui_list_add(&L.list, UI_ROW_ACTION, id, label, desc);
  r->keepDesc = true;
  return r;
}

static void buildSettings(void) {
  if(L.steamShown) {
    section(S_section_steam);
    action(R_STEAM, S(L.steamAdded ? S_steam_added : S_steam_add), S(S_steam_add_desc));
  }
  section(S_section_screen);
  {
    int v = !on("full_view") ? 0 : on("tall_road") ? 2 : 1;
    const int names[3] = {S_off, S_view_on, S_view_tall};
    option(R_VIEW, S_setting_view, S_setting_view_desc, S(names[v]), false);
  }
  option(R_MAP, S_setting_map, S_setting_map_desc, S(on("map_top") ? S_pos_top : S_pos_bottom), false);
  option(R_SPEED, S_setting_speed, S_setting_speed_desc, S(on("speed_bottom") ? S_pos_bottom : S_pos_top), false);
  toggle(R_CAMERA, S_setting_camera, S_setting_camera_desc, "camera_smoothing");
  if(L.wideScreen) toggle(R_SIDE, S_setting_side, S_setting_side_desc, "side_by_side");
  {
    int v = !on("net_own_view") ? 0 : on("net_window") ? 2 : 1;
    const int names[3] = {S_netview_both, S_netview_own, S_netview_inset};
    option(R_NETVIEW, S_setting_netview, S_setting_netview_desc, S(names[v]), false);
  }
  section(S_section_assists);
  toggle(R_LAPS, S_setting_laps, S_setting_laps_desc, "lap_counter");
  toggle(R_RIVAL, S_setting_rival, S_setting_rival_desc, "rival_highlight");
  toggle(R_REAR, S_setting_rear, S_setting_rear_desc, "rear_warning");
  toggle(R_GHOST, S_setting_ghost, S_setting_ghost_desc, "ghost");
  toggle(R_BEST, S_setting_best, S_setting_best_desc, "best_times");
  section(S_section_game);
  option(R_LANGUAGE, S_setting_language, S_setting_language_desc, S(on("language") ? S_language_pt : S_language_en), false);
  toggle(R_AUTOSAVE, S_setting_autosave, S_setting_autosave_desc, "auto_save");
  toggle(R_MUSIC, S_setting_music, S_setting_music_desc, "keep_music");
  section(S_section_video);
#ifndef SDL_PLATFORM_IOS
  toggle(R_FULLSCREEN, S_setting_fullscreen, S_setting_fullscreen_desc, "fullscreen");
#endif
  if(L.wideScreen) toggle(R_WIDE, S_setting_wide, S_setting_wide_desc, "wide");
  toggle(R_BLUR, S_setting_blur, S_setting_blur_desc, "blur_fill");
  option(R_ASPECT, S_setting_aspect, S_setting_aspect_desc, S(get("aspect", 0) == 1 ? S_aspect_87 : S_aspect_43), false);
  {
    const int names[3] = {S_filter_sharp, S_filter_smooth, S_filter_scanlines};
    option(R_FILTER, S_setting_filter, S_setting_filter_desc, S(names[SDL_clamp(get("filter", 0), 0, 2)]), false);
  }
  toggle(R_INTEGER, S_setting_integer, S_setting_integer_desc, "integer_scale");
  toggle(R_TV, S_setting_tv, S_setting_tv_desc, "tv_colour");
  section(S_section_performance);
  toggle(R_SMOOTH, S_setting_smooth, S_setting_smooth_desc, "smooth");
  toggle(R_HIGHFPS, S_setting_highfps, S_setting_highfps_desc, "high_fps");
  toggle(R_VSYNC, S_setting_vsync, S_setting_vsync_desc, "vsync");
}

static void buildControls(void) {
  toggle(R_MODERN, S_setting_modern, S_setting_modern_desc, "modern_controls");
  char dz[16];
  SDL_snprintf(dz, sizeof(dz), "%d%%", get("stick_deadzone", 4));
  option(R_DEADZONE, S_setting_deadzone, S_setting_deadzone_desc, dz, false);
  {
    int v = !on("rumble") ? 0 : on("rumble_strong") ? 2 : 1;
    const int names[3] = {S_off, S_rumble_light, S_rumble_strong};
    option(R_RUMBLE, S_setting_rumble, S_setting_rumble_desc, S(names[v]), false);
  }
  section(S_section_pad);
  noteRow(S(S_controls_keys_desc), 13, UI_INK_DIM);
#ifdef SDL_PLATFORM_IOS
  noteRow(S(S_controls_combo_ios), 13, UI_INK_DIM);
#else
  noteRow(S(S_controls_combo), 13, UI_INK_DIM);
#endif
}

static char cheevosHead[300], cheevosProgress[200];

static void buildCheevos(void) {
  if(!cheevos_online()) {
    noteRow(S(S_cheevos_about), 16, UI_INK_DIM);
    noteRow(S(S_cheevos_offline), 15, UI_WARN);
    return;
  }
  if(!L.cheevosUser[0]) {
    noteRow(S(S_cheevos_about), 16, UI_INK_DIM);
    action(R_LOGIN, S(S_cheevos_login), S(S_cheevos_login_desc));
    action(R_SIGNUP, S(S_cheevos_sign_up), S(S_cheevos_sign_up_desc));
    return;
  }
  int g = L.cheevosTab;
  if(!L.romOk[g]) {
    noteRow(S(S_cheevos_no_rom), 16, UI_INK);
  } else {
    cheevosLoadTab();
    char err[200] = "";
    int state = cheevos_game_state(err, sizeof(err));
    if(state == CHEEVOS_GAME_LOADING || state == CHEEVOS_GAME_NONE) {
      noteRow(S(S_cheevos_loading), 16, UI_INK);
    } else if(state == CHEEVOS_GAME_ERROR) {
      noteRow(err[0] ? err : S(S_cheevos_no_answer), 16, UI_INK);
      action(R_RETRY, S(S_cheevos_retry), NULL);
    } else if(state == CHEEVOS_GAME_NO_SET) {
      noteRow(S(S_cheevos_no_set), 16, UI_INK);
    } else {
      static CheevosAch list[96];
      int n = cheevos_list(list, (int) SDL_arraysize(list));
      int unlocked = 0, points = 0, pointsUnlocked = 0;
      for(int i = 0; i < n; i++) {
        points += (int) list[i].points;
        if(list[i].unlocked) { unlocked++; pointsUnlocked += (int) list[i].points; }
      }
      int score = cheevos_score();
      if(score >= 0) SDL_snprintf(cheevosHead, sizeof(cheevosHead), S(S_cheevos_user_line), L.cheevosUser, score);
      else SDL_strlcpy(cheevosHead, L.cheevosUser, sizeof(cheevosHead));
      noteRow(cheevosHead, 16, UI_INK);
      SDL_snprintf(cheevosProgress, sizeof(cheevosProgress), S(S_cheevos_progress), unlocked, n, pointsUnlocked, points);
      UiRow* p = noteRow(cheevosProgress, 14, UI_ACCENT);
      (void) p;
      for(int i = 0; i < n; i++) {
        UiRow* r = ui_list_add(&L.list, UI_ROW_ITEM, R_ACH + i, list[i].title, list[i].description);
        r->keepDesc = true;
        SDL_snprintf(r->value, sizeof(r->value), "%s%u", list[i].unlocked ? "✓  " : "", list[i].points);
        r->alpha = list[i].unlocked ? 1 : 0.75f;
        r->icon = badge(list[i].badge);
      }
    }
  }
  static char outDesc[200];
  SDL_snprintf(outDesc, sizeof(outDesc), S(S_cheevos_logout_desc), L.cheevosUser);
  action(R_LOGOUT, S(L.logoutArmed ? S_cheevos_logout_confirm : S_cheevos_logout), outDesc);
}

static void buildLogin(void) {
  noteRow(S(S_cheevos_note), 14, UI_INK_DIM);
  UiRow* u = ui_list_add(&L.list, UI_ROW_FIELD, R_FIELD_USER, S(S_cheevos_user), NULL);
  SDL_strlcpy(u->value, L.loginUser, sizeof(u->value));
  u->editing = L.editing == R_FIELD_USER;
  UiRow* p = ui_list_add(&L.list, UI_ROW_FIELD, R_FIELD_PASS, S(S_cheevos_password), NULL);
  SDL_strlcpy(p->value, L.loginPass, sizeof(p->value));
  p->secret = true;
  p->editing = L.editing == R_FIELD_PASS;
  bool waiting = cheevos_login_state(NULL, 0) == CHEEVOS_LOGIN_WAITING;
  action(R_LOGIN_GO, S(waiting ? S_cheevos_logging_in : S_cheevos_login_button), NULL);
}

static char netHostLabel[200];
static NetRace races[16];
static char raceLabels[16][160], raceDescs[16][160];
static int raceCount;

static void buildNet(void) {
  noteRow(S(S_net_desc_desktop), 14, UI_INK_DIM);
  SDL_snprintf(netHostLabel, sizeof(netHostLabel), "▶  %s", S(S_net_host));
  char tmp[200];
  SDL_snprintf(tmp, sizeof(tmp), netHostLabel, gameName(L.game));
  SDL_strlcpy(netHostLabel, tmp, sizeof(netHostLabel));
  action(R_HOST, netHostLabel, S(L.romOk[L.game] ? S_net_host_desc : S_net_need_rom));
  section(S_net_found);
  raceCount = L.lobby ? net_lobby_races(races, (int) SDL_arraysize(races)) : 0;
  if(raceCount == 0) noteRow(S(S_net_none), 14, UI_INK_DIM);
  for(int i = 0; i < raceCount; i++) {
    const NetRace* h = &races[i];
    bool known = h->game >= 0 && h->game < NGAMES, have = known && L.romOk[h->game];
    SDL_snprintf(raceLabels[i], sizeof(raceLabels[i]), S(S_net_join), h->name);
    if(have) SDL_snprintf(raceDescs[i], sizeof(raceDescs[i]), "%s  ·  %s", gameName(h->game), h->address);
    else if(known) SDL_snprintf(raceDescs[i], sizeof(raceDescs[i]), S(S_net_join_need), gameName(h->game));
    else SDL_strlcpy(raceDescs[i], h->address, sizeof(raceDescs[i]));
    UiRow* r = ui_list_add(&L.list, UI_ROW_OPTION, R_RACE + i, raceLabels[i], raceDescs[i]);
    r->keepDesc = true;
  }
  section(S_net_join_address);
  UiRow* f = ui_list_add(&L.list, UI_ROW_FIELD, R_JOIN_ADDRESS, S(S_net_join_address), S(S_net_join_address_desc));
  f->keepDesc = true;
  SDL_strlcpy(f->value, L.netAddress, sizeof(f->value));
  f->editing = L.editing == R_JOIN_ADDRESS;
  if(L.netAddress[0]) {
    static char joinLabel[160];
    SDL_snprintf(joinLabel, sizeof(joinLabel), S(S_net_join), L.netAddress);
    action(R_JOIN_GO, joinLabel, NULL);
  }
}

static void buildAbout(void) {
  noteRow(S(S_credits_port), 15, UI_INK);
  section(S_credits_built_on_title);
  noteRow(S(S_credits_built_on), 14, UI_INK_DIM);
  section(S_credits_md_title);  // the Mega Drive game's own credits
  noteRow(S(S_credits_md_port), 15, UI_INK);
  noteRow(S(S_credits_notice), 13, UI_INK_DIM);
  static char src[160], pc[160];
  SDL_snprintf(src, sizeof(src), "↗  %s", S(S_about_source));
  SDL_snprintf(pc, sizeof(pc), "↗  %s", S(S_about_pc_port));
  action(R_SOURCE, src, NULL);
  action(R_PCPORT, pc, NULL);
}

static void buildPage(void) {
  ui_list_begin(&L.list);
  L.list.margin = 20;
  L.list.gap = 8;
  L.list.padY = 12;
  L.list.descOnSelected = false;
  switch(L.page) {
    case P_SETTINGS: buildSettings(); break;
    case P_CONTROLS: buildControls(); break;
    case P_CHEEVOS: buildCheevos(); break;
    case P_LOGIN: buildLogin(); break;
    case P_NET: buildNet(); break;
    case P_ABOUT: buildAbout(); break;
    default: break;
  }
  ui_list_fix_selection(&L.list);
}

static void showPage(Page p) {
  if(L.editing >= 0) { L.editing = -1; SDL_StopTextInput(L.window); }
  if(p == P_NET) startLobby(); else stopLobby();
  if(p == P_CHEEVOS && L.page != P_LOGIN) L.cheevosTab = L.game < NGAMES ? L.game : 0;
  L.page = p;
  L.list.sel = 0;
  L.list.scroll = 0;
  L.list.freeScroll = false;
  L.logoutArmed = false;
  buildPage();
}

static void goBack(void) {
  if(L.editing >= 0) { L.editing = -1; SDL_StopTextInput(L.window); return; }
  if(L.page == P_HOME) {
#ifndef SDL_PLATFORM_IOS
    SDL_Event q = {.type = SDL_EVENT_QUIT};
    SDL_PushEvent(&q);
#endif
    return;
  }
  Page from = L.page;
  if(from == P_LOGIN) { showPage(P_CHEEVOS); return; }
  showPage(P_HOME);
  L.homeFocus = from == P_SETTINGS ? H_SETTINGS : from == P_CONTROLS ? H_CONTROLS : from == P_CHEEVOS ? H_CHEEVOS
              : from == P_NET ? H_NET : H_ABOUT;
}

static void setGame(int g) {
  g = (g + NGAMES) % NGAMES;
  if(g == L.game) return;
  L.game = g;
  saveLauncher();
}

static int wrap(int v, int n) { return ((v % n) + n) % n; }

static void startEditing(int id) {
  L.editing = id;
  SDL_StartTextInput(L.window);
}

// A row chosen (A, Enter, a click) or stepped (◀ ▶): dir -1 or +1.
static void rowActivate(int id, int dir, bool chosen) {
  int s = dir < 0 ? -1 : 1;
  switch(id) {
    case R_STEAM: if(chosen) addToSteam(); return;
    case R_VIEW: {
      int v = wrap((!on("full_view") ? 0 : on("tall_road") ? 2 : 1) + s, 3);
      put("full_view", v > 0);
      put("tall_road", v == 2);
      break;
    }
    case R_MAP: put("map_top", !on("map_top")); break;
    case R_SPEED: put("speed_bottom", !on("speed_bottom")); break;
    case R_SIDE: put("side_by_side", !on("side_by_side")); break;
    case R_NETVIEW: {
      int v = wrap((!on("net_own_view") ? 0 : on("net_window") ? 2 : 1) + s, 3);
      put("net_own_view", v > 0);
      put("net_window", v == 2);
      break;
    }
    case R_LAPS: put("lap_counter", !on("lap_counter")); break;
    case R_RIVAL: put("rival_highlight", !on("rival_highlight")); break;
    case R_REAR: put("rear_warning", !on("rear_warning")); break;
    case R_CAMERA: put("camera_smoothing", !on("camera_smoothing")); break;
    case R_GHOST: put("ghost", !on("ghost")); break;
    case R_BEST: put("best_times", !on("best_times")); break;
    case R_LANGUAGE: put("language", !on("language")); ui_portuguese = on("language"); break;
    case R_AUTOSAVE: put("auto_save", !on("auto_save")); break;
    case R_MUSIC: put("keep_music", !on("keep_music")); break;
    case R_FULLSCREEN: put("fullscreen", !on("fullscreen")); break;
    case R_WIDE: put("wide", !on("wide")); break;
    case R_BLUR: put("blur_fill", !on("blur_fill")); break;
    case R_ASPECT: put("aspect", get("aspect", 0) == 1 ? 0 : 1); break;
    case R_FILTER: put("filter", wrap(get("filter", 0) + s, 3)); break;
    case R_INTEGER: put("integer_scale", !on("integer_scale")); break;
    case R_TV: put("tv_colour", !on("tv_colour")); break;
    case R_SMOOTH: put("smooth", !on("smooth")); if(!on("smooth")) put("high_fps", 0); break;
    case R_HIGHFPS: put("high_fps", !on("high_fps")); if(on("high_fps")) put("smooth", 1); break;
    case R_VSYNC: put("vsync", !on("vsync")); break;
    case R_MODERN: put("modern_controls", !on("modern_controls")); break;
    case R_DEADZONE: {
      int cur = get("stick_deadzone", 4), i = 0, n = (int) SDL_arraysize(kDeadZones);
      while(i < n - 1 && kDeadZones[i] < cur) i++;
      put("stick_deadzone", kDeadZones[SDL_clamp(i + s, 0, n - 1)]);
      break;
    }
    case R_RUMBLE: {
      int v = wrap((!on("rumble") ? 0 : on("rumble_strong") ? 2 : 1) + s, 3);
      put("rumble", v > 0);
      put("rumble_strong", v == 2);
      break;
    }
    case R_LOGIN: if(chosen) { L.loginPass[0] = 0; showPage(P_LOGIN); } return;
    case R_SIGNUP: if(chosen) openLink(SIGNUP_URL); return;
    case R_RETRY: if(chosen) L.cheevosLoadedGame = -1; return;
    case R_LOGOUT:
      if(!chosen) return;
      if(!L.logoutArmed) { L.logoutArmed = true; return; }
      L.logoutArmed = false;
      cheevosLogout();
      return;
    case R_FIELD_USER: case R_FIELD_PASS: case R_JOIN_ADDRESS:
      if(chosen) { if(L.editing == id) { L.editing = -1; SDL_StopTextInput(L.window); } else startEditing(id); }
      return;
    case R_LOGIN_GO: if(chosen) cheevosLoginSubmit(); return;
    case R_HOST: if(chosen) play("host"); return;
    case R_JOIN_GO: if(chosen && L.netAddress[0]) play(L.netAddress); return;
    case R_SOURCE: if(chosen) openLink(GITHUB_URL); return;
    case R_PCPORT: if(chosen) openLink(PCPORT_URL); return;
    default:
      if(id >= R_RACE && id < R_RACE + 16 && chosen) {
        const NetRace* h = &races[id - R_RACE];
        if(h->game >= 0 && h->game < NGAMES && L.romOk[h->game]) {
          char where[96];
          SDL_snprintf(where, sizeof(where), "%s:%d", h->address, h->port);
          L.game = h->game;
          play(where);
        } else {
          char msg[200];
          SDL_snprintf(msg, sizeof(msg), S(S_net_join_need), h->game >= 0 && h->game < NGAMES ? gameName(h->game) : "?");
          note(false, msg);
        }
      }
      return;
  }
  saveSettings();
}

static void homeActivate(int f) {
  if(f < H_PLAY) {
    setGame(f - H_CHIP0);
    if(!L.romOk[L.game]) chooseFile();
    return;
  }
  switch(f) {
    case H_PLAY: if(L.romOk[L.game]) play(NULL); else chooseFile(); break;
    case H_SETTINGS: showPage(P_SETTINGS); break;
    case H_CONTROLS: showPage(P_CONTROLS); break;
    case H_CHEEVOS: showPage(P_CHEEVOS); break;
    case H_NET: showPage(P_NET); break;
    case H_ROMS: chooseFile(); break;
    case H_ABOUT: showPage(P_ABOUT); break;
    case H_GITHUB: openLink(GITHUB_URL); break;
    case H_YOUTUBE: openLink(YOUTUBE_URL); break;
  }
}

static void choose(int dir) {
  if(L.page == P_HOME) homeActivate(L.homeFocus);
  else if(L.list.sel >= 0) rowActivate(L.list.rows[L.list.sel].id, dir, true);
}

// A direction: 0 up, 1 down, 2 left, 3 right.
static void direction(int dir) {
  if(L.page == P_HOME) {
    if(!L.homeFocusShown) { L.homeFocusShown = true; return; }
    L.homeFocus = ui_nav(L.homeRect, NULL, H_COUNT, L.homeFocus, dir);
    return;
  }
  if(dir < 2) { ui_list_move(&L.list, dir == 0 ? -1 : 1); return; }
  if(L.list.sel >= 0 && L.list.rows[L.list.sel].kind == UI_ROW_OPTION && L.list.rows[L.list.sel].value[0])
    rowActivate(L.list.rows[L.list.sel].id, dir == 2 ? -1 : 1, false);
}

static void shoulder(int d) {
  if(L.page == P_HOME) setGame(L.game + d);
  else if(L.page == P_CHEEVOS && L.cheevosUser[0]) {
    L.cheevosTab = wrap(L.cheevosTab + d, NGAMES);
    L.list.sel = 0;
    L.list.scroll = 0;
  }
}

// ---- Drawing -------------------------------------------------------------------------------

static float W, H;  // the screen, pixels

static bool anyPad(void) { return L.pads[0] || L.pads[1] || L.pads[2] || L.pads[3]; }

static void drawHeader(void) {
  float x = dp(32), y = dp(20);
  SDL_Texture* logo = ui_image(UI_IMG_LOGO);
  if(logo) SDL_SetTextureScaleMode(logo, SDL_SCALEMODE_NEAREST);
  ui_picture(logo, (SDL_FRect) {x, y, dp(42), dp(42)}, 1);
  float cy = y + dp(21);
  float nx = x + dp(42) + dp(12);
  nx += ui_text(nx, cy - ui_line(24) / 2, 24, true, UI_INK, "TP4Droid");
  ui_text_spaced(nx + dp(10), cy - ui_line(13) / 2 + dp(3), 13, true, 0.2f, UI_ACCENT, S(S_tagline));
  // The game's ROM status on the right.
  char status[200];
  bool ready = L.romOk[L.game];
  SDL_snprintf(status, sizeof(status), S(ready ? S_status_ready : S_status_missing), gameName(L.game));
  float sw = ui_text_width(14, false, status), right = W - dp(32);
  ui_text(right - sw, cy - ui_line(14) / 2, 14, false, UI_INK_DIM, status);
  float dw = ui_text_width(12, false, "●");
  ui_text(right - sw - dp(8) - dw, cy - ui_line(12) / 2, 12, false, ready ? UI_OK : UI_WARN, "●");
}

static float footerTop(void) { return H - dp(16) - (ui_line(13) + dp(10)); }

// A footer link: an icon and a word on a small card.
static float footerLink(float x, float y, int which, bool focus, SDL_FRect* out) {
  const char* label = which == H_GITHUB ? S(S_link_github) : S(S_link_youtube);
  float iconW = which == H_GITHUB ? dp(16) : dp(22);
  float w = dp(10) + iconW + dp(7) + ui_text_width(13, true, label) + dp(12), h = ui_line(13) + dp(10);
  SDL_FRect r = {x, y, w, h};
  *out = r;
  ui_rrect(r, dp(16), focus ? UI_CARD_FOCUS : UI_CARD);
  if(focus) ui_rrect_stroke(r, dp(16), dp(3), UI_ACCENT);
  float iy = y + (h - dp(16)) / 2;
  if(which == H_GITHUB) {
    SDL_Texture* gh = ui_image(UI_IMG_GITHUB);
    if(gh) {
      UiColor c = focus ? UI_TEXT_ON_FOCUS : UI_INK;
      SDL_SetTextureColorMod(gh, c.r, c.g, c.b);
      ui_picture(gh, (SDL_FRect) {x + dp(10), iy, dp(16), dp(16)}, 1);
      SDL_SetTextureColorMod(gh, 255, 255, 255);
    }
  } else {
    ui_youtube((SDL_FRect) {x + dp(10), iy, dp(22), dp(16)});
  }
  ui_text(x + dp(10) + iconW + dp(7), y + dp(5), 13, true, focus ? UI_TEXT_ON_FOCUS : UI_INK, label);
  return w;
}

static void drawFooter(void) {
  float y = footerTop(), h = ui_line(13) + dp(10), ty = y + (h - ui_line(13)) / 2;
  float x = dp(32);
  // The hints for the controller, or the keyboard.
  const char* pairs[12];
  int n = 0;
  bool list = L.page != P_HOME;
  bool change = L.page == P_SETTINGS || L.page == P_CONTROLS;
  // A controller's buttons while one is in use (or connected and the keyboard untouched).
  bool pad = L.usingPad || (anyPad() && !L.keyboardUsed);
  pairs[n++] = pad ? "✥" : S(S_hint_keys_move); pairs[n++] = S(S_hint_move);
  pairs[n++] = pad ? "A" : S(S_hint_keys_select); pairs[n++] = S(S_hint_select);
  if(change) { pairs[n++] = "◀▶"; pairs[n++] = S(S_hint_change); }
  if(!list || L.page == P_CHEEVOS) { pairs[n++] = pad ? "LB RB" : S(S_hint_keys_game); pairs[n++] = S(S_hint_game); }
#ifdef SDL_PLATFORM_IOS
  pairs[n++] = pad ? "B" : S(S_hint_keys_back); pairs[n++] = S(S_hint_back);
  if(!pad || !list) n -= 2;  // nothing to quit to on an iPhone
  if(!pad) n = 0;  // touch: no hints
#else
  pairs[n++] = pad ? "B" : S(S_hint_keys_back); pairs[n++] = S(list ? S_hint_back : S_hint_quit);
#endif
  pairs[n] = NULL;
  float hintsW = ui_hints(x, ty, 13, pairs, true);
  // The links and the version on the right; the credit before them.
  char ver[32];
  SDL_snprintf(ver, sizeof(ver), "v%s", TG_APP_VERSION);
  float right = W - dp(32);
  float vw = ui_text_width(12, false, ver);
  ui_text(right - vw, y + (h - ui_line(12)) / 2, 12, false, UI_INK_DIM, ver);
  right -= vw + dp(6);
  float ytw = dp(10) + dp(22) + dp(7) + ui_text_width(13, true, S(S_link_youtube)) + dp(12);
  footerLink(right - ytw, y, H_YOUTUBE, L.page == P_HOME && L.homeFocusShown && L.homeFocus == H_YOUTUBE, &L.homeRect[H_YOUTUBE]);
  right -= ytw + dp(6);
  float ghw = dp(10) + dp(16) + dp(7) + ui_text_width(13, true, S(S_link_github)) + dp(12);
  footerLink(right - ghw, y, H_GITHUB, L.page == P_HOME && L.homeFocusShown && L.homeFocus == H_GITHUB, &L.homeRect[H_GITHUB]);
  right -= ghw + dp(6) + dp(10);
  // "Port by cricastrocoli", the name in bold.
  const char* made = S(S_made_by);
  const char* name = strrchr(made, ' ');
  if(name) {
    float nw = ui_text_width(13, true, name + 1), pw = ui_text_width(13, false, made) - ui_text_width(13, false, name + 1);
    float left = right - nw - pw;
    if(left > x + hintsW) {
      char lead[160];
      SDL_snprintf(lead, sizeof(lead), "%.*s", (int) (name + 1 - made), made);
      ui_text(left, ty, 13, false, UI_INK_DIM, lead);
      ui_text(right - nw, ty, 13, true, UI_INK_DIM, name + 1);
    }
  }
}

// The size (at most max, in half steps) at which text measuring width at max fits in avail.
static float fitSize(float max, float width, float avail) {
  if(width <= avail || width <= 0) return max;
  return SDL_floorf(max * avail / width * 2) / 2;
}

static float longestWord(float size, const char* s) {
  float best = 0;
  char word[128];
  while(*s) {
    size_t n = strcspn(s, " ");
    SDL_snprintf(word, sizeof(word), "%.*s", (int) SDL_min(n, sizeof(word) - 1), s);
    best = SDL_max(best, ui_text_width(size, false, word));
    s += n;
    while(*s == ' ') s++;
  }
  return best;
}

// Up to two lines, broken between words, each centred in w; returns their height.
static float centredLines(float x, float y, float w, float size, UiColor c, const char* s, bool draw) {
  char line[160] = "";
  int lines = 0;
  while(*s && lines < 2) {
    size_t n = strcspn(s, " ");
    char next[160];
    SDL_snprintf(next, sizeof(next), "%s%s%.*s", line, line[0] ? " " : "", (int) n, s);
    if(line[0] && ui_text_width(size, false, next) > w) {
      if(draw) ui_text(x + (w - ui_text_width(size, false, line)) / 2, y + lines * ui_line(size), size, false, c, line);
      lines++;
      line[0] = 0;
      continue;  // the word starts the next line
    }
    SDL_strlcpy(line, next, sizeof(line));
    s += n;
    while(*s == ' ') s++;
  }
  if(line[0] && lines < 2) {
    if(draw) ui_text(x + (w - ui_text_width(size, false, line)) / 2, y + lines * ui_line(size), size, false, c, line);
    lines++;
  }
  return lines * ui_line(size);
}

// A home card: big (Play) or small; icon a symbol.
// Whether a small card's words fit beside its icon (a title down to 16, words whole).
static bool fitsBeside(SDL_FRect r, const char* title, const char* sub, const char* icon, bool compact) {
  float side = compact ? dp(12) : dp(18), gap = compact ? dp(10) : dp(14);
  float beside = r.w - 2 * side - ui_text_width(24, false, icon) - gap;
  return fitSize(19, ui_text_width(19, true, title), beside) >= 16 && longestWord(13, sub) <= beside;
}

static void card(SDL_FRect r, const char* title, const char* sub, const char* icon, bool big, bool focus, bool compact, bool stacked) {
  SDL_FRect shown = focus ? (SDL_FRect) {r.x - r.w * 0.01f, r.y - r.h * 0.01f, r.w * 1.02f, r.h * 1.02f} : r;
  ui_rrect(shown, dp(16), focus ? UI_CARD_FOCUS : UI_CARD);
  if(focus) ui_rrect_stroke(shown, dp(16), dp(3), UI_ACCENT);
  UiColor ink = focus ? UI_TEXT_ON_FOCUS : UI_INK, dim = focus ? UI_TEXT_ON_FOCUS : UI_INK_DIM, accent = focus ? UI_ACCENT_DARK : UI_ACCENT;
  if(big) {
    float pl = dp(22), pr = dp(18), pt = dp(14), pb = dp(16);
    ui_text(r.x + pl, r.y + pt, 34, false, accent, icon);
    float tsize = SDL_strlen(title) > 12 ? 26 : 32;
    float w = r.w - pl - pr;
    float subH = ui_wrap(0, 0, w, 15, false, dim, sub, 2, false);
    float titleH = ui_wrap(0, 0, w, tsize, true, ink, title, 2, false);
    float y = r.y + r.h - pb - subH - titleH;
    ui_wrap(r.x + pl, y, w, tsize, true, ink, title, 2, true);
    ui_wrap(r.x + pl, y + titleH, w, 15, false, dim, sub, 2, true);
    return;
  }
  // Small: the icon beside the words when they fit there whole (a smaller title is fine),
  // else stacked: icon, title, words; never a word cut.
  float side = compact ? dp(12) : dp(18), gap = compact ? dp(10) : dp(14);
  float iconW = ui_text_width(24, false, icon);
  float beside = r.w - 2 * side - iconW - gap;
  float title19 = ui_text_width(19, true, title), word13 = longestWord(13, sub);
  float tsize = fitSize(19, title19, beside);
  if(!stacked) {
    float tw = SDL_min(beside, SDL_max(ui_text_width(tsize, true, title), SDL_min(beside, ui_text_width(13, false, sub))));
    float subH = ui_wrap(0, 0, tw, 13, false, dim, sub, 2, false);
    float textH = ui_line(tsize) + subH;
    float gx = r.x + (r.w - (iconW + gap + tw)) / 2;
    ui_text(gx, r.y + (r.h - ui_line(24)) / 2, 24, false, accent, icon);
    float ty = r.y + (r.h - textH) / 2;
    ui_text(gx + iconW + gap, ty, tsize, true, ink, title);
    ui_wrap(gx + iconW + gap, ty + ui_line(tsize), tw, 13, false, dim, sub, 2, true);
    return;
  }
  float w = r.w - 2 * dp(10);
  tsize = fitSize(18, title19 * 18 / 19, w);
  float ssize = fitSize(13, word13, w);
  float isize = 20;
  float subH = centredLines(0, 0, w, ssize, dim, sub, false);
  float h = ui_line(isize) + ui_line(tsize) + subH;
  float y = r.y + SDL_max(dp(4), (r.h - h) / 2);
  float iw = ui_text_width(isize, false, icon);
  ui_text(r.x + (r.w - iw) / 2, y, isize, false, accent, icon);
  y += ui_line(isize);
  float tw = ui_text_width(tsize, true, title);
  ui_text(r.x + (r.w - tw) / 2, y, tsize, true, ink, title);
  y += ui_line(tsize);
  centredLines(r.x + dp(10), y, w, ssize, dim, sub, true);
}

static void drawHome(SDL_FRect area) {
  bool ready = L.romOk[L.game];
  float W2 = area.w;
  bool compact = W2 / ui_dp < 700;
  float chipH = ui_line(14) + dp(10);
  float total = ui_line(34) + dp(4) + ui_line(15) + dp(10) + chipH + dp(18) + dp(210);
  float y = area.y + SDL_max(0.0f, (area.h - total) / 2);
  char title[160];
  SDL_snprintf(title, sizeof(title), ready ? "%s" : S(S_home_missing), gameName(L.game));
  ui_text(area.x, y, 34, true, UI_INK, title);
  y += ui_line(34) + dp(4);
#ifdef SDL_PLATFORM_IOS
  const char* sub = S(ready ? S_home_ready_sub : S_home_missing_sub);
#else
  const char* sub = S(ready ? S_home_ready_sub : S_home_missing_sub_drop);
#endif
  ui_text_fit(area.x, y, W2, 15, false, UI_INK_DIM, sub);
  y += ui_line(15) + dp(10);
  bool show = L.homeFocusShown;
  float cx = area.x;
  for(int g = 0; g < NGAMES; g++) {
    char name[80];
    SDL_snprintf(name, sizeof(name), "%s%s", gameName(g), L.romOk[g] ? "" : "  ⤓");
    cx += ui_chip(cx, y, name, g == L.game, show && L.homeFocus == H_CHIP0 + g, !L.romOk[g], &L.homeRect[H_CHIP0 + g]) + dp(8);
  }
  y += chipH + dp(18);
  float mainW = (W2 - dp(14)) * 1.05f / 3.05f, rightW = W2 - dp(14) - mainW, rx = area.x + mainW + dp(14);
  L.homeRect[H_PLAY] = (SDL_FRect) {area.x, y, mainW, dp(210)};
  card(L.homeRect[H_PLAY], S(ready ? S_play : S_import_rom), S(ready ? S_play_sub : S_import_sub), ready ? "▶" : "⤓", true,
       show && L.homeFocus == H_PLAY, compact, false);
  float tile = (rightW - dp(28)) / 3, unit = (rightW - dp(28)) / 3.2f;
  L.homeRect[H_SETTINGS] = (SDL_FRect) {rx, y, tile, dp(98)};
  L.homeRect[H_CONTROLS] = (SDL_FRect) {rx + tile + dp(14), y, tile, dp(98)};
  L.homeRect[H_CHEEVOS] = (SDL_FRect) {rx + 2 * (tile + dp(14)), y, tile, dp(98)};
  float y2 = y + dp(98) + dp(14);
  L.homeRect[H_NET] = (SDL_FRect) {rx, y2, unit * 1.2f, dp(98)};
  L.homeRect[H_ROMS] = (SDL_FRect) {rx + unit * 1.2f + dp(14), y2, unit, dp(98)};
  L.homeRect[H_ABOUT] = (SDL_FRect) {rx + unit * 2.2f + dp(28), y2, unit, dp(98)};
  static const struct { int f, title, sub; const char* icon; } kTiles[] = {
    {H_SETTINGS, S_settings, S_settings_sub, "⚙"}, {H_CONTROLS, S_controls, S_controls_sub, "✥"},
    {H_CHEEVOS, S_cheevos_title, S_cheevos_sub, "🏆"}, {H_NET, S_net_short, S_net_sub, "⇄"},
    {H_ROMS, S_roms, S_roms_sub, "⤓"}, {H_ABOUT, S_about, S_about_sub, "★"},
  };
  // All stacked when one's words don't fit beside its icon, so the tiles look alike.
  bool stacked = false;
  for(size_t i = 0; i < SDL_arraysize(kTiles); i++)
    if(!fitsBeside(L.homeRect[kTiles[i].f], S(kTiles[i].title), S(kTiles[i].sub), kTiles[i].icon, compact)) stacked = true;
  for(size_t i = 0; i < SDL_arraysize(kTiles); i++)
    card(L.homeRect[kTiles[i].f], S(kTiles[i].title), S(kTiles[i].sub), kTiles[i].icon, false, show && L.homeFocus == kTiles[i].f, compact, stacked);
}

static int pageTitle(void) {
  switch(L.page) {
    case P_SETTINGS: return S_settings;
    case P_CONTROLS: return S_controls;
    case P_CHEEVOS: return S_cheevos_title;
    case P_LOGIN: return S_cheevos_login_title;
    case P_NET: return S_net;
    default: return S_about;
  }
}

static void drawListPage(SDL_FRect area) {
  float y = area.y + dp(14);
  float titleX = area.x + dp(24);
  ui_text(titleX, y, 28, true, UI_INK, S(pageTitle()));
  // A back arrow for a mouse or a finger; it goes while a controller is in use.
  L.backRect = (SDL_FRect) {0, 0, 0, 0};
  if(!L.usingPad) {
    SDL_FRect b = {area.x + area.w - dp(6) - dp(44), y - dp(4), dp(44), dp(44)};
    L.backRect = b;
    ui_rrect(b, dp(22), UI_CARD);
    ui_rrect_stroke(b, dp(22), dp(2), UI_ACCENT);
    float aw = ui_text_width(17, true, "◀");
    ui_text(b.x + (b.w - aw) / 2 - dp(1), b.y + (b.h - ui_line(17)) / 2, 17, true, UI_ACCENT, "◀");
  }
  y += SDL_max(ui_line(28) + dp(8), dp(44) + dp(10) - dp(4));
  if(L.page == P_CHEEVOS && L.cheevosUser[0] && cheevos_online()) {
    // The games as tabs.
    float x = area.x + dp(22);
    for(int g = 0; g < NGAMES; g++) x += ui_chip(x, y, gameName(g), g == L.cheevosTab, false, false, NULL) + dp(8);
    ui_text(x + dp(6), y + dp(5), 13, false, UI_INK_DIM, L.usingPad ? "L1 / R1" : S(S_hint_keys_game));
    y += ui_line(14) + dp(10) + dp(10);
  }
  ui_list_draw(&L.list, (SDL_FRect) {area.x, y, area.w - dp(6), area.y + area.h - y});
}

static void drawMessage(void) {
  if(!L.message[0] || SDL_GetTicks() >= L.messageUntil) return;
  float w = SDL_min(W - dp(80), dp(560));
  float th = ui_wrap(0, 0, w - dp(40), 15, false, UI_INK, L.message, 0, false);
  SDL_FRect r = {(W - w) / 2, footerTop() - dp(14) - th - dp(28), w, th + dp(28)};
  ui_rrect(r, dp(18), (UiColor) {24, 10, 40, 245});
  ui_rrect_stroke(r, dp(18), dp(2), L.messageGood ? UI_OK : UI_WARN);
  ui_wrap(r.x + dp(20), r.y + dp(14), w - dp(40), 15, false, UI_INK, L.message, 0, true);
}

static void drawAll(void) {
  int ow, oh;
  SDL_GetCurrentRenderOutputSize(L.renderer, &ow, &oh);
  W = (float) ow;
  H = (float) oh;
  SDL_SetRenderViewport(L.renderer, NULL);
  ui_frame(W, H);
  ui_background(W, H);
  // A phone's notch and rounded corners: the rest goes inside its safe area (the viewport,
  // which events are converted to as well).
  SDL_Rect safe;
  if(L.window && SDL_GetWindowSafeArea(L.window, &safe)) {
    int ww, wh;
    SDL_GetWindowSize(L.window, &ww, &wh);
    if(ww > 0 && (safe.w < ww || safe.h < wh)) {
      float d = W / (float) ww;
      SDL_Rect v = {(int) (safe.x * d), (int) (safe.y * d), (int) (safe.w * d), (int) (safe.h * d)};
      SDL_SetRenderViewport(L.renderer, &v);
      W = (float) v.w;
      H = (float) v.h;
      ui_frame(W, H);
    }
  }
  drawHeader();
  float top = dp(20) + dp(42) + dp(6), bottom = footerTop() - dp(6);
  SDL_FRect area = {dp(32) + dp(8), top, W - 2 * (dp(32) + dp(8)), bottom - top};
  if(L.page == P_HOME) {
    drawHome(area);
  } else {
    buildPage();
    drawListPage(area);
  }
  drawFooter();
  drawMessage();
}

// ---- Input ---------------------------------------------------------------------------------

static void openPad(SDL_JoystickID id) {
  for(int i = 0; i < 4; i++) if(L.pads[i] == NULL) { L.pads[i] = SDL_OpenGamepad(id); return; }
}

static void closePad(SDL_JoystickID id) {
  for(int i = 0; i < 4; i++) if(L.pads[i] && SDL_GetGamepadID(L.pads[i]) == id) { SDL_CloseGamepad(L.pads[i]); L.pads[i] = NULL; }
  if(!anyPad()) L.usingPad = false;
}

// Held directions (stick or d-pad) repeat: 1 up, 2 down, 3 left, 4 right.
static int padDirection(void) {
  for(int i = 0; i < 4; i++) {
    if(L.pads[i] == NULL) continue;
    Sint16 y = SDL_GetGamepadAxis(L.pads[i], SDL_GAMEPAD_AXIS_LEFTY);
    Sint16 x = SDL_GetGamepadAxis(L.pads[i], SDL_GAMEPAD_AXIS_LEFTX);
    if(SDL_GetGamepadButton(L.pads[i], SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -16000) return 1;
    if(SDL_GetGamepadButton(L.pads[i], SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > 16000) return 2;
    if(SDL_GetGamepadButton(L.pads[i], SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -16000) return 3;
    if(SDL_GetGamepadButton(L.pads[i], SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > 16000) return 4;
  }
  return 0;
}

static void pollPadRepeat(void) {
  int dir = padDirection();
  Uint64 now = SDL_GetTicks();
  if(dir != L.heldDir) {
    L.heldDir = dir;
    if(dir) { L.usingPad = true; direction(dir - 1); L.nextRepeat = now + 380; }
  } else if(dir && now >= L.nextRepeat) {
    direction(dir - 1);
    L.nextRepeat = now + (dir <= 2 ? 110 : 180);
  }
}

// A click or tap at (x, y): right: a right click (back).
static void pointer(float x, float y, bool right) {
  if(L.dialogOpen) return;
  if(right) { goBack(); return; }
  if(L.page == P_HOME) {
    for(int f = 0; f < H_COUNT; f++) if(ui_inside(L.homeRect[f], x, y)) { L.homeFocus = f; homeActivate(f); return; }
    return;
  }
  if(L.backRect.w > 0 && ui_inside(L.backRect, x, y)) { goBack(); return; }
  if(L.page == P_CHEEVOS && L.cheevosUser[0]) {
    // The game tabs.
    float cx = dp(32) + dp(8) + dp(22), cy = dp(20) + dp(42) + dp(6) + dp(14) + SDL_max(ui_line(28) + dp(8), dp(50));
    for(int g = 0; g < NGAMES; g++) {
      float w = ui_chip_width(gameName(g));
      if(ui_inside((SDL_FRect) {cx, cy, w, ui_line(14) + dp(10)}, x, y)) { L.cheevosTab = g; L.list.sel = 0; L.list.scroll = 0; return; }
      cx += w + dp(8);
    }
  }
  bool back = false;
  int i = ui_list_hit(&L.list, x, y, &back);
  if(i >= 0) {
    L.list.sel = i;
    const UiRow* r = &L.list.rows[i];
    if(r->kind == UI_ROW_OPTION && r->value[0]) rowActivate(r->id, back ? -1 : 1, false);
    else rowActivate(r->id, 1, true);
  }
}

static void hover(float x, float y) {
  if(L.page == P_HOME) {
    for(int f = 0; f < H_COUNT; f++) if(ui_inside(L.homeRect[f], x, y)) { L.homeFocus = f; L.homeFocusShown = true; return; }
    return;
  }
  int i = ui_list_hit(&L.list, x, y, NULL);
  if(i >= 0) L.list.sel = i;
}

static char* editedText(size_t* size) {
  if(L.editing == R_FIELD_USER) { *size = sizeof(L.loginUser); return L.loginUser; }
  if(L.editing == R_FIELD_PASS) { *size = sizeof(L.loginPass); return L.loginPass; }
  if(L.editing == R_JOIN_ADDRESS) { *size = sizeof(L.netAddress); return L.netAddress; }
  return NULL;
}

// Typing in a field: Enter goes on (the next field, or logs in).
static bool editKey(SDL_Keycode key) {
  size_t size;
  char* t = editedText(&size);
  if(t == NULL) return false;
  if(key == SDLK_BACKSPACE) {
    size_t n = strlen(t);
    while(n > 0 && ((unsigned char) t[n - 1] & 0xC0) == 0x80) n--;
    if(n > 0) n--;
    t[n] = 0;
    return true;
  }
  if(key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_TAB) {
    int was = L.editing;
    L.editing = -1;
    SDL_StopTextInput(L.window);
    if(was == R_FIELD_USER) { ui_list_select_id(&L.list, R_FIELD_PASS); startEditing(R_FIELD_PASS); }
    else if(was == R_FIELD_PASS) { ui_list_select_id(&L.list, R_LOGIN_GO); if(key != SDLK_TAB) cheevosLoginSubmit(); }
    else if(was == R_JOIN_ADDRESS) { buildPage(); ui_list_select_id(&L.list, R_JOIN_GO); }
    return true;
  }
  if(key == SDLK_ESCAPE) { L.editing = -1; SDL_StopTextInput(L.window); return true; }
  return key != SDLK_UP && key != SDLK_DOWN;
}

static void typed(const char* text) {
  size_t size;
  char* t = editedText(&size);
  if(t) SDL_strlcat(t, text, size);
}

#ifdef TG_LAUNCHER_INPROCESS
bool tg_launcher_run(char* romOut, size_t romSize, SDL_Window** keepWindow, SDL_Renderer** keepRenderer) {
#else
int main(int argc, char** argv) {
  (void) argc;
  (void) argv;
#endif
  SDL_SetAppMetadata("TP4Droid", TG_APP_VERSION, "io.github.cricastrocoli.tp4droid");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
  SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "1");
#ifdef TG_LAUNCHER_INPROCESS
#define LAUNCHER_FAIL return false
#else
#define LAUNCHER_FAIL return 1
#endif
  if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    SDL_Log("TP4Droid: %s", SDL_GetError());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TP4Droid", SDL_GetError(), NULL);
    LAUNCHER_FAIL;
  }
  L.lock = SDL_CreateMutex();
  L.editing = -1;
  L.cheevosLoadedGame = -1;
  tg_launcher_net[0] = 0;
  // TG_LAUNCHER_PREF: another settings folder (for testing).
  char* pref = SDL_getenv("TG_LAUNCHER_PREF") ? SDL_strdup(SDL_getenv("TG_LAUNCHER_PREF")) : SDL_GetPrefPath("topgear-pc", "Top Gear");
  if(pref) {
    SDL_snprintf(L.settingsPath, sizeof(L.settingsPath), "%ssettings.txt", pref);
    SDL_snprintf(L.launcherPath, sizeof(L.launcherPath), "%slauncher.txt", pref);
    SDL_snprintf(L.cheevosPath, sizeof(L.cheevosPath), "%scheevos.txt", pref);
    SDL_free(pref);
  }
  loadSettings();
  findFiles();
  cheevos_read_login(L.cheevosPath, L.cheevosUser, sizeof(L.cheevosUser), L.cheevosToken, sizeof(L.cheevosToken));
  L.homeFocus = H_PLAY;
#ifdef SDL_PLATFORM_LINUX
  L.steamShown = tg_steam_available();
#endif
#ifdef SDL_PLATFORM_IOS
  saveSettings();  // the Files app only lists the app's folder once something is in it
#endif

  Uint64 windowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef SDL_PLATFORM_IOS
  windowFlags |= SDL_WINDOW_FULLSCREEN;
#endif
  // Steam Deck and Steam's Game Mode: the screen, as the game will be.
  if(tg_is_steam_deck() || SDL_getenv("SteamGameId") || SDL_getenv("GAMESCOPE_WAYLAND_DISPLAY")) windowFlags |= SDL_WINDOW_FULLSCREEN;
  // TG_LAUNCHER_SHOT (below) draws into a picture, with no window: TG_LAUNCHER_SIZE=WxH.
  SDL_Surface* shotSurface = NULL;
  if(SDL_getenv("TG_LAUNCHER_SHOT")) {
    int sw = 1280, sh = 800;
    if(SDL_getenv("TG_LAUNCHER_SIZE")) sscanf(SDL_getenv("TG_LAUNCHER_SIZE"), "%dx%d", &sw, &sh);
    shotSurface = SDL_CreateSurface(sw, sh, SDL_PIXELFORMAT_XRGB8888);
    L.renderer = shotSurface ? SDL_CreateSoftwareRenderer(shotSurface) : NULL;
    if(L.renderer == NULL) LAUNCHER_FAIL;
  } else if(!SDL_CreateWindowAndRenderer("TP4Droid", 1280, 720, windowFlags, &L.window, &L.renderer)) {
    SDL_Log("TP4Droid: %s", SDL_GetError());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TP4Droid", SDL_GetError(), NULL);
    LAUNCHER_FAIL;
  }
  if(L.window) SDL_SetWindowMinimumSize(L.window, 640, 360);
  SDL_SetRenderVSync(L.renderer, 1);
  SDL_SetRenderDrawBlendMode(L.renderer, SDL_BLENDMODE_BLEND);
  ui_init(L.renderer);

  // For checking the layout without a display: SDL_VIDEO_DRIVER=offscreen
  // TG_LAUNCHER_SHOT=out.bmp [TG_LAUNCHER_PAGE=n] [TG_LAUNCHER_FOCUS=n] [TG_LAUNCHER_IMPORT=file]
  // saves a picture and quits; TG_LAUNCHER_PLAY=1 presses Play.
  const char* shot = SDL_getenv("TG_LAUNCHER_SHOT");
  if(SDL_getenv("TG_LAUNCHER_IMPORT")) importFile(SDL_getenv("TG_LAUNCHER_IMPORT"));
  if(SDL_getenv("TG_LAUNCHER_PAGE")) showPage((Page) SDL_atoi(SDL_getenv("TG_LAUNCHER_PAGE")));
  if(SDL_getenv("TG_LAUNCHER_FOCUS")) {
    L.homeFocus = L.list.sel = SDL_atoi(SDL_getenv("TG_LAUNCHER_FOCUS"));
    L.homeFocusShown = true;
  }
  if(SDL_getenv("TG_LAUNCHER_PAD")) L.usingPad = true;
  int frames = 0;
  bool running = true;
  while(running) {
    SDL_Event e;
    while(SDL_PollEvent(&e)) {
      SDL_ConvertEventToRenderCoordinates(L.renderer, &e);
      switch(e.type) {
        case SDL_EVENT_QUIT: running = false; break;
        case SDL_EVENT_GAMEPAD_ADDED: openPad(e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_REMOVED: closePad(e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
          if(L.dialogOpen) break;
          L.usingPad = true;
          switch(e.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_SOUTH: choose(1); break;
            case SDL_GAMEPAD_BUTTON_EAST: goBack(); break;
            case SDL_GAMEPAD_BUTTON_START: if(L.page == P_HOME && L.romOk[L.game]) play(NULL); break;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: shoulder(-1); break;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: shoulder(1); break;
          }
          break;
        case SDL_EVENT_TEXT_INPUT:
          typed(e.text.text);
          break;
        case SDL_EVENT_KEY_DOWN:
          if(L.dialogOpen) break;
          L.usingPad = false;
          L.keyboardUsed = true;
          if(L.editing >= 0 && editKey(e.key.key)) break;
          switch(e.key.key) {
            case SDLK_UP: direction(0); break;
            case SDLK_DOWN: direction(1); break;
            case SDLK_LEFT: direction(2); break;
            case SDLK_RIGHT: direction(3); break;
            case SDLK_TAB: direction((e.key.mod & SDL_KMOD_SHIFT) ? 0 : 1); break;
            case SDLK_PAGEUP: shoulder(-1); break;
            case SDLK_PAGEDOWN: shoulder(1); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: L.homeFocusShown = true; choose(1); break;
            case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_AC_BACK: goBack(); break;
          }
          break;
        case SDL_EVENT_MOUSE_MOTION:
          if(L.touchDown) {
            float dy = e.motion.y - L.touchY;
            if(SDL_fabsf(dy) > dp(10)) L.touchDragged = true;
            if(L.touchDragged && L.page != P_HOME) { L.list.freeScroll = true; L.list.scroll = L.touchScroll - dy; }
            break;
          }
#ifndef SDL_PLATFORM_IOS
          if(e.motion.which != SDL_TOUCH_MOUSEID && (SDL_fabsf(e.motion.xrel) + SDL_fabsf(e.motion.yrel)) > 1) {
            L.usingPad = false;
            hover(e.motion.x, e.motion.y);
          }
#endif
          break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
          if(e.button.button == SDL_BUTTON_LEFT) {
            L.touchDown = true;
            L.touchDragged = false;
            L.touchY = e.button.y;
            L.touchScroll = L.list.scroll;
          } else if(e.button.button == SDL_BUTTON_RIGHT) {
            pointer(e.button.x, e.button.y, true);
          }
          break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
          if(e.button.button == SDL_BUTTON_LEFT && L.touchDown) {
            L.touchDown = false;
            if(!L.touchDragged) { L.usingPad = false; pointer(e.button.x, e.button.y, false); }
          }
          break;
        case SDL_EVENT_MOUSE_WHEEL:
          if(L.page != P_HOME) ui_list_wheel(&L.list, -e.wheel.y * dp(40));
          break;
        case SDL_EVENT_DROP_FILE:
          if(e.drop.data) importFile(e.drop.data);
          break;
      }
    }
    SDL_LockMutex(L.lock);
    if(L.pickedReady) {
      L.pickedReady = false;
      char path[2048];
      SDL_strlcpy(path, L.picked, sizeof(path));
      SDL_UnlockMutex(L.lock);
      importFile(path);
    } else {
      SDL_UnlockMutex(L.lock);
    }
    if(!L.dialogOpen) pollPadRepeat();
    cheevos_idle();
    cheevosPollLogin();
    drawAll();
    if(SDL_getenv("TG_LAUNCHER_PLAY") && ++frames == 30) play(NULL);  // testing: press Play
    if(shot && ++frames == 45) {
      SDL_FlushRenderer(L.renderer);
      SDL_SaveBMP(shotSurface, shot);
      running = false;
    }
    SDL_RenderPresent(L.renderer);
  }
  stopLobby();
  if(L.editing >= 0) SDL_StopTextInput(L.window);
  cheevos_stop();
  for(int i = 0; i < 4; i++) if(L.pads[i]) { SDL_CloseGamepad(L.pads[i]); L.pads[i] = NULL; }
  for(size_t i = 0; i < SDL_arraysize(badges); i++) {
    if(badges[i].tex) SDL_DestroyTexture(badges[i].tex);
    badges[i] = (Badge) {0};
  }
  ui_quit();
#ifdef TG_LAUNCHER_INPROCESS
  if(L.started && keepWindow && keepRenderer) {
    // The game takes over this window, as it is (full screen or not), with the renderer
    // back to plain settings.
    SDL_SetRenderViewport(L.renderer, NULL);
    SDL_SetRenderLogicalPresentation(L.renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderDrawBlendMode(L.renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(L.renderer, 0, 0, 0, 255);
    SDL_RenderClear(L.renderer);
    SDL_RenderPresent(L.renderer);
    *keepWindow = L.window;
    *keepRenderer = L.renderer;
  } else {
    SDL_DestroyRenderer(L.renderer);
    if(L.window) SDL_DestroyWindow(L.window);
  }
  L.renderer = NULL;
  L.window = NULL;
  SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  if(!L.started) return false;
  SDL_strlcpy(romOut, L.romPath[L.game], romSize);
  return true;
#else
  if(shotSurface) SDL_DestroySurface(shotSurface);
  SDL_Quit();
  return 0;
#endif
}
