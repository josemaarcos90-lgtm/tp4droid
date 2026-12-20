// Windows (and desktop) frontend: window, fullscreen, scaling, keyboard, gamepads, audio.
//
// Every session is recorded to recordings/ next to the executable: the inputs (which
// replay exactly, for regression tests) and which parts of the ROM ran (for the
// disassembly). Command line: topgear [rom] [--no-record] [--replay file.txt]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "cheevos.h"
#include "coverage.h"
#include "game.h"
#include "input_script.h"
#include "md/md_music.h"
#include "md/md_rumble.h"
#include "rear_warning.h"
#include "netplay.h"
#include "port/port.h"
#include "rom.h"
#include "sha256.h"
#include "steamdeck.h"
#ifndef __ANDROID__
#include "ui.h"
#endif
#if defined(SDL_PLATFORM_IOS) || defined(TG_LAUNCHER_INPROCESS)
#include "launcher.h"
#endif
#ifdef __ANDROID__
#include "romzip.h"
#endif

#ifdef SDL_PLATFORM_IOS
// iPhone / iPad (ios/): the ROMs, settings and saves all live in the app's Documents folder,
// which the Files app shows; on-screen buttons while no controller is connected.
#include "ios_support.h"
#define SDL_GetBasePath tg_ios_base_path
#define SDL_GetPrefPath tg_ios_pref_path
#endif

#ifdef __ANDROID__
#include <zlib.h>
// Android has no folder "next to the program": the ROM, controls.txt and recordings live in
// the app's own folder on the shared storage (Android/data/<app>/files/), which adb and file
// managers can reach without any permission.
static const char* androidBasePath(void) {
  static char path[1024];
  if(path[0] == 0) {
    const char* ext = SDL_GetAndroidExternalStoragePath();
    if(ext == NULL) {
      char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
      SDL_strlcpy(path, pref ? pref : "./", sizeof(path));
      SDL_free(pref);
    } else {
      SDL_snprintf(path, sizeof(path), "%s/", ext);
    }
  }
  return path;
}
#define SDL_GetBasePath androidBasePath
// Settings, progress and ghosts go in the same folder, where they can be seen and edited.
static char* androidPrefPath(const char* org, const char* app) {
  (void) org; (void) app;
  return SDL_strdup(androidBasePath());
}
#define SDL_GetPrefPath androidPrefPath

#include <jni.h>
// The launcher's touch controls (GameActivity / TouchControls): the SNES buttons held on the
// screen, as a TG_BTN_* mask for player 1, and a request to open the options menu.
static SDL_AtomicInt touchButtons, touchMenu, touchShown;
JNIEXPORT void JNICALL Java_io_github_cricastrocoli_tp4droid_GameActivity_nativeTouchShown(JNIEnv* env, jclass cls, jboolean shown) {
  (void) env;
  (void) cls;
  SDL_SetAtomicInt(&touchShown, shown);
}
JNIEXPORT void JNICALL Java_io_github_cricastrocoli_tp4droid_GameActivity_nativeTouch(JNIEnv* env, jclass cls, jint mask) {
  (void) env; (void) cls;
  SDL_SetAtomicInt(&touchButtons, mask);
}
JNIEXPORT void JNICALL Java_io_github_cricastrocoli_tp4droid_GameActivity_nativeMenu(JNIEnv* env, jclass cls) {
  (void) env; (void) cls;
  SDL_SetAtomicInt(&touchMenu, 1);
}

// The device's own vibrator, for playing by touch (no controller to rumble):
// GameActivity.vibrate(ms, strength 0..1).
static void androidVibrate(int ms, float strength) {
  JNIEnv* env = (JNIEnv*) SDL_GetAndroidJNIEnv();
  jobject activity = (jobject) SDL_GetAndroidActivity();
  if(env == NULL || activity == NULL) return;
  jclass cls = (*env)->GetObjectClass(env, activity);
  jmethodID m = (*env)->GetMethodID(env, cls, "vibrate", "(IF)V");
  if(m) (*env)->CallVoidMethod(env, activity, m, (jint) ms, (jfloat) strength);
  if((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, activity);
}

// The options menu and the 2-player race's screens are the launcher's own look, drawn by
// GameActivity (GameMenu.java) over the game: the game opens them, and they send back the
// options changed ("name value" lines) and what to do next.
enum { MENU_NONE, MENU_RESUME, MENU_RESET, MENU_QUIT, MENU_CONTINUE, MENU_CRASH_REPORT };
static SDL_SpinLock menuChangesLock;
static char menuChanges[1024];
static SDL_AtomicInt menuAction;
JNIEXPORT void JNICALL Java_io_github_cricastrocoli_tp4droid_GameActivity_nativeMenuSet(JNIEnv* env, jclass cls, jstring name, jint value) {
  (void) cls;
  const char* n = (*env)->GetStringUTFChars(env, name, NULL);
  if(n == NULL) return;
  char line[64];
  snprintf(line, sizeof(line), "%s %d\n", n, (int) value);
  (*env)->ReleaseStringUTFChars(env, name, n);
  SDL_LockSpinlock(&menuChangesLock);
  if(strlen(menuChanges) + strlen(line) < sizeof(menuChanges)) SDL_strlcat(menuChanges, line, sizeof(menuChanges));
  SDL_UnlockSpinlock(&menuChangesLock);
}
JNIEXPORT void JNICALL Java_io_github_cricastrocoli_tp4droid_GameActivity_nativeMenuAction(JNIEnv* env, jclass cls, jint action) {
  (void) env; (void) cls;
  SDL_SetAtomicInt(&menuAction, action);
}
// A login from the game's menu: the achievements start (src/cheevos.c).
static SDL_AtomicInt cheevosLogin;
JNIEXPORT void JNICALL Java_io_github_cricastrocoli_tp4droid_GameActivity_nativeCheevosStart(JNIEnv* env, jclass cls) {
  (void) env; (void) cls;
  SDL_SetAtomicInt(&cheevosLogin, 1);
}

// GameActivity.<method>(String, String, int, int).
static void androidCall(const char* method, const char* a, const char* b, int x, int y) {
  JNIEnv* env = (JNIEnv*) SDL_GetAndroidJNIEnv();
  jobject activity = (jobject) SDL_GetAndroidActivity();
  if(env == NULL || activity == NULL) return;
  jclass cls = (*env)->GetObjectClass(env, activity);
  jmethodID m = (*env)->GetMethodID(env, cls, method, "(Ljava/lang/String;Ljava/lang/String;II)V");
  jstring ja = (*env)->NewStringUTF(env, a ? a : "");
  jstring jb = (*env)->NewStringUTF(env, b ? b : "");
  if(m) (*env)->CallVoidMethod(env, activity, m, ja, jb, (jint) x, (jint) y);
  if((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  (*env)->DeleteLocalRef(env, ja);
  (*env)->DeleteLocalRef(env, jb);
  (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, activity);
}
#endif

#define SNES_W 256
#define SNES_H 224
// NTSC SNES: 21.477272 MHz master clock / (1364 * 262 clocks per frame).
#define FRAME_NS (1000000000.0 * 1364.0 * 262.0 / 21477272.0)
#define AUDIO_RATE 48000

typedef enum { ASPECT_4_3, ASPECT_8_7, ASPECT_COUNT } AspectMode;
static const char* aspectNames[] = {"4:3 (TV)", "8:7 (square pixels)"};
// Display filters (F4): sharp pixels, sharp-bilinear (pixels scaled up by a whole number,
// then smoothly to the window, so they stay crisp without uneven widths), or scanlines.
typedef enum { FILTER_SHARP, FILTER_SMOOTH, FILTER_SCANLINES, FILTER_COUNT } FilterMode;
static const char* filterNames[] = {"sharp", "sharp-bilinear", "scanlines"};

static struct {
  SDL_Window* window;
  SDL_Renderer* renderer;
  SDL_Texture* texture;
  SDL_AudioStream* audio;
  SDL_Gamepad* pads[2];
  TgGame* game;
  bool fullscreen;
  bool integerScale;
  AspectMode aspect;
  FilterMode filter;
  bool rumble;  // controller rumble in races (F8, --rumble)
  bool rumbleStrong;  // stronger and longer rumble (Android launcher's "Strong")
  bool keepMusic;  // Top Gear 2: the music plays on under the sound effects (--keep-music)
  bool keepMusicOk;  // ...and it's this game
  bool mdMusic;  // Top Gear 2: the Mega Drive version's music (its ROM next to the game's)
  bool mdMix;    // the Mega Drive Top Gear 2: races' music with their sound effects
  const uint8_t* mdGameRom;  // the Mega Drive Top Gear 2's own ROM, when that is the game
  bool md;       // the game is the Mega Drive Top Gear 2
  bool mdActive;  // ...playing now
  uint8_t* mdRom;  // that ROM (NULL: none, or not Top Gear 2)
  size_t mdRomSize;
  bool tvColour;  // colours as a TV showed them (a CRT's deeper gamma, a little more saturation) rather than exact
  SDL_Texture* upscaled;  // sharp-bilinear's intermediate picture
  int upscaledFactor, upscaledW;
  SDL_Texture* wideTexture;  // the widescreen picture, wideTextureW x 224
  int wideTextureW;
  uint16_t keys[3];  // keyboard state per player
  uint32_t frame;  // frames run since power-on
  // recording
  FILE* record;
  uint32_t recorded[3];
  bool resetRequested;
  bool crashReportRequested;  // the options menu asked for a crash report (crashReportSave)
  bool continueRequested;  // with resetRequested: carry the championship on from its checkpoint
  bool audioPaused;  // while the menu shows
  // Netplay (src/netplay.c): a two-player race with another device on the network.
  bool net;
  bool netSettingsApplied;  // guest: the host's options are in place
  TgCoverage* coverage;
  char coveragePath[2400];
  // replay
  TgInputScript replay;
  bool replaying;
  bool original;  // the game's own code throughout (--original)
  TgGameId gameId;  // which of the three games the ROM is
  bool plain;  // no Top Gear 1 extras: --original, or Top Gear 2 / 3000 (not there yet)
  bool smoothOk;  // smooth motion: the C port runs the race
  bool highFpsOk;  // high frame rate: the C ports and the Mega Drive game
  bool extrasOk;  // side by side (TG1, TG2 so far)
  bool autoSaveOk;  // auto-save: the C ports (not with --original)
  bool ghostOk;  // the ghost car: the C ports
  bool wideOk;  // widescreen works: the C ports (not with --original)
  bool smooth;  // enhancement: race logic every frame instead of every third (F6, --smooth)
  bool recordedSmooth;
  bool highFps;  // enhancement: in-between frames at the display's rate (Shift+F6, --high-fps)
  int recordedHighFps;  // as written to the recording (off at its start, as replays take it)
  bool vsync;  // wait for the display's refresh before showing a picture (Tab menu, --no-vsync); on by default
  bool vsyncNow;  // what the renderer was last set to
  bool fullView;  // enhancement: 1-player races fill the whole screen (F9, --full-view)
  bool recordedFullView;
  bool tallRoad;  // full view with the road twice as tall, filling the screen (F9 again, --tall-road)
  bool recordedTallRoad;
  bool mapTop;  // full view: the map at the top left instead of above the gear
  bool speedBottom;  // full view: the speedometer and timer at the bottom right
  bool wide;  // enhancement: races drawn as wide as the window (F10, --wide)
  bool camSmooth;  // enhancement (the SNES games): hills move the horizon gently
  bool sideBySide;  // enhancement: 2-player widescreen views side by side (F12, --side-by-side)
  bool recordedSideBySide;
  bool netSolo;  // network races: only this device's player's view, over the whole screen
  bool netInset;  // ... with the other player's in a small window
  SDL_Texture* insetTexture;
  bool insetShown;
  bool ghost;  // enhancement: race against your best race on each course (F1, --ghost)
  bool modernControls;  // analog steering, accelerator and brake in races (TG_STEER_MASK), all three games
  int stickDead;  // modern controls: the stick's dead zone, in % of its travel (1-25)
  bool langPt;  // enhancement (Top Gear): the menus in Portuguese (port/lang.c)
  bool rivalHighlight;  // enhancement (Top Gear): a star over the rival, RIVAL for COMPUTER, its pit stops shown
  bool wideBlank;   // the wide picture's extra columns are all black (menus): shown as 4:3
  bool blurFill;    // 4:3 pictures (menus) over a blurred, darkened copy filling the screen
  SDL_Texture* blurMid;    // its two steps down: 64x56, then 16x14, drawn up smoothly
  SDL_Texture* blurSmall;
  bool lapCounter;  // enhancement (Top Gear): the lap the player is on, always shown
  bool rearWarning;  // enhancement (Top Gear): an arrow for a car closing in from behind
  bool recordedGhost;
  char ghostPath[2400];  // where the best races are kept; empty when there is nowhere
  bool bestTimes;  // enhancement (Top Gear): the course preview shows your own best times
  char bestTimesPath[2400];
  bool autoSave;  // enhancement: countries reached are remembered between sessions (Shift+F1, --auto-save)
  uint8_t saved[3];  // the countries open at each skill level, as saved
  char progressPath[2400];
  char checkpointPath[2400];  // Top Gear: the championship after the last race (auto-save)
  int slot;         // where the championship being played is saved, 1-kSlots; 0: none yet
  int slotBefore;   // ... the one played before it in this session
  int slotReplace;  // the one the next new championship takes (--slot without --continue)
  int slotRaces;    // Top Gear 3000: races run in this championship; -1: not known
  char password2Path[2400];  // Top Gear 2 auto-save: the last country's password
  char settingsPath[2400];  // the options, remembered between sessions
  int recordedWide;
} app;

// Top Gear 1 first; Top Gear 2 and 3000 run too when they are the ROM found (or given).
static const char* defaultRomNames[] = {"Top Gear (USA).sfc", "Top Gear (USA).smc", "topgear.sfc",
                                        "Top Gear 2 (USA).sfc", "Top Gear 3000 (USA).sfc"};

static bool findRom(const char* romArg, TgRom* rom, char* message, size_t messageSize) {
  if(romArg) {
    TgRomStatus status = tg_rom_load_any(romArg, rom);
    if(status == TG_ROM_OK) return true;
    snprintf(message, messageSize, "%s\n\n%s\n\nSHA-256 of your file:\n%s", romArg, tg_rom_status_message(status), rom->sha256);
    return false;
  }
  const char* base = SDL_GetBasePath();
  for(size_t i = 0; i < SDL_arraysize(defaultRomNames); i++) {
    char path[2048];
    snprintf(path, sizeof(path), "%s%s", base ? base : "", defaultRomNames[i]);
    TgRomStatus status = tg_rom_load_any(path, rom);
    if(status == TG_ROM_OK) return true;
    if(status != TG_ROM_NOT_FOUND) {
      snprintf(message, messageSize, "%s\n\n%s\n\nSHA-256 of your file:\n%s", path, tg_rom_status_message(status), rom->sha256);
      return false;
    }
  }
  snprintf(message, messageSize,
    "Top Gear needs your own copy of the game.\n\n"
    "Open topgear-launcher.exe and choose your Top Gear (USA) ROM,\n"
    "or put it next to topgear.exe named \"Top Gear (USA).sfc\",\n"
    "or drag the ROM file onto topgear.exe.\n\n"
    "Expected SHA-256:\n" TG_ROM_SHA256);
  return false;
}

// Top Gear 3000's DSP-4 chip is done in C (no firmware needed). --dsp FILE runs the chip
// from a dump of its firmware instead, to compare the two.
static bool loadDspFirmware(const char* dspArg) {
  size_t size = 0;
  void* data = SDL_LoadFile(dspArg, &size);
  if(data == NULL) return false;
  bool ok = tg_game_set_dsp_firmware(app.game, data, size);
  SDL_free(data);
  return ok;
}

// Controls: controls.txt next to topgear.exe maps keys and gamepad buttons to SNES
// buttons (written with the defaults when missing).
static const char* kButtonNames[12] = {"B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT", "A", "X", "L", "R"};

typedef struct Binding {
  bool pad;
  int code;  // SDL_Keycode, or SDL_GamepadButton
  uint16_t button;
  int player;  // keys: 1 or 2 (gamepads: each pad is its own player)
} Binding;

static Binding bindings[96];
static int bindingCount;

static const char* kDefaultControls =
  "# Top Gear controls: one binding per line, <SNES button> key <key name> or\n"
  "# <SNES button> pad <gamepad button>. A button can have several bindings.\n"
  "# SNES buttons: B Y SELECT START UP DOWN LEFT RIGHT A X L R\n"
  "# Key names as SDL writes them (Z, Return, Right Shift, Keypad Enter, Space, ...).\n"
  "# Gamepad buttons by position: a (bottom) b (right) x (left) y (top) back start\n"
  "# leftshoulder rightshoulder dpup dpdown dpleft dpright. The left stick steers and the\n"
  "# triggers work as L and R. Start a line with P2 for player 2's keys (P2 B key N).\n"
  "# Delete this file to get the defaults back.\n"
  "UP key Up\nDOWN key Down\nLEFT key Left\nRIGHT key Right\n"
  "B key Z\nA key X\nY key A\nX key S\nL key Q\nR key W\n"
  "START key Return\nSTART key Keypad Enter\nSELECT key Right Shift\n"
  "B pad a\nA pad b\nY pad x\nX pad y\nL pad leftshoulder\nR pad rightshoulder\n"
  "START pad start\nSELECT pad back\nUP pad dpup\nDOWN pad dpdown\nLEFT pad dpleft\nRIGHT pad dpright\n";

static void parseControls(const char* text) {
  bindingCount = 0;
  while(*text) {
    const char* end = strchr(text, '\n');
    size_t n = end ? (size_t) (end - text) : strlen(text);
    char line[128];
    if(n >= sizeof(line)) n = sizeof(line) - 1;
    memcpy(line, text, n);
    line[n] = 0;
    text += end ? n + 1 : n;
    while(n > 0 && (line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
    char name[16], device[8];
    int used = 0;
    const char* start = line;
    int player = 1;
    if(SDL_strncasecmp(start, "P2 ", 3) == 0) {
      player = 2;
      start += 3;
    }
    if(line[0] == '#' || sscanf(start, "%15s %7s %n", name, device, &used) < 2 || used == 0) continue;
    const char* what = start + used;
    int b = -1;
    for(int i = 0; i < 12; i++) if(SDL_strcasecmp(name, kButtonNames[i]) == 0) b = i;
    if(b < 0 || bindingCount == SDL_arraysize(bindings)) continue;
    Binding bind = {false, 0, (uint16_t) (1 << b), player};
    if(SDL_strcasecmp(device, "key") == 0) {
      bind.code = (int) SDL_GetKeyFromName(what);
      if(bind.code == SDLK_UNKNOWN) continue;
    } else if(SDL_strcasecmp(device, "pad") == 0) {
      bind.pad = true;
      bind.code = SDL_GetGamepadButtonFromString(what);
      if(bind.code == SDL_GAMEPAD_BUTTON_INVALID) continue;
    } else {
      continue;
    }
    bindings[bindingCount++] = bind;
  }
}

// controls.txt: in the settings folder (next to the game when one is there, as Windows
// builds kept it; an AppImage's own folder can't be written).
static void controlsPath(char* out, size_t size) {
  const char* base = SDL_GetBasePath();
  snprintf(out, size, "%scontrols.txt", base ? base : "");
  if(SDL_GetPathInfo(out, NULL)) return;
  char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
  if(pref) snprintf(out, size, "%scontrols.txt", pref);
  SDL_free(pref);
}

static void loadControls(void) {
  char path[2400];
  controlsPath(path, sizeof(path));
  size_t size;
  char* text = SDL_LoadFile(path, &size);
  if(text) {
    parseControls(text);
    SDL_free(text);
    if(bindingCount > 0) return;
  } else {
    SDL_SaveFile(path, kDefaultControls, strlen(kDefaultControls));
  }
  parseControls(kDefaultControls);
}

static uint16_t keyToButton(SDL_Keycode key, int player) {
  uint16_t b = 0;
  for(int i = 0; i < bindingCount; i++) if(!bindings[i].pad && bindings[i].player == player && bindings[i].code == (int) key) b |= bindings[i].button;
  return b;
}

// In a race of Top Gear: its race interrupts ran in the last frame run.
static uint32_t raceIrqsSeen;
static bool raceNow;
static bool inRaceNow(void) { return raceNow; }

// A SNES joypad word as the hardware shifts it out (B is bit 15), as the race keeps its
// button masks in, to TG_BTN_* bits.
static uint32_t hwToButtons(uint16_t hw) {
  uint32_t b = 0;
  for(int i = 0; i < 12; i++) if(hw & (0x8000 >> i)) b |= 1u << i;
  return b;
}

// The buttons player 1 or 2 accelerates and brakes with in the race (each game keeps its
// control setup as joypad masks: Top Gear at $1F76/$1F93, Top Gear 2 in the cars' direct
// page at $067E/$06A0, Top Gear 3000 at $039D/$03CC).
static void raceButtons(int player, uint32_t* gas, uint32_t* brake) {
  if(app.md) {  // Top Gear 2 (Mega Drive): the player's control setup, in its car's block
    tg_game_md_race_buttons(app.game, player, gas, brake);
    return;
  }
  const uint8_t* w = tg_game_wram(app.game);
  uint16_t gasAt, brakeAt;
  if(app.gameId == TG_GAME_TOPGEAR2) {
    gasAt = player == 2 ? 0x06A0 : 0x067E;
    brakeAt = (uint16_t) (gasAt + 2);
  } else if(app.gameId == TG_GAME_TOPGEAR3000) {
    gasAt = player == 2 ? 0x03CC : 0x039D;
    brakeAt = (uint16_t) (gasAt + 2);
  } else {
    gasAt = player == 2 ? 0x1F93 : 0x1F76;
    brakeAt = (uint16_t) (gasAt + 2);
  }
  *gas = hwToButtons((uint16_t) (w[gasAt] | w[gasAt + 1] << 8));
  *brake = hwToButtons((uint16_t) (w[brakeAt] | w[brakeAt + 1] << 8));
}

// How far an axis is pushed past a small dead zone, as 1 to max (max+1 levels in all; 0
// is all the way, from `full` on), or -1 inside the dead zone.
static int axisLevel(int m, int dead, int full, int max) {
  if(m <= dead) return -1;
  int level = 1 + (m - dead) * max / (full - dead);
  return level > max ? 0 : level;
}

// A gamepad's buttons for player 1 or 2 (whose race controls the triggers take over).
static uint32_t padButtons(SDL_Gamepad* pad, int player) {
  if(pad == NULL) return 0;
  uint32_t b = 0;
  for(int i = 0; i < bindingCount; i++) {
    if(bindings[i].pad && SDL_GetGamepadButton(pad, (SDL_GamepadButton) bindings[i].code)) b |= bindings[i].button;
  }
  const Sint16 dead = 16000;
  int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
  int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
  int lt = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
  int rt = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
  if(app.modernControls && (!app.original || app.md) && inRaceNow()) {
    // Modern controls, in a race: the stick steers in proportion (past the dead zone the
    // player sets, 4% at first, then 255 steps, all the way from 90% out), the right trigger accelerates and the left one
    // brakes, in 63 steps (all the way from 95%), on whichever buttons the race uses for them.
    int level = axisLevel(x < 0 ? -x : x, 32767 * app.stickDead / 100, 29500, 255);
    if(level >= 0 && !(b & (TG_BTN_LEFT | TG_BTN_RIGHT))) b |= (x < 0 ? TG_BTN_LEFT : TG_BTN_RIGHT) | (uint32_t) level << TG_STEER_SHIFT;
    uint32_t gasButton, brakeButton;
    raceButtons(player, &gasButton, &brakeButton);
    level = axisLevel(rt, 1200, 31000, 63);
    if(level >= 0 && gasButton && !(b & gasButton)) b |= gasButton | (uint32_t) level << TG_GAS_SHIFT;
    level = axisLevel(lt, 1200, 31000, 63);
    if(level >= 0 && brakeButton && !(b & brakeButton)) b |= brakeButton | (uint32_t) level << TG_BRAKE_SHIFT;
  } else {
    if(x < -dead) b |= TG_BTN_LEFT;
    if(x > dead) b |= TG_BTN_RIGHT;
    // Classic controls, and out of races: the triggers double as shoulder buttons.
    if(lt > dead) b |= TG_BTN_L;
    if(rt > dead) b |= TG_BTN_R;
  }
  if(y < -dead) b |= TG_BTN_UP;
  if(y > dead) b |= TG_BTN_DOWN;
  return b;
}

static void openPad(SDL_JoystickID id) {
  for(int i = 0; i < 2; i++) if(app.pads[i] && SDL_GetGamepadID(app.pads[i]) == id) return;  // already open
  for(int i = 0; i < 2; i++) {
    if(app.pads[i] == NULL) {
      app.pads[i] = SDL_OpenGamepad(id);
      return;
    }
  }
}

static void closePad(SDL_JoystickID id) {
  for(int i = 0; i < 2; i++) {
    if(app.pads[i] && SDL_GetGamepadID(app.pads[i]) == id) {
      SDL_CloseGamepad(app.pads[i]);
      app.pads[i] = NULL;
    }
  }
}

// The options are remembered in settings.txt in the settings folder, one "name 0|1" per line.
typedef struct {
  const char* name;
  bool* value;
} Setting;

static const Setting kSettings[] = {
  {"fullscreen", &app.fullscreen}, {"integer_scale", &app.integerScale}, {"rumble", &app.rumble}, {"rumble_strong", &app.rumbleStrong}, {"keep_music", &app.keepMusic}, {"md_music", &app.mdMusic}, {"md_mix", &app.mdMix},
  {"smooth", &app.smooth}, {"full_view", &app.fullView},
  {"tall_road", &app.tallRoad}, {"map_top", &app.mapTop}, {"speed_bottom", &app.speedBottom}, {"wide", &app.wide}, {"side_by_side", &app.sideBySide},
  // (Named so from the last test version of 1.1.0 on: the first ones could leave both off in
  // settings.txt, and everyone is to start with their own view and the other's window.)
  {"net_own_view", &app.netSolo}, {"net_window", &app.netInset},
  {"ghost", &app.ghost}, {"auto_save", &app.autoSave}, {"high_fps", &app.highFps}, {"tv_colour", &app.tvColour},
  {"vsync", &app.vsync}, {"rear_warning", &app.rearWarning}, {"modern_controls", &app.modernControls},
  {"lap_counter", &app.lapCounter}, {"rival_highlight", &app.rivalHighlight}, {"best_times", &app.bestTimes}, {"camera_smoothing", &app.camSmooth},
  {"language", &app.langPt}, {"blur_fill", &app.blurFill},
};

// In a network race both copies of the game must run alike, so the options that change the
// game (not just how it's shown) are the host's: these. The rest (aspect, filter, TV colours,
// rumble...) stay each device's own, and so is the picture's width: it only changes what is drawn,
// which the checksums leave out (tg_game_net_hash, tests/net_wide_test.c). The Mega Drive
// game's picture is drawn apart from it, so there the full height is each device's own too.
static const char* const kNetShared[] = {"full_view", "tall_road", "map_top", "speed_bottom", "side_by_side", "keep_music", "high_fps", "smooth", "language"};

static bool netShared(const char* name) {
  if(app.md && strcmp(name, "full_view") == 0) return false;
  for(size_t i = 0; i < SDL_arraysize(kNetShared); i++) if(strcmp(name, kNetShared[i]) == 0) return true;
  return false;
}

static void applySettingsText(char* text) {
  for(char* line = text; line && *line; ) {
    char* next = strchr(line, '\n');
    if(next) *next++ = 0;
    char name[32];
    int value;
    if(sscanf(line, "%31s %d", name, &value) == 2) {
      for(size_t i = 0; i < SDL_arraysize(kSettings); i++) if(strcmp(name, kSettings[i].name) == 0) *kSettings[i].value = value != 0;
      if(strcmp(name, "aspect") == 0 && value >= 0 && value < ASPECT_COUNT) app.aspect = (AspectMode) value;
      if(strcmp(name, "filter") == 0 && value >= 0 && value < FILTER_COUNT) app.filter = (FilterMode) value;
      if(strcmp(name, "stick_deadzone") == 0 && value >= 1 && value <= 25) app.stickDead = value;
    }
    line = next;
  }
}

static void loadSettings(void) {
  char* text = SDL_LoadFile(app.settingsPath, NULL);
  if(text == NULL) return;
  applySettingsText(text);
  SDL_free(text);
}

// In a network race the shared options are the host's and the ghost is off: those two aren't
// this device's choices, so what they were before is what goes on being saved.
static bool ownSettings[SDL_arraysize(kSettings)];

static void keepOwnSettings(void) {
  for(size_t i = 0; i < SDL_arraysize(kSettings); i++) ownSettings[i] = *kSettings[i].value;
}

static bool settingToSave(size_t i) {
  bool own = app.net && (netShared(kSettings[i].name) || strcmp(kSettings[i].name, "ghost") == 0);
  return own ? ownSettings[i] : *kSettings[i].value;
}

// The options as "name value" lines: to be saved, or as they are now (for the menu).
static void settingsText(char* out, size_t size, bool save) {
  int n = snprintf(out, size, "aspect %d\nfilter %d\nstick_deadzone %d\n", (int) app.aspect, (int) app.filter, app.stickDead);
  for(size_t i = 0; i < SDL_arraysize(kSettings) && n < (int) size; i++)
    n += snprintf(out + n, size - n, "%s %d\n", kSettings[i].name, (save ? settingToSave(i) : *kSettings[i].value) ? 1 : 0);
}

static void saveSettings(void) {
  if(!app.settingsPath[0] || app.replaying) return;
  FILE* f = fopen(app.settingsPath, "w");
  if(f == NULL) return;
  char text[1024];
  settingsText(text, sizeof(text), true);
  fputs(text, f);
  fclose(f);
}

// The championships' checkpoints (with auto-save), kept so the next race can be started
// again in a later session. Top Gear: the menus' state after the last race's results
// (championship.bin). Top Gear 2: the season's block after the last race's standings
// (championship2.bin). Top Gear 3000: the whole machine when the shop opened before the
// next race (championship3.state; a state from another build of the app doesn't load).
//
// Each game keeps up to kSlots of them, each championship in its own slot: the first one's
// file has the name above (the only one there was before there were slots), the others' end
// in -slotN. The launcher (Roms.java) lists them, so it knows the names and sizes too.
enum { kSlots = 10 };

static const char* checkpointFile(int slot) {
  static char path[sizeof(app.checkpointPath) + 24];
  size_t n = strlen(app.checkpointPath);
  if(n < 4 || slot < 1 || slot > kSlots) return NULL;
  char number[12] = "";
  if(slot > 1) snprintf(number, sizeof(number), "-slot%d", slot);
  snprintf(path, sizeof(path), "%.*s%s%s%s", (int) (n - 4), app.checkpointPath,
           app.gameId == TG_GAME_TOPGEAR ? "" : app.gameId == TG_GAME_TOPGEAR2 ? "2" : app.md ? "-md" : "3", number,
           app.gameId == TG_GAME_TOPGEAR || app.gameId == TG_GAME_TOPGEAR2 ? ".bin" : ".state");
  return path;
}

// What the launcher shows of a saved machine, which it can't read: its path with .txt after.
static const char* checkpointInfoFile(int slot) {
  static char path[sizeof(app.checkpointPath) + 32];
  const char* file = checkpointFile(slot);
  if(file == NULL) return NULL;
  snprintf(path, sizeof(path), "%s.txt", file);
  return path;
}

static bool checkpointsOn(void) {
  return app.autoSave && !app.net && !app.replaying && (!app.original || app.md);
}

// Whether the slot holds a championship of this game, and when it was saved.
static bool slotUsed(int slot, SDL_Time* when) {
  const char* path = checkpointFile(slot);
  SDL_PathInfo info;
  if(path == NULL || !SDL_GetPathInfo(path, &info)) return false;
  if(when) *when = info.modify_time;
  switch(app.gameId) {
    case TG_GAME_TOPGEAR: return info.size == TG_CHECKPOINT_SIZE;
    case TG_GAME_TOPGEAR2: return info.size == TG2_CHECKPOINT_SIZE;
    default: return info.size > 0;
  }
}

// The championship Continue carries on: the one being played, else the last one played in
// this session, else the last saved. 0: none.
static int slotToContinue(void) {
  if(app.net || app.replaying || (app.original && !app.md)) return 0;
  if(slotUsed(app.slot, NULL)) return app.slot;
  if(slotUsed(app.slotBefore, NULL)) return app.slotBefore;
  int best = 0;
  SDL_Time newest = 0, when = 0;
  for(int i = 1; i <= kSlots; i++)
    if(slotUsed(i, &when) && (best == 0 || when > newest)) { best = i; newest = when; }
  return best;
}

static bool canContinue(void) { return slotToContinue() != 0; }

// The slot for a championship that has none yet: the one chosen in the launcher to be
// replaced, a free one, or, with all of them taken, that of the championship played before
// this one in this session (there is nobody to ask in the middle of a game). 0: none.
static int slotForNew(void) {
  int chosen = app.slotReplace;
  app.slotReplace = 0;
  if(chosen) return chosen;
  for(int i = 1; i <= kSlots; i++)
    if(!slotUsed(i, NULL)) return i;
  return app.slotBefore;
}

// Something about the saved championships the player should know (GameActivity.slotNotice):
// 0: all the slots are taken, so this one isn't being saved; 1: the chosen one didn't open.
static void slotNotice(int what) {
#ifdef __ANDROID__
  androidCall("slotNotice", NULL, NULL, what, 0);
#else
  SDL_Log("%s", what == 0 ? "All the saved championships' slots are taken: this one isn't kept" : "The saved championship didn't load");
#endif
}

static void removeCheckpoint(int slot) {
  SDL_RemovePath(checkpointFile(slot));
  SDL_RemovePath(checkpointInfoFile(slot));
}

// Written beside the old one and then put in its place: an app closed halfway loses nothing.
static bool writeWhole(const char* path, const void* data, size_t size) {
  char part[sizeof(app.checkpointPath) + 40];
  snprintf(part, sizeof(part), "%s.part", path);
  FILE* f = fopen(part, "wb");
  if(f == NULL) return false;
  bool ok = fwrite(data, 1, size, f) == size;
  ok = fclose(f) == 0 && ok;
  if(ok) ok = SDL_RenamePath(part, path);
  if(!ok) SDL_RemovePath(part);
  return ok;
}

static void saveCheckpoint(void) {
  if(app.slot == 0) {
    app.slot = slotForNew();
    app.slotRaces = 0;
    if(app.slot == 0) { slotNotice(0); return; }
    removeCheckpoint(app.slot);
  }
  const char* path = checkpointFile(app.slot);
  if(path == NULL) return;
  if(app.gameId != TG_GAME_TOPGEAR3000 && !app.md) {
    writeWhole(path, tg_port_checkpoint, app.gameId == TG_GAME_TOPGEAR2 ? TG2_CHECKPOINT_SIZE : TG_CHECKPOINT_SIZE);
    return;
  }
  // (The shop opens more than once between two races.)
  if(tg_port_raced && app.slotRaces >= 0) app.slotRaces++;
  tg_port_raced = false;
  int size = tg_game_save_state(app.game, NULL);
  uint8_t* data = size > 0 ? malloc((size_t) size) : NULL;
  if(data == NULL) return;
  tg_game_save_state(app.game, data);
  bool ok = writeWhole(path, data, (size_t) size);
  free(data);
  char info[40] = "";
  if(app.md) snprintf(info, sizeof(info), "course %d\n", tg_game_md_course(app.game));
  else if(app.slotRaces >= 0) snprintf(info, sizeof(info), "races %d\n", app.slotRaces);
  if(ok && info[0]) writeWhole(checkpointInfoFile(app.slot), info, strlen(info));
}

// Top Gear and Top Gear 2: the slot's checkpoint into tg_port_checkpoint, for the game's power-on.
static bool loadCheckpoint(int slot) {
  if(app.gameId == TG_GAME_TOPGEAR3000 || app.md || !slotUsed(slot, NULL)) return false;
  size_t size = 0, want = app.gameId == TG_GAME_TOPGEAR2 ? TG2_CHECKPOINT_SIZE : TG_CHECKPOINT_SIZE;
  uint8_t* data = SDL_LoadFile(checkpointFile(slot), &size);
  bool ok = data && size == want;
  if(ok) memcpy(tg_port_checkpoint, data, want);
  SDL_free(data);
  return ok;
}

// Top Gear 3000 and the Mega Drive game: the saved machine in place of the one just reset.
static bool loadCheckpointState(int slot) {
  size_t size = 0;
  uint8_t* data = slotUsed(slot, NULL) ? SDL_LoadFile(checkpointFile(slot), &size) : NULL;
  bool ok = data && size > 0 && tg_game_load_state(app.game, data, (int) size);
  SDL_free(data);
  if(!ok) return false;
  app.slotRaces = -1;  // not known, from before they were counted
  char* text = SDL_LoadFile(checkpointInfoFile(slot), NULL);
  if(text) sscanf(text, "races %d", &app.slotRaces);
  SDL_free(text);
  tg_port_raced = false;
  return true;
}

static void saveProgress(void) {
  FILE* f = app.progressPath[0] ? fopen(app.progressPath, "w") : NULL;
  if(f == NULL) return;
  fprintf(f, "%d %d %d\n", app.saved[0], app.saved[1], app.saved[2]);
  fclose(f);
}

// Top Gear 2: the password as 22 two-digit hex letter codes.
static void savePassword2(void) {
  FILE* f = app.password2Path[0] ? fopen(app.password2Path, "w") : NULL;
  if(f == NULL) return;
  for(int i = 0; i < TG2_PASSWORD_LETTERS; i++) fprintf(f, "%02x", tg2_saved_password[i]);
  fprintf(f, "\n");
  fclose(f);
}

static void loadPassword2(void) {
  char* text = app.password2Path[0] ? SDL_LoadFile(app.password2Path, NULL) : NULL;
  if(text == NULL) return;
  uint8_t letters[TG2_PASSWORD_LETTERS];
  bool ok = true;
  for(int i = 0; i < TG2_PASSWORD_LETTERS && ok; i++) {
    unsigned v;
    ok = sscanf(text + i * 2, "%2x", &v) == 1 && v >= 0x20 && v < 0x80;
    letters[i] = (uint8_t) v;
  }
  if(ok) memcpy(tg2_saved_password, letters, sizeof letters);
  SDL_free(text);
}

static void loadProgress(void) {
  char* text = app.progressPath[0] ? SDL_LoadFile(app.progressPath, NULL) : NULL;
  if(text == NULL) return;
  int a, b, c;
  if(sscanf(text, "%d %d %d", &a, &b, &c) == 3) {
    app.saved[0] = (uint8_t) (a & 7);
    app.saved[1] = (uint8_t) (b & 7);
    app.saved[2] = (uint8_t) (c & 7);
  }
  SDL_free(text);
}

// The main screen is wider than about 3:2 (a 4:3 one has no room for widescreen).
static bool wideDisplay(void) {
  const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
  if(m == NULL || m->w <= 0 || m->h <= 0) return true;
  int lo = SDL_min(m->w, m->h), hi = SDL_max(m->w, m->h);
  return hi > lo * 1.45f;
}

// The main screen refreshes at 120 Hz or more (119.88 counts): in-between pictures are on
// by default only there. A 90 Hz phone may be too slow for them (the Android launcher,
// Prefs.java, uses the same limit).
static bool fastDisplay(void) {
  const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
  return m && m->refresh_rate >= 119.0f;
}

static void updateTitle(void) {
  saveSettings();
  char title[192];
  snprintf(title, sizeof(title), "%s  |  %s, %s%s%s%s%s", tg_games[app.gameId].name, aspectNames[app.aspect], filterNames[app.filter],
           app.integerScale ? ", integer scale" : "",
           app.smooth && app.smoothOk ? ", smooth motion" : "",
           app.fullView && !app.plain ? (app.tallRoad ? ", full-screen view (tall road)" : ", full-screen view") : "", app.rumble ? ", rumble" : "");
  if(app.wide && app.wideOk) SDL_strlcat(title, ", widescreen", sizeof(title));
  if(app.sideBySide && app.extrasOk) SDL_strlcat(title, ", side by side", sizeof(title));
  if(app.ghost && app.ghostOk) SDL_strlcat(title, ", ghost car", sizeof(title));
  if(app.keepMusic && app.keepMusicOk) SDL_strlcat(title, ", music kept whole", sizeof(title));
  if(app.autoSave && app.autoSaveOk) SDL_strlcat(title, ", auto-save", sizeof(title));
  if(app.highFps && app.highFpsOk) SDL_strlcat(title, ", high frame rate", sizeof(title));
  SDL_SetWindowTitle(app.window, title);
}

static bool menuOpen(void);
static void drawMenu(void);
static const TgRom* cheevosRom;
static int wantedMargin(void);


// The rear warning (rear_warning.h): the cars, from each game's own lists.
// tg_game_race_view's bits, as in third_party/lakesnes/ppu.h (whose snes.h clashes here)
enum { kFullView = 2, kSideBySide = 4, kPitTop = 8, kPitBottom = 16, kSoloBottom = 128 };
// Whose view fills the screen (kFullView): player 2's in a network race that shows only that.
static int fullPlayer(uint8_t f) { return f & kSoloBottom ? 1 : 0; }
static RearWatch rear[2] = {{.nearest = -1}, {.nearest = -1}};
static bool rearTwo;  // Top Gear 2: a two-player race (the views stacked)

// The cars in Top Gear's track units: the other games' are scaled to match, by how far a car
// goes in a frame. Top Gear's own are its car list ($0200, 18-byte records sorted by track
// position).
static bool rearCars(RearCars* c) {
  if(app.md) {
    // Top Gear 2 (Mega Drive), from its RAM ($FF0000): the opponents at $053C, 12 bytes each,
    // sorted by distance (+0, 16.16, not wrapped round the lap), +4 sideways, +8 a lane of
    // their own (kept to tell them apart as the list sorts); $217E, how many less one.
    // Player 1 at $18CA (distance) and $18CE (sideways), player 2 at $1D22 / $1D26 when $189E.
    enum { kSideScale = 25 };
    const uint8_t* r = tg_game_md_ram(app.game);
    if(r == NULL) return false;
#define R16(a) ((int) (r[(a)] << 8 | r[(a) + 1]))
#define R32(a) ((uint32_t) R16(a) << 16 | (uint32_t) R16((a) + 2))
    c->n = 0;
    c->me[0] = c->me[1] = -1;
    int n = R16(0x217E) + 1;
    if(n < 1 || n > 19) return false;
    static uint16_t keys[30];
    static int keyCount;
    bool two = R16(0x189E) != 0;
    rearTwo = two;
    for(int p = 0; p < (two ? 2 : 1); p++) {
      int at = p ? 0x1D22 : 0x18CA;
      c->id[c->n] = 30 + p;
      c->pos[c->n] = (int) (R32(at) >> 7);
      c->side[c->n] = (int16_t) R16(at + 4) * kSideScale;
      c->me[p] = c->n++;
    }
    for(int k = 0; k < n; k++) {
      int at = 0x053C + 12 * k;
      uint16_t key = (uint16_t) R16(at + 8);
      int id = 0;
      while(id < keyCount && keys[id] != key) id++;
      if(id == keyCount) {
        if(keyCount == 30) keyCount = 0;  // a new race's drivers
        keys[id = keyCount++] = key;
      }
      c->id[c->n] = id;
      c->pos[c->n] = (int) (R32(at) >> 7);
      c->side[c->n] = (int16_t) R16(at + 4) * kSideScale;
      c->n++;
    }
#undef R16
#undef R32
    c->len = 1 << 30;  // distances go on from lap to lap
    return true;
  }
  const uint8_t* w = tg_game_wram(app.game);
#define W16(a) ((int) (w[(a)] | w[(a) + 1] << 8))
  c->n = 0;
  c->me[0] = c->me[1] = -1;
  if(app.gameId == TG_GAME_TOPGEAR) {
    int len = W16(0x0200);
    if(len <= 0 || w[0x1FF6]) return false;  // the attract demo
    bool twoPlayers = w[0x1F04] != 0;
    for(int k = 1; k <= 20; k++) {
      int a = 0x0200 + k * 0x12;
      c->id[c->n] = w[a] & 0x1F;
      c->pos[c->n] = W16(a + 7);
      c->side[c->n] = (int16_t) W16(a + 2);
      for(int p = 0; p < 2; p++)
        if((p == 0 || twoPlayers) && a == 0x0200 + W16(0x0204 + 2 * p) + 0x12 && !(w[0x1EF5 + p] & 0x04)) c->me[p] = c->n;
      c->n++;
    }
    c->len = len;
    return true;
  }
  if(app.gameId == TG_GAME_TOPGEAR2) {
    // 20 records of $40 at $C400: +$10 driver (0 and 1: the players), +$14 sideways,
    // +$18/$1A distance round the lap ($1A whole), +$22 laps. The lap is $010A long.
    enum { kScale = 51, kSideScale = 37 };
    int lapLen = W16(0x010A), laps = W16(0x019E);
    if(lapLen <= 0 || (w[0xFF1A] | w[0xFF1B])) return false;  // the attract demo
    static uint32_t seen2;
    bool twoPlayers = tg2_drive_updates2 != seen2;
    seen2 = tg2_drive_updates2;
    rearTwo = twoPlayers;
    for(int k = 0; k < 20; k++) {
      int a = 0xC400 + k * 0x40;
      int driver = W16(a + 0x10);
      c->id[c->n] = k;
      c->pos[c->n] = (int) (((int64_t) W16(a + 0x1A) * 65536 + W16(a + 0x18)) * kScale / 65536);
      c->side[c->n] = (int16_t) W16(a + 0x14) * kSideScale;
      if((driver == 0 || (driver == 1 && twoPlayers)) && W16(a + 0x22) <= laps) c->me[driver] = c->n;
      c->n++;
    }
    c->len = lapLen * kScale;
    return true;
  }
  if(app.gameId == TG_GAME_TOPGEAR3000) {
    // 20 records of $35 at $7E:FAB4: +$01 distance round the lap (1/256 of a section; the
    // lap is $019A sections), +$05 sideways (32 bits, the high word used). The players
    // are records 0 and 1; their cars' blocks ($0200, $02B3) say when the game drives.
    enum { kNum = 10, kDen = 47, kSideScale = 21 };
    int lapLen = W16(0x019A) * 256;
    if(lapLen <= 0) return false;
    static uint32_t seen2;
    bool twoPlayers = tg3_drive_updates2 != seen2;
    seen2 = tg3_drive_updates2;
    rearTwo = twoPlayers;
    for(int k = 0; k < 20; k++) {
      int a = 0xFAB4 + k * 0x35;
      int32_t pos = (int32_t) (w[a + 1] | w[a + 2] << 8 | w[a + 3] << 16 | (uint32_t) w[a + 4] << 24);
      c->id[c->n] = k;
      c->pos[c->n] = (int) ((int64_t) pos * kNum / kDen);
      c->side[c->n] = (int16_t) W16(a + 7) * kSideScale;
      if(k == 0 && !(w[0x0244] & 4)) c->me[0] = c->n;
      if(k == 1 && twoPlayers && !(w[0x02F7] & 4)) c->me[1] = c->n;
      c->n++;
    }
    c->len = (int) ((int64_t) lapLen * kNum / kDen);
    return true;
  }
#undef W16
  return false;
}

static void rearWarnings(void) {
  static uint32_t lastCount;
  static Uint64 lastMs;
  uint32_t count = app.md ? tg_game_md_race_updates(app.game) : app.gameId == TG_GAME_TOPGEAR2 ? tg2_drive_updates :
                   app.gameId == TG_GAME_TOPGEAR3000 ? tg3_drive_updates : tg_port_race_irqs;
  Uint64 now = SDL_GetTicks();
  float ms = (float) SDL_min(now - lastMs, 100);
  lastMs = now;
  // Top Gear 3000 moves its cars every other frame, and a high frame rate shows several
  // frames per move: only a while with no move at all means the race has stopped. Frames
  // in between keep what the last move worked out.
  static int still;
  if(count != lastCount) still = 0;
  else if(still < 16) still++;
  if(count != lastCount || still >= 16) {
    RearCars cars;
    bool have = app.rearWarning && (!app.original || app.md) && count != lastCount && rearCars(&cars);
    for(int p = 0; p < 2; p++) {
      bool mine = app.net ? p + 1 == net_local_player() : true;
      rear_update(&rear[p], have && mine ? &cars : NULL, p);
    }
  }
  lastCount = count;
  for(int p = 0; p < 2; p++) rear_ease(&rear[p], ms);
  // For checking it (a developer's aid): with TG_REAR_LOG set, what each player is shown.
  static int log = -1;
  if(log < 0) log = SDL_getenv("TG_REAR_LOG") != NULL;
  if(log)
    for(int p = 0; p < 2; p++)
      if(rear[p].level > 0) SDL_Log("rear %u p%d dist %d level %.3f size %.2f side %d close %d alpha %.2f", app.frame, p + 1, rear[p].nearest, rear[p].level, rear_size(&rear[p]), rear[p].side, rear[p].close, rear_alpha(&rear[p]));
}

// An upward arrow with a dark rim, centred on (x, y), s high.
static void drawRearArrow(float x, float y, float s, float a) {
  SDL_Vertex v[6];
  SDL_FColor rim = {0, 0, 0, 0.55f * a}, fill = {1.0f, 0.62f, 0.1f, 0.9f * a};
  float r = s * 0.18f;
  float pts[2][3][2] = {
    {{x, y - s / 2 - r}, {x - s * 0.6f - r, y + s / 2 + r * 0.6f}, {x + s * 0.6f + r, y + s / 2 + r * 0.6f}},
    {{x, y - s / 2}, {x - s * 0.6f, y + s / 2}, {x + s * 0.6f, y + s / 2}}};
  for(int t = 0; t < 2; t++)
    for(int i = 0; i < 3; i++) v[t * 3 + i] = (SDL_Vertex) {{pts[t][i][0], pts[t][i][1]}, t ? fill : rim, {0, 0}};
  // Without it the arrow is always solid: the scanlines drawn before leave blending off.
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  SDL_RenderGeometry(app.renderer, NULL, v, 6, NULL, 0);
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
}

// For checking the overlays (a developer's aid): with TG_SHOT_DIR set, every TG_SHOT_EVERY
// shown frames (default 60) the screen as drawn goes to TG_SHOT_DIR/shotNNNNNN.bmp (from the
// TG_SHOT_FROMth on).
static void devShot(void) {
  static const char* dir;
  static int every = -1, n;
  if(every < 0) {
    dir = SDL_getenv("TG_SHOT_DIR");
    every = SDL_getenv("TG_SHOT_EVERY") ? SDL_atoi(SDL_getenv("TG_SHOT_EVERY")) : 60;
    if(every <= 0) every = 60;
  }
  static int from = -1;
  if(from < 0) from = SDL_getenv("TG_SHOT_FROM") ? SDL_atoi(SDL_getenv("TG_SHOT_FROM")) : 0;  // ... from the nth on
  if(dir == NULL || ++n % every || n < from) return;
  SDL_Surface* shot = SDL_RenderReadPixels(app.renderer, NULL);
  if(shot == NULL) return;
  char path[1024];
  SDL_snprintf(path, sizeof(path), "%s/shot%06d.bmp", dir, n);
  SDL_SaveBMP(shot, path);
  SDL_DestroySurface(shot);
}

// Player p's arrow or arrows in its view: s high at their usual size, centred on y and on left
// and right, kept inside the view as they grow.
static void drawRearArrows(const SDL_FRect* view, int p, float left, float right, float y, float s) {
  float a = rear_alpha(&rear[p]);
  s *= rear_size(&rear[p]);
  float half = s * 0.8f, low = view->y + view->h - s * 0.65f;
  left = SDL_max(left, view->x + half);
  right = SDL_min(right, view->x + view->w - half);
  if(y > low) y = low;
  if(rear[p].side <= 0) drawRearArrow(left, y, s, a);
  if(rear[p].side >= 0) drawRearArrow(right, y, s, a);
}

static void drawRearWarnings(const SDL_FRect* dst) {
  uint8_t f = tg_game_race_view(app.game);
  // The on-screen d-pad and buttons fill the bottom corners: with them shown, one player's
  // arrows go between them, beside the car and a little above it.
#ifdef SDL_PLATFORM_IOS
  bool touchUp = tg_ios_touch_shown();
#elif defined(__ANDROID__)
  bool touchUp = SDL_GetAtomicInt(&touchShown) != 0;
#else
  static int touchTest = -1;  // for checking it: TG_TOUCH_SHOWN=1
  if(touchTest < 0) touchTest = SDL_getenv("TG_TOUCH_SHOWN") != NULL;
  bool touchUp = touchTest;
#endif
  const float touchLeft = 0.31f, touchRight = 0.69f, touchY = 0.62f;
  // A network race that shows only this player's view: as a race for one.
  bool halves = rearTwo && !(f & kFullView);
  if(app.gameId == TG_GAME_TOPGEAR3000) {
    // Its road is wider than the other games', so the arrows stand further out, just above the
    // speed (bottom left) and the weapon and energy (right).
    for(int p = 0; p < 2; p++) {
      if(rear[p].level <= 0) continue;
      SDL_FRect view = *dst;
      if(halves) {
        view.h /= 2;
        view.y += p * view.h;
      } else if(p != (rearTwo ? fullPlayer(f) : 0)) continue;
      float s = view.h * (halves ? 0.10f : 0.07f);
      bool up = touchUp && !halves;
      float y = view.y + view.h * (halves ? 0.73f : up ? touchY : 0.78f);
      float left = view.x + view.w * (up ? touchLeft : halves ? 0.19f : 0.16f);
      float right = view.x + view.w * (up ? touchRight : halves ? 0.81f : 0.84f);
      drawRearArrows(&view, p, left, right, y, s);
    }
    return;
  }
  if(app.gameId == TG_GAME_TOPGEAR2 || app.md) {
    // Beside the player's car at the bottom of its view: one player has the whole screen
    // (the dashboard is up top), two have a half each with the dashboard down both sides.
    for(int p = 0; p < 2; p++) {
      if(rear[p].level <= 0) continue;
      SDL_FRect view = *dst;
      if(halves) {
        view.h /= 2;
        view.y += p * view.h;
      } else if(p != (rearTwo ? fullPlayer(f) : 0)) continue;
      float s = view.h * (halves ? 0.105f : 0.07f);
      float y = view.y + view.h * (halves ? 0.72f : touchUp ? touchY : 0.83f);
      float left = view.x + view.w * (halves ? 0.31f : touchUp ? touchLeft : 0.12f);
      float right = view.x + view.w * (halves ? 0.69f : touchUp ? touchRight : 0.88f);
      drawRearArrows(&view, p, left, right, y, s);
    }
    return;
  }
  for(int p = 0; p < 2; p++) {
    if(rear[p].level <= 0) continue;
    SDL_FRect view = *dst;  // this player's view on screen
    if(f & kFullView) {
      if(p != fullPlayer(f)) continue;
    } else if(f & kSideBySide) {
      view.w /= 2;
      view.x += p * view.w;
    } else {
      view.h /= 2;
      view.y += p * view.h;
    }
    if(f & (p ? kPitBottom : kPitTop)) continue;
    // In the bottom corners, on the grass above the HUD there (the map, the fuel gauge and
    // the position), clear of the road and the car. A view that shares the screen has the
    // fuel gauge up the right edge: the arrow goes just inside it.
    bool tall = f & (kFullView | kSideBySide), up = touchUp && (f & kFullView);
    float s = view.h * (tall ? 0.07f : 0.10f);
    float y = view.y + view.h * (up ? touchY : tall ? 0.60f : 0.53f);
    float left = view.x + view.w * (up ? touchLeft : tall ? 0.06f : 0.07f);
    float right = view.x + view.w * (up ? touchRight : !tall ? 0.86f : f & kSideBySide ? 0.88f : 0.94f);
    drawRearArrows(&view, p, left, right, y, s);
  }
}

// Lap counter (Top Gear, an enhancement): the game only shows the lap when a car crosses
// the line, so this keeps "LAP n/m" under each player's lap time, in white with a dark rim
// as the game's own figures. Off in the attract demo, in the pits and after the finish.
static void drawLapCounters(const SDL_FRect* dst, int srcW) {
  if(!app.lapCounter || app.gameId != TG_GAME_TOPGEAR || app.original || !inRaceNow()) return;
  const uint8_t* w = tg_game_wram(app.game);
  if(w[0x1FF6]) return;  // the attract demo
  int laps = w[0x1E56];
  bool twoPlayers = w[0x1F04] != 0;
  uint8_t f = tg_game_race_view(app.game);
  float sx = dst->w / srcW, sy = dst->h / SNES_H;  // one game pixel on screen
  for(int p = 0; p < 2; p++) {
    bool mine = app.net ? p + 1 == net_local_player() : p == 0 || twoPlayers;
    if(!mine || (w[0x1EF5 + p] & 0x04)) continue;  // not this device's player, or finished
    SDL_FRect view = *dst;
    if(f & kFullView) {
      if(p != fullPlayer(f)) continue;
    } else if(f & kSideBySide) {
      view.w /= 2;
      view.x += p * view.w;
    } else {
      view.h /= 2;
      view.y += p * view.h;
    }
    if(f & (p ? kPitBottom : kPitTop)) continue;
    int lap = w[0x1E76 + 2 * p] | w[0x1E77 + 2 * p] << 8;
    int now = (lap & 0x8000) ? 1 : lap + 1;  // before the first crossing: on the grid
    if(laps <= 0 || now > laps) continue;
    char text[16];
    snprintf(text, sizeof(text), tg_port_lang == 1 ? "VOLTA %d/%d" : "LAP %d/%d", now, laps);
    // Right-aligned with the lap time above it, 8 game pixels in from the view's edge.
    float x = (view.x + view.w) / sx - 8 - 8 * (float) strlen(text);
    float y = view.y / sy + 44;
    SDL_SetRenderScale(app.renderer, sx, sy);
    SDL_SetRenderDrawColor(app.renderer, 16, 16, 40, 255);
    for(int dy = -1; dy <= 1; dy++)
      for(int dx = -1; dx <= 1; dx++)
        if(dx || dy) SDL_RenderDebugText(app.renderer, x + dx, y + dy, text);
    SDL_SetRenderDrawColor(app.renderer, 248, 248, 248, 255);
    SDL_RenderDebugText(app.renderer, x, y, text);
    SDL_SetRenderScale(app.renderer, 1, 1);
  }
}

// Rival highlight: while the rival (player 2's slot in a 1-player race) is in the pits,
// "RIVAL IN PIT" blinks at the top of the player's view, in yellow as the rival's star.
static void drawRivalPit(const SDL_FRect* dst, int srcW) {
  if(!tg_port_rival_star || !inRaceNow()) return;
  const uint8_t* w = tg_game_wram(app.game);
  if(w[0x1F04] || w[0x1FF6] || w[0x1FF7] || !(w[0x1E89] & 0x80)) return;  // $1E88 < 0: pit stop
  if(w[0x1EF5] & 0x04) return;  // the player has finished
  if((SDL_GetTicks() / 250) % 3 == 2) return;  // blinking
  uint8_t f = tg_game_race_view(app.game);
  if(f & kPitTop) return;  // the player is in the pits too
  SDL_FRect view = *dst;
  if(!(f & (kFullView | kSideBySide))) view.h /= 2;
  float sx = dst->w / srcW, sy = dst->h / SNES_H;
  const char* text = tg_port_lang == 1 ? "RIVAL NO BOX" : "RIVAL IN PIT";
  float x = (view.x + view.w / 2) / sx - 4 * (float) strlen(text);
  float y = view.y / sy + ((f & kFullView) ? 60 : 50);
  SDL_SetRenderScale(app.renderer, sx, sy);
  SDL_SetRenderDrawColor(app.renderer, 24, 24, 40, 255);
  for(int dy = -1; dy <= 1; dy++)
    for(int dx = -1; dx <= 1; dx++)
      if(dx || dy) SDL_RenderDebugText(app.renderer, x + dx, y + dy, text);
  SDL_SetRenderDrawColor(app.renderer, 248, 216, 0, 255);
  SDL_RenderDebugText(app.renderer, x, y, text);
  SDL_SetRenderScale(app.renderer, 1, 1);
}

// Pit marker (Top Gear, an enhancement): on the course preview's map, a yellow "P" where the
// pit lane is, on the courses that have one. Each point is the course's pit sign (the track
// object that sends a car into the pits, kind $3A in its $7E:6400 object map) placed on the
// map by the course's own map coordinates ($7E:3E00), in game pixels of the preview screen.
static const uint8_t kPitMarks[32][2] = {
  [3] = {74, 135}, [4] = {65, 137}, [6] = {49, 118}, [8] = {42, 146}, [9] = {53, 125},
  [11] = {33, 127}, [12] = {76, 140}, [14] = {34, 128}, [15] = {73, 140}, [21] = {42, 138},
  [22] = {55, 128}, [25] = {70, 133}, [28] = {72, 123},
};

static void drawPitMark(const SDL_FRect* dst, int srcW) {
  int course = tg_port_course_preview - 1;
  if(app.gameId != TG_GAME_TOPGEAR || app.original || course < 0 || course >= 32 || !kPitMarks[course][0]) return;
  float sx = dst->w / srcW, sy = dst->h / SNES_H;
  float x = (float) (kPitMarks[course][0] + (srcW - SNES_W) / 2), y = kPitMarks[course][1];
  SDL_SetRenderScale(app.renderer, sx, sy);
  float ox = dst->x / sx, oy = dst->y / sy;
  SDL_FRect rim = {ox + x - 5, oy + y - 5, 11, 11}, box = {ox + x - 4, oy + y - 4, 9, 9};
  SDL_SetRenderDrawColor(app.renderer, 24, 24, 40, 255);
  SDL_RenderFillRect(app.renderer, &rim);
  SDL_SetRenderDrawColor(app.renderer, 248, 216, 0, 255);
  SDL_RenderFillRect(app.renderer, &box);
  SDL_SetRenderDrawColor(app.renderer, 24, 24, 40, 255);
  SDL_RenderDebugText(app.renderer, ox + x - 3, oy + y - 3, "P");
  SDL_SetRenderScale(app.renderer, 1, 1);
}

static void cheevosLoad(void) {
  cheevos_load_game(cheevosRom->data, cheevosRom->size, app.md ? tg_game_md_ram(app.game) : tg_game_wram(app.game), app.md);
}

// RetroAchievements: on once the player has logged in (the launcher keeps the user name and
// the token the server gave, never the password, in cheevos.txt). Not while replaying.
static void startCheevos(const TgRom* rom) {
  cheevosRom = rom;
  if(app.replaying) return;
  char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
  if(pref == NULL) return;
  char path[2400];
  snprintf(path, sizeof(path), "%scheevos.txt", pref);
  SDL_free(pref);
  char* text = SDL_LoadFile(path, NULL);
  if(text == NULL) return;
  char user[128] = "", token[128] = "";
  for(char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
    if(strncmp(line, "user ", 5) == 0) SDL_strlcpy(user, line + 5, sizeof(user));
    else if(strncmp(line, "token ", 6) == 0) SDL_strlcpy(token, line + 6, sizeof(token));
  }
  SDL_free(text);
#if defined(__ANDROID__)
  char os[32];
  snprintf(os, sizeof(os), "Android %d", SDL_GetAndroidSDKVersion());
#elif defined(SDL_PLATFORM_IOS)
  const char* os = "iOS";
#elif defined(__APPLE__)
  const char* os = "macOS";
#elif defined(_WIN32)
  const char* os = "Windows";
#else
  const char* os = "Linux";
#endif
  cheevos_start(user, token, os);
  cheevosLoad();
}

// A RetroAchievements message: a dark bar at the top of the picture, sliding in and out.
static void drawCheevosPopup(const SDL_FRect* dst, int srcW) {
  CheevosPopup p;
  float t;
  if(!cheevos_popup(&p, &t)) return;
  float sx = dst->w / srcW, sy = dst->h / SNES_H;
  float slide = t < 0.06f ? t / 0.06f : t > 0.94f ? (1 - t) / 0.06f : 1;
  char title[112];
  if(p.unlock) snprintf(title, sizeof(title), app.langPt ? "DESBLOQUEADA: %s (%u)" : "UNLOCKED: %s (%u)", p.title, p.points);
  else snprintf(title, sizeof(title), "%s", p.title);
  // Long lines are cut to the picture's width (8 game pixels a letter).
  int fit = srcW / 8 - 2;
  if((int) strlen(title) > fit) title[fit] = 0;
  char text[2][64] = {"", ""};
  const char* s = p.text;
  for(int line = 0; line < 2 && *s; line++) {  // two lines at most, broken between words
    int n = (int) strlen(s);
    if(n > fit) {
      n = fit;
      while(n > 0 && s[n] != ' ') n--;
      if(n == 0) n = fit;
    }
    snprintf(text[line], sizeof(text[line]), "%.*s", n, s);
    s += n;
    while(*s == ' ') s++;
  }
  int lines = 1 + (text[0][0] != 0) + (text[1][0] != 0);
  float h = 6 + 10 * (float) lines;
  float ox = dst->x / sx, oy = dst->y / sy - h * (1 - slide);
  SDL_SetRenderScale(app.renderer, sx, sy);
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(app.renderer, 16, 10, 32, 225);
  SDL_FRect bar = {ox, oy, (float) srcW, h};
  SDL_RenderFillRect(app.renderer, &bar);
  SDL_SetRenderDrawColor(app.renderer, 255, 160, 70, 255);
  SDL_FRect edge = {ox, oy + h - 1, (float) srcW, 1};
  SDL_RenderFillRect(app.renderer, &edge);
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
  if(p.unlock) SDL_SetRenderDrawColor(app.renderer, 248, 216, 0, 255);
  else SDL_SetRenderDrawColor(app.renderer, 255, 160, 70, 255);
  SDL_RenderDebugText(app.renderer, ox + 8, oy + 4, title);
  SDL_SetRenderDrawColor(app.renderer, 240, 240, 240, 255);
  for(int i = 0; i < 2; i++) if(text[i][0]) SDL_RenderDebugText(app.renderer, ox + 8, oy + 14 + 10 * (float) i, text[i]);
  SDL_SetRenderScale(app.renderer, 1, 1);
}

// Blurred sides: the picture shrunk to 16x14 in two smooth steps and drawn back up over the
// whole screen (cropped, not stretched), darkened, behind the picture itself.
static SDL_Texture* blurTarget(SDL_Texture* t, int w, int h) {
  if(t) return t;
  t = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
  if(t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
  return t;
}

static void drawBlurFill(SDL_Texture* tex, const SDL_FRect* src, double picW, double picH, int outW, int outH) {
  app.blurMid = blurTarget(app.blurMid, 64, 56);
  app.blurSmall = blurTarget(app.blurSmall, 16, 14);
  if(app.blurMid == NULL || app.blurSmall == NULL) return;
  SDL_ScaleMode mode = SDL_SCALEMODE_NEAREST;
  SDL_GetTextureScaleMode(tex, &mode);
  SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
  SDL_SetRenderTarget(app.renderer, app.blurMid);
  SDL_RenderTexture(app.renderer, tex, src, NULL);
  SDL_SetRenderTarget(app.renderer, app.blurSmall);
  SDL_RenderTexture(app.renderer, app.blurMid, NULL, NULL);
  SDL_SetRenderTarget(app.renderer, NULL);
  SDL_SetTextureScaleMode(tex, mode);
  double cover = SDL_max(outW / picW, outH / picH) * 1.08;  // a little past the edges
  SDL_FRect all = {(float) ((outW - picW * cover) / 2), (float) ((outH - picH * cover) / 2), (float) (picW * cover), (float) (picH * cover)};
  SDL_SetTextureColorMod(app.blurSmall, 140, 140, 140);
  SDL_RenderTexture(app.renderer, app.blurSmall, NULL, &all);
  SDL_SetTextureColorMod(app.blurSmall, 255, 255, 255);
}

// The other player's view in a small window at the top, in the sky: like a mirror.
static void drawInset(const SDL_FRect* dst, int srcW) {
  if(!app.insetShown || app.insetTexture == NULL) return;
  float sx = dst->w / srcW, sy = dst->h / SNES_H;
  float x, y, w, h;
  tg_game_inset_rect(app.game, &x, &y, &w, &h);
  float edge = SDL_max(1.0f, SDL_roundf(sy));
  SDL_FRect r = {SDL_roundf(dst->x + x * sx), SDL_roundf(dst->y + y * sy), SDL_roundf(w * sx), SDL_roundf(h * sy)};
  SDL_FRect light = {r.x - edge, r.y - edge, r.w + 2 * edge, r.h + 2 * edge};
  SDL_FRect dark = {light.x - edge, light.y - edge, light.w + 2 * edge, light.h + 2 * edge};
  SDL_SetRenderDrawColor(app.renderer, 24, 24, 40, 255);
  SDL_RenderFillRect(app.renderer, &dark);
  SDL_SetRenderDrawColor(app.renderer, 232, 232, 240, 255);
  SDL_RenderFillRect(app.renderer, &light);
  SDL_RenderTexture(app.renderer, app.insetTexture, NULL, &r);
}

static void presentImpl(void) {
  int outW, outH;
  SDL_GetCurrentRenderOutputSize(app.renderer, &outW, &outH);
  // Picture size in output pixels before scaling: 256x224 (or wider) with the chosen pixel
  // aspect.
  int margin = tg_port_wide_margin;
  // The Mega Drive game's races have their own picture at full height even when it isn't
  // wider (margin 0).
  bool wide = (margin > 0 || app.md) && app.wideTexture && app.wideTextureW == SNES_W + 2 * margin &&
              !app.wideBlank;
  // The Mega Drive game is 320 pixels across in most screens (256 in some): the same 4:3
  // picture with narrower pixels.
  int baseW = app.md ? tg_game_pic_width(app.game) : SNES_W;
  // All 224 lines, as the original shows them (black bands in races and menus included).
  int picTop = 0;
  int picLines = SNES_H;
  int srcW = wide ? app.wideTextureW : baseW;
  SDL_Texture* tex = wide ? app.wideTexture : app.texture;
  double picW = (app.aspect == ASPECT_4_3 ? SNES_H * 4.0 / 3.0 / baseW : 1.0) * srcW;
  double picH = picLines;
  double scale = SDL_min(outW / picW, outH / picH);
  if(app.integerScale && scale >= 1.0) scale = SDL_floor(scale);
  SDL_FRect dst;
  dst.w = (float) (picW * scale);
  dst.h = (float) (picH * scale);
  dst.x = (float) SDL_floor((outW - dst.w) / 2);
  dst.y = (float) SDL_floor((outH - dst.h) / 2);
  // The framebuffer is 512x480 with 2x2 pixels; the 224 visible lines start at y=16.
  SDL_FRect src = {0, (float) (16 + 2 * picTop), (float) (2 * baseW), (float) (picLines * 2)};
  if(wide) src = (SDL_FRect) {0, 0, (float) srcW, SNES_H};
  SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
  SDL_RenderClear(app.renderer);
  if(app.blurFill && (dst.w < outW - 2 || dst.h < outH - 2)) drawBlurFill(tex, &src, picW, picH, outW, outH);
  if(app.filter == FILTER_SMOOTH) {
    int k = (int) SDL_ceil(SDL_max(dst.w / srcW, dst.h / picLines));
    if(k < 1) k = 1;
    if(k > 8) k = 8;
    if(app.upscaled == NULL || app.upscaledFactor != k || app.upscaledW != srcW) {
      if(app.upscaled) SDL_DestroyTexture(app.upscaled);
      app.upscaled = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, srcW * k, picLines * k);
      if(app.upscaled) SDL_SetTextureScaleMode(app.upscaled, SDL_SCALEMODE_LINEAR);
      app.upscaledFactor = k;
      app.upscaledW = srcW;
    }
    if(app.upscaled) {
      SDL_SetRenderTarget(app.renderer, app.upscaled);
      SDL_RenderTexture(app.renderer, tex, &src, NULL);
      SDL_SetRenderTarget(app.renderer, NULL);
      SDL_RenderTexture(app.renderer, app.upscaled, NULL, &dst);
    } else {
      SDL_RenderTexture(app.renderer, tex, &src, &dst);
    }
  } else {
    SDL_RenderTexture(app.renderer, tex, &src, &dst);
  }
  drawInset(&dst, srcW);
  if(app.filter == FILTER_SCANLINES && dst.h >= picLines * 2) {
    // Darken the lower part of every line, as the gaps between a CRT's scanlines.
    // A line is rarely a whole number of pixels: each pixel row darkens by how much of it the
    // gap covers, or the gaps would come out some thicker than others, in bands.
    double line = (double) dst.h / picLines;
    int rows = (int) SDL_ceil(dst.h);
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
    for(int row = 0; row < rows; row++) {
      double covered = 0;
      for(int y = (int) (row / line); y < picLines && y * line < row + 1; y++) {
        double from = SDL_max((double) row, (y + 0.6) * line);
        double to = SDL_min(row + 1.0, (y + 1) * line);
        if(to > from) covered += to - from;
      }
      int alpha = (int) (covered * 96 + 0.5);
      if(alpha == 0) continue;
      SDL_FRect r = {dst.x, dst.y + row, dst.w, 1};
      SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, (Uint8) alpha);
      SDL_RenderFillRect(app.renderer, &r);
    }
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
  }
  drawRearWarnings(&dst);
  drawLapCounters(&dst, srcW);
  drawRivalPit(&dst, srcW);
  drawPitMark(&dst, srcW);
  drawCheevosPopup(&dst, srcW);
#ifdef SDL_PLATFORM_IOS
  if(!menuOpen()) tg_ios_touch_draw(app.window, app.renderer);  // the menu takes touches itself
#endif
#ifndef __ANDROID__
  if(menuOpen()) drawMenu();  // Android's is GameMenu.java, over the game
#endif
  devShot();
  SDL_RenderPresent(app.renderer);
}

static void startRecording(void) {
  const char* base = SDL_GetBasePath();
  char dir[2048];
  snprintf(dir, sizeof(dir), "%srecordings", base ? base : "");
  if(!SDL_CreateDirectory(dir)) {
    char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
    if(pref == NULL) return;
    snprintf(dir, sizeof(dir), "%srecordings", pref);
    SDL_free(pref);
    if(!SDL_CreateDirectory(dir)) return;
  }
  SDL_Time now;
  SDL_DateTime t;
  SDL_GetCurrentTime(&now);
  SDL_TimeToDateTime(now, &t, true);
  char path[2300];
  snprintf(path, sizeof(path), "%s/session-%04d%02d%02d-%02d%02d%02d.txt", dir, t.year, t.month, t.day, t.hour, t.minute, t.second);
  app.record = fopen(path, "w");
  if(app.record) {
    fprintf(app.record, "# Top Gear input recording from power-on. Replay: tg_headless --input <this file>\n");
    fprintf(app.record, "# ROM SHA-256 %s\n", TG_ROM_SHA256);
    fprintf(app.record, app.original ? "# Played with the original code (--original)\n"
                                     : "# Played with the C race code: replay with tg_headless --port native --quick-title\n");
  }
  snprintf(app.coveragePath, sizeof(app.coveragePath), "%s/coverage.tgcov", dir);
  app.coverage = SDL_malloc(sizeof(TgCoverage));
  if(app.coverage) {
    tg_coverage_load(app.coverage, app.coveragePath);
    tg_game_set_coverage(app.game, app.coverage);
  }
}

// A network race on Android, for finding what went wrong on a device: its buttons from power-on
// (both players', as they were used), into dir: a folder adb can read on every device
// (Android/media/<app>/recordings, which GameActivity passes as --net-record). Only the last
// kNetRecordKeep races stay, each up to kNetRecordMost bytes; written out every two seconds,
// as Android closes apps without warning. Replay on a computer with TG_NET_PLAYER (the
// device's player, in the file) and --replay.
enum { kNetRecordKeep = 5, kNetRecordMost = 4 << 20 };

// The options, as comments of the recording (the replay sets them by hand).
static void recordSettings(const char* when) {
  if(app.record == NULL) return;
  fprintf(app.record, "# %s:", when);
  for(size_t i = 0; i < SDL_arraysize(kSettings); i++) fprintf(app.record, " %s %d", kSettings[i].name, *kSettings[i].value ? 1 : 0);
  fprintf(app.record, "\n");
}

static int compareNames(const void* a, const void* b) { return strcmp(*(char* const*) a, *(char* const*) b); }

static void startNetRecording(const char* dir) {
  if(!SDL_CreateDirectory(dir)) return;
  int count = 0;
  char** old = SDL_GlobDirectory(dir, "net-*.txt", 0, &count);
  if(old) {
    qsort(old, (size_t) count, sizeof(char*), compareNames);   // by date: the oldest first
    for(int i = 0; i + kNetRecordKeep - 1 < count; i++) {
      char path[2300];
      snprintf(path, sizeof(path), "%s/%s", dir, old[i]);
      SDL_RemovePath(path);
    }
    SDL_free(old);
  }
  SDL_Time now;
  SDL_DateTime t;
  SDL_GetCurrentTime(&now);
  SDL_TimeToDateTime(now, &t, true);
  char path[2300];
  snprintf(path, sizeof(path), "%s/net-%04d%02d%02d-%02d%02d%02d.txt", dir, t.year, t.month, t.day, t.hour, t.minute, t.second);
  app.record = fopen(path, "w");
  if(app.record == NULL) return;
  fprintf(app.record, "# TP4Droid network race, buttons from power-on. Replay: TG_NET_PLAYER=%d topgear --replay <this file>\n", net_local_player());
  fprintf(app.record, "# this device: player %d; view: %s%s\n", net_local_player(), app.netSolo ? "own" : "both",
          app.netSolo && app.netInset ? " with the other's window" : "");
  fprintf(app.record, "# ROM SHA-256 %s\n", TG_ROM_SHA256);
  recordSettings("options at the start");
}

static void stopRecording(void) {
  if(app.record) {
    uint8_t d[32];
    tg_sha256(tg_game_wram(app.game), 0x20000, d);
    fprintf(app.record, "# end frame %u wram ", app.frame);
    for(int i = 0; i < 32; i++) fprintf(app.record, "%02x", d[i]);
    fprintf(app.record, "\n");
    fclose(app.record);
    app.record = NULL;
  }
  if(app.coverage) {
    tg_game_set_coverage(app.game, NULL);
    tg_coverage_save(app.coverage, app.coveragePath);
    SDL_free(app.coverage);
    app.coverage = NULL;
  }
}

// Controller rumble in races: a knock when a car bumps something (counted where the game
// sets its "bumped" flag, which the sound code clears again, often within the frame), a
// steady rumble for as long as its nitro burns ($1E6C/$1E6E bit 15 stays set while it does),
// and a light one while its tyres skid (Top Gear: the tyre smoke word $1E66/$1E68, outside
// the revs on the start line). Pad 1 drives the first car, pad 2 the second. Top Gear 2 and
// 3000 count knocks, nitro bursts and skidding updates in their C ports; a burst there lasts
// about as long as Top Gear's (kNitroFrames), and a skid lasts until no update has counted for
// longer than the three frames the original takes over one (kSkidFrames). Playing by touch on Android (no pad 1), the device vibrates
// for player 1.
enum { kNitroFrames = 150, kSkidFrames = 4 };

// pad: which controller (0 or 1); the first one's car is also the device's (touch).
static void rumbleOne(int p, bool bumpStart, bool nitroOn, bool skidOn) {
  float k = app.rumbleStrong ? 1.0f : 0.5f;
  SDL_Gamepad* pad = app.pads[p];
  // A knock is felt to its end: the nitro's and the tyres' rumble would cut it short.
  static Uint64 knockEnd[2];
  Uint64 t = SDL_GetTicks();
  if(bumpStart) {
    knockEnd[p] = t + (pad ? (app.rumbleStrong ? 260 : 160) : (app.rumbleStrong ? 220 : 120));
    if(pad) SDL_RumbleGamepad(pad, (Uint16) (0xC000 * k), (Uint16) (0xFFFF * k), app.rumbleStrong ? 260 : 160);
#ifdef __ANDROID__
    else if(p == 0) androidVibrate(app.rumbleStrong ? 220 : 120, app.rumbleStrong ? 1.0f : 0.55f);
#endif
  } else if(t < knockEnd[p]) {
  } else if(nitroOn) {
    // Topped up every frame, so it stops within a few frames of the nitro running out.
    if(pad) SDL_RumbleGamepad(pad, (Uint16) (0x5000 * k), (Uint16) (0xA000 * k), 80);
#ifdef __ANDROID__
    else if(p == 0) {
      static Uint64 lastBuzz;
      Uint64 now = SDL_GetTicks();
      if(now - lastBuzz >= 60) { androidVibrate(80, app.rumbleStrong ? 0.6f : 0.3f); lastBuzz = now; }
    }
#endif
  } else if(skidOn) {
    // Gently: a rumble of the road rather than a knock. Both motors alike: a handheld with one
    // vibrator plays the second one's strength alone.
    if(pad) SDL_RumbleGamepad(pad, (Uint16) (0x3800 * k), (Uint16) (0x3800 * k), 80);
#ifdef __ANDROID__
    else if(p == 0) {
      // A phone's vibrator can't rumble softly for long without buzzing: short light taps.
      static Uint64 lastTap;
      Uint64 now = SDL_GetTicks();
      if(now - lastTap >= 90) { androidVibrate(20, app.rumbleStrong ? 0.35f : 0.18f); lastTap = now; }
    }
#endif
  }
}

static void rumble(void) {
  static uint32_t lastIrqs;
  static uint8_t lastBump[2];
  static int nitroLeft[2], skidLeft[2];
  bool inRace = tg_port_race_irqs != lastIrqs;
  lastIrqs = tg_port_race_irqs;
  const uint8_t* ram = tg_game_wram(app.game);
  bool tg2 = app.gameId != TG_GAME_TOPGEAR;  // and 3000
  static uint32_t lastBumps[2], lastNitros[2], lastSkids[2], lastKnocks[2];
  // The Mega Drive game (its own code runs the race for two): read from its memory, md_rumble.h.
  static uint32_t lastMdRace;
  uint32_t mdCount = app.md ? tg_game_md_race_updates(app.game) : 0;
  bool mdRace = mdCount != lastMdRace;
  lastMdRace = mdCount;
  for(int p = 0; p < 2; p++) {
    uint8_t bump;
    bool nitro, demo, skid = false;
    if(app.md) {
      uint8_t hit = 0, burst = 0, sliding = 0;
      md_race_rumble(tg_game_md_ram(app.game), mdRace, p, &hit, &burst, &sliding);
      bump = hit;
      nitro = burst;
      skid = sliding;
      demo = false;  // md_race_rumble leaves the demo out
    } else if(tg2) {
      // The C ports count each player's knocks, nitro bursts and skids. Top Gear 2's $FF1A: the
      // demo; Top Gear 3000's $03DC: who drives each car (bits 4 and 5, none in the demo).
      bump = tg2_rumble_bump[p] != lastBumps[p];
      if(tg2_rumble_nitro[p] != lastNitros[p]) nitroLeft[p] = kNitroFrames;
      lastBumps[p] = tg2_rumble_bump[p];
      lastNitros[p] = tg2_rumble_nitro[p];
      if(nitroLeft[p] > 0) nitroLeft[p]--;
      nitro = nitroLeft[p] > 0;
      if(tg2_rumble_skid[p] != lastSkids[p]) skidLeft[p] = kSkidFrames;
      else if(skidLeft[p] > 0) skidLeft[p]--;
      lastSkids[p] = tg2_rumble_skid[p];
      skid = skidLeft[p] > 0;
      demo = app.gameId == TG_GAME_TOPGEAR2 ? (ram[0xFF1A] | ram[0xFF1B]) != 0 : !(ram[0x03DC] & (0x10 << p));
    } else {
      bump = inRace && tg_rumble_bump[p] != lastKnocks[p];
      lastKnocks[p] = tg_rumble_bump[p];
      nitro = inRace && (ram[0x1E6D + 2 * p] & 0x80);
      skid = inRace && (ram[0x1E67 + 2 * p] & 0x80) && !(ram[0x1EF5 + p] & 0x14);  // not revving or finished
      demo = ram[0x1FF6] != 0;
    }
    // In a network race only this device's car: its player's controller is the first one.
    int pad = app.net ? (p + 1 == net_local_player() ? 0 : -1) : p;
    if(app.rumble && !demo && pad >= 0) rumbleOne(pad, bump && !lastBump[p], nitro, skid);  // not in the attract demo
    lastBump[p] = bump;
  }
}

// Widescreen: the margin that makes the picture as wide as the window.
static int wantedMargin(void) {
  if(!app.wide || !app.wideOk) return 0;
  int outW, outH;
  if(!SDL_GetCurrentRenderOutputSize(app.renderer, &outW, &outH) || outH <= 0) return 0;
  double pixel = app.aspect == ASPECT_4_3 ? SNES_H * 4.0 / 3.0 / SNES_W : 1.0;
  int m = (int) SDL_floor(((double) outW / outH * SNES_H / pixel - SNES_W) / 2);
  return m < 0 ? 0 : m > 96 ? 96 : m;
}

// The game's picture into the textures.
// TV colours: a CRT's gamma (about 2.5 against a PC screen's 2.2) and 10% more saturation.
static void tvColours(uint32_t* p, size_t n) {
  static uint8_t lut[256];
  static bool ready;
  if(!ready) {
    for(int i = 0; i < 256; i++) lut[i] = (uint8_t) SDL_lroundf(255.0f * SDL_powf(i / 255.0f, 2.5f / 2.2f));
    ready = true;
  }
  // Neighbouring pixels are usually the same colour (each game pixel is two wide), so the last
  // answer is kept.
  uint32_t lastIn = 0, lastOut = 0;
  bool have = false;
  for(size_t i = 0; i < n; i++) {
    if(have && p[i] == lastIn) {
      p[i] = lastOut;
      continue;
    }
    lastIn = p[i];
    int r = lut[(p[i] >> 16) & 0xff], g = lut[(p[i] >> 8) & 0xff], b = lut[p[i] & 0xff];
    int y = (r * 77 + g * 150 + b * 29) >> 8;
    r = y + (r - y) * 11 / 10;
    g = y + (g - y) * 11 / 10;
    b = y + (b - y) * 11 / 10;
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    p[i] = lastOut = (uint32_t) (r << 16 | g << 8 | b);
    have = true;
  }
}

// The other player's view (netInset), for drawInset.
static void uploadInset(void) {
  const uint32_t* inset = tg_game_inset_pixels(app.game);
  app.insetShown = inset != NULL;
  if(inset == NULL) return;
  static uint32_t tv[TG_INSET_W * TG_INSET_H];
  if(app.tvColour) {
    memcpy(tv, inset, sizeof(tv));
    tvColours(tv, SDL_arraysize(tv));
    inset = tv;
  }
  if(app.insetTexture == NULL) {
    app.insetTexture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, TG_INSET_W, TG_INSET_H);
    if(app.insetTexture) SDL_SetTextureScaleMode(app.insetTexture, SDL_SCALEMODE_LINEAR);
  }
  if(app.insetTexture) SDL_UpdateTexture(app.insetTexture, NULL, inset, TG_INSET_W * 4);
}

static void uploadPicture(void) {
  uploadInset();
  if(app.tvColour) {
    // Converted in ordinary memory: reading back from a locked texture can be very slow, as
    // the driver may hand out memory that's only quick to write.
    static uint32_t tv[TG_FB_MD_WIDTH * TG_FB_HEIGHT];
    int fbW = tg_game_fb_width(app.game);
    tg_game_get_pixels(app.game, (uint8_t*) tv);
    tvColours(tv, (size_t) fbW * TG_FB_HEIGHT);
    SDL_UpdateTexture(app.texture, NULL, tv, fbW * 4);
  } else {
    void* pixels;
    int pitch;
    if(SDL_LockTexture(app.texture, NULL, &pixels, &pitch)) {
      tg_game_get_pixels(app.game, pixels);
      SDL_UnlockTexture(app.texture);
    }
  }
  const uint32_t* wide = tg_game_wide_pixels(app.game);
  static uint32_t wideTv[(SNES_W + 2 * 96) * SNES_H];
  if(wide && app.tvColour) {
    size_t n = (size_t) (SNES_W + 2 * tg_port_wide_margin) * SNES_H;
    if(n <= SDL_arraysize(wideTv)) {
      memcpy(wideTv, wide, n * 4);
      tvColours(wideTv, n);
      wide = wideTv;
    }
  }
  if(wide) {
    int w = SNES_W + 2 * tg_port_wide_margin;
    if(app.wideTexture == NULL || app.wideTextureW != w) {
      if(app.wideTexture) SDL_DestroyTexture(app.wideTexture);
      app.wideTexture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, SNES_H);
      if(app.wideTexture) SDL_SetTextureScaleMode(app.wideTexture, SDL_SCALEMODE_NEAREST);
      app.wideTextureW = w;
    }
    if(app.wideTexture) SDL_UpdateTexture(app.wideTexture, NULL, wide, w * 4);
    // Menus and other screens the game doesn't widen come with black side columns: those are
    // shown as the 4:3 picture they are, so the blurred sides can fill around them.
    int m = tg_port_wide_margin;
    bool blank = m > 0;
    for(int y = 0; y < SNES_H && blank; y++) {
      const uint32_t* row = wide + (size_t) y * w;
      for(int x = 0; x < m; x++) {
        if((row[x] | row[w - 1 - x]) & 0xFFFFFF) { blank = false; break; }
      }
    }
    app.wideBlank = blank;
  } else {
    app.wideBlank = true;  // none this frame: the Mega Drive game outside a race
  }
}

// Runs one frame of the game. False if it can't yet: in a network race, until the other
// player's buttons for it have arrived.
// Top Gear 2's music: its own (whole under the sound effects, or not), or the Mega Drive
// version's. The latter changes when the game hears back from its sound chip a little, so it's
// off in network races (the two copies would differ) and replays (they'd go astray).
static bool mdMusicOk(void) { return app.mdRom != NULL && !app.net && !app.replaying; }
static void applyMusic(void) {
  if(app.md) {
    app.mdActive = tg_game_set_md_music(app.game, app.mdMix ? app.mdGameRom : NULL, 0, AUDIO_RATE);
    return;
  }
  bool md = app.mdMusic && mdMusicOk();
  if(md != app.mdActive) app.mdActive = tg_game_set_md_music(app.game, md ? app.mdRom : NULL, app.mdRomSize, AUDIO_RATE);
  tg_game_set_music_keep(app.game, !app.mdActive && app.keepMusic && app.keepMusicOk);
}

// The Mega Drive ROM, kept as "Top Gear 2 (Mega Drive).md" in the game's folder (the
// launcher imports it there) or the settings folder.
static void loadMdRom(void) {
  const char* dirs[2] = {SDL_GetBasePath(), NULL};
  char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
  dirs[1] = pref;
  for(int i = 0; i < 2 && app.mdRom == NULL; i++) {
    if(dirs[i] == NULL) continue;
    char path[2400];
    snprintf(path, sizeof(path), "%sTop Gear 2 (Mega Drive).md", dirs[i]);
    size_t size = 0;
    void* data = SDL_LoadFile(path, &size);
    if(data == NULL) continue;
    MdMusic* probe = md_music_create(data, size);
    if(probe) {
      md_music_free(probe);
      app.mdRom = data;
      app.mdRomSize = size;
    } else {
      SDL_free(data);
    }
  }
  SDL_free(pref);
}

// ---- Crash reports (a testing aid) ----
// The last two minutes are kept: the whole machine every 2 seconds and the buttons of every
// frame. "Save a crash report" in the options menu writes them to crash-<date>/ in the game's
// folder, to be replayed with tg_headless (see crashReportSave) up to where something went
// wrong. Nothing is kept in a network race or while replaying a recording.
enum { CR_EVERY = 120, CR_SLOTS = 60, CR_FRAMES = CR_EVERY * CR_SLOTS };
static struct {
  uint8_t* state[CR_SLOTS];
  int size[CR_SLOTS], cap[CR_SLOTS];
  uint32_t frame[CR_SLOTS];
  bool valid[CR_SLOTS];
  int next;        // the slot the next state goes in
  uint32_t last;   // the frame the last state was kept before
  bool any;
  uint32_t input[CR_FRAMES][2];
  int margin[CR_FRAMES];
  bool smooth[CR_FRAMES];
  bool highFps[CR_FRAMES];
} cr;

// Before a frame runs (after a reset or a checkpoint has been loaded), with its buttons.
static void crashReportFrame(const uint32_t input[3], int margin, bool restarted) {
  if(app.net || app.replaying) return;
  uint32_t f = app.frame;
  if(restarted) {  // what came before can't be replayed into this
    for(int s = 0; s < CR_SLOTS; s++) cr.valid[s] = false;
    cr.any = false;
  }
  if(!cr.any || f - cr.last >= CR_EVERY) {
    int size = tg_game_save_state(app.game, NULL);
    int s = cr.next;
    if(size > 0 && size > cr.cap[s]) {
      free(cr.state[s]);
      cr.state[s] = malloc((size_t) size);
      cr.cap[s] = cr.state[s] ? size : 0;
    }
    if(size > 0 && cr.state[s]) {
      tg_game_save_state(app.game, cr.state[s]);
      cr.size[s] = size;
      cr.frame[s] = f;
      cr.valid[s] = true;
      cr.next = (s + 1) % CR_SLOTS;
      cr.last = f;
      cr.any = true;
    }
  }
  cr.input[f % CR_FRAMES][0] = input[1];
  cr.input[f % CR_FRAMES][1] = input[2];
  cr.margin[f % CR_FRAMES] = margin;
  cr.smooth[f % CR_FRAMES] = app.smooth && app.smoothOk;
  cr.highFps[f % CR_FRAMES] = app.highFps && app.highFpsOk;
}

static bool writeFile(const char* path, const void* data, size_t size) {
  FILE* f = fopen(path, "wb");
  if(f == NULL) return false;
  bool ok = fwrite(data, 1, size, f) == size;
  return fclose(f) == 0 && ok;
}

// crash-<date>/: the oldest state kept (start.state), every frame's buttons from there
// (input.txt, frames counted from it), the states in between (at-<frame>.state, the same
// count) and the machine now (now.state). Replay:
//   tg_headless --rom <rom> --port native --resume start.state --input input.txt --frames <n>
static void crashReportSave(void) {
  if(!cr.any) return;
  int oldest = -1;
  for(int s = 0; s < CR_SLOTS; s++)
    if(cr.valid[s] && (oldest < 0 || cr.frame[s] < cr.frame[oldest])) oldest = s;
  if(oldest < 0) return;
  uint32_t base = cr.frame[oldest];
  const char* root = SDL_GetBasePath();
  SDL_Time now;
  SDL_DateTime t;
  SDL_GetCurrentTime(&now);
  SDL_TimeToDateTime(now, &t, true);
  char dir[2400], path[2600];
  snprintf(dir, sizeof(dir), "%scrash-%04d%02d%02d-%02d%02d%02d", root ? root : "", t.year, t.month, t.day, t.hour, t.minute, t.second);
  if(!SDL_CreateDirectory(dir)) return;
  snprintf(path, sizeof(path), "%s/start.state", dir);
  writeFile(path, cr.state[oldest], (size_t) cr.size[oldest]);
  for(int s = 0; s < CR_SLOTS; s++) {
    if(!cr.valid[s] || s == oldest) continue;
    snprintf(path, sizeof(path), "%s/at-%06u.state", dir, cr.frame[s] - base);
    writeFile(path, cr.state[s], (size_t) cr.size[s]);
  }
  int size = tg_game_save_state(app.game, NULL);
  uint8_t* data = size > 0 ? malloc((size_t) size) : NULL;
  if(data) {
    tg_game_save_state(app.game, data);
    snprintf(path, sizeof(path), "%s/now.state", dir);
    writeFile(path, data, (size_t) size);
    free(data);
  }
  snprintf(path, sizeof(path), "%s/input.txt", dir);
  FILE* f = fopen(path, "w");
  if(f) {
    fprintf(f, "# Crash report: %u frames from start.state (frame %u of the session) to the report.\n", app.frame - base, base);
    fprintf(f, "# Game %d; language %s, high frame rate %d, full view %d, tall road %d, map top %d, speed bottom %d, ghost %d, side by side %d, Mega Drive music %d\n",
            app.gameId, app.langPt ? "pt" : "en", app.highFps, app.fullView, app.tallRoad, app.mapTop, app.speedBottom, app.ghost, app.sideBySide, app.mdActive);
    fprintf(f, "0 fullview %s\n0 tallroad %s\n0 maptop %s\n0 speedbottom %s\n0 ghost %s\n0 sidebyside %s\n",
            app.fullView ? "on" : "off", app.tallRoad ? "on" : "off", app.mapTop ? "on" : "off", app.speedBottom ? "on" : "off",
            app.ghost ? "on" : "off", app.sideBySide ? "on" : "off");
    uint32_t last[2] = {~0u, ~0u};
    int lastMargin = -1, lastSmooth = -1, lastHighFps = -1;
    for(uint32_t k = base; k < app.frame; k++) {
      uint32_t i = k % CR_FRAMES;
      if(cr.margin[i] != lastMargin) { fprintf(f, "%u wide %d\n", k - base, cr.margin[i]); lastMargin = cr.margin[i]; }
      if((int) cr.smooth[i] != lastSmooth) { fprintf(f, "%u smooth %s\n", k - base, cr.smooth[i] ? "on" : "off"); lastSmooth = cr.smooth[i]; }
      if((int) cr.highFps[i] != lastHighFps) { fprintf(f, "%u highfps %s\n", k - base, cr.highFps[i] ? "on" : "off"); lastHighFps = cr.highFps[i]; }
      for(int p = 0; p < 2; p++) {
        if(cr.input[i][p] == last[p]) continue;
        char names[96];
        tg_format_buttons(cr.input[i][p], names, sizeof(names));
        fprintf(f, "%u %d %s\n", k - base, p + 1, names);
        last[p] = cr.input[i][p];
      }
    }
    fclose(f);
  }
  SDL_Log("Crash report saved in %s", dir);
}

static bool runFrameImpl(int samples) {
  int firstPlayer = app.net ? net_local_player() : 1;
  uint32_t input[3] = {0, app.keys[1] | padButtons(app.pads[0], firstPlayer), app.keys[2] | padButtons(app.pads[1], 2)};
#ifdef __ANDROID__
  input[1] |= (uint32_t) SDL_GetAtomicInt(&touchButtons);
#endif
#ifdef SDL_PLATFORM_IOS
  uint32_t iosTouch = tg_ios_touch_buttons();
  input[1] |= iosTouch;
#endif
  {
    // For checking the app without a player (a developer's aid): TG_PLAY_INPUT, a recording
    // the buttons come from, as if played now (--replay plays it as a recording: no saves).
    static TgInputScript play;
    static int playing = -1;
    if(playing < 0) {
      char error[256];
      const char* path = SDL_getenv("TG_PLAY_INPUT");
      playing = path != NULL && tg_input_script_load(path, &play, error, sizeof(error));
      if(playing) tg_port_quick_title = false;  // as the recording was made
    }
    if(playing && !app.net && !app.replaying) {
      tg_input_script_advance(&play, app.frame);
      input[1] |= play.state[1];
      input[2] |= play.state[2];
    }
  }
  // Keys or the touch controls on a button the analog controls press too: all the way.
  for(int p = 1; p <= 2; p++) {
    uint32_t digital = app.keys[p];
#ifdef __ANDROID__
    if(p == 1) digital |= (uint32_t) SDL_GetAtomicInt(&touchButtons);
#endif
#ifdef SDL_PLATFORM_IOS
    if(p == 1) digital |= iosTouch;
#endif
    uint32_t gas = 0, brake = 0;
    raceButtons(p == 1 ? firstPlayer : 2, &gas, &brake);
    if(digital & (TG_BTN_LEFT | TG_BTN_RIGHT)) input[p] &= ~TG_STEER_MASK;
    if(digital & gas) input[p] &= ~TG_GAS_MASK;
    if(digital & brake) input[p] &= ~TG_BRAKE_MASK;
  }
  bool reset = app.resetRequested;
  app.resetRequested = false;
  bool resumeState = false;
  int resumeSlot = 0;
  if(reset) {
    if(app.continueRequested) {
      // --slot N with --continue, at start; else the one being played, or the last.
      resumeSlot = app.slotReplace ? app.slotReplace : slotToContinue();
      app.slotReplace = 0;
    }
    if(app.slot) app.slotBefore = app.slot;
    app.slot = 0;
    tg_port_resume = resumeSlot && loadCheckpoint(resumeSlot);
    if(tg_port_resume) app.slot = resumeSlot;
    resumeState = resumeSlot && (app.gameId == TG_GAME_TOPGEAR3000 || app.md);
    if(resumeSlot && !tg_port_resume && !resumeState) slotNotice(1);
    if(tg_port_resume && app.record) fprintf(app.record, "# %u: carried on from a championship checkpoint (can't be replayed)\n", app.frame);
  }
  app.continueRequested = false;
  if(app.net) {
    // This device's player is whoever holds its first controller (or its keys, or the touch
    // controls); its buttons go kNetDelay frames ahead, read once per frame.
    uint32_t f = app.frame;
    // For checking it without players (a developer's aid): TG_NET_INPUT, a recording this
    // device's buttons come from (its own player's).
    static TgInputScript script;
    static int scripted = -1;
    if(scripted < 0) {
      char error[256];
      const char* path = SDL_getenv("TG_NET_INPUT");
      scripted = path != NULL && tg_input_script_load(path, &script, error, sizeof(error));
      if(scripted) tg_port_quick_title = false;  // as the recording was made
    }
    for(uint32_t k = f; k <= f + kNetDelay; k++) {
      if(net_have_local(k)) continue;
      if(scripted) tg_input_script_advance(&script, k);
      net_set_local(k, scripted ? script.state[net_local_player()] : k < kNetDelay ? 0 : input[1]);
    }
    if(!net_ready(f)) return false;
    uint32_t mine = net_local(f), theirs = net_remote(f);
    bool host = net_local_player() == 1;
    input[1] = host ? mine : theirs;
    input[2] = host ? theirs : mine;
    reset = false;  // both copies would have to reset on the same frame
  }
  if(app.replaying) {
    tg_input_script_advance(&app.replay, app.frame);
    input[1] = app.replay.state[1];
    input[2] = app.replay.state[2];
    reset = app.replay.resetPending;
    app.replay.resetPending = false;
    if(app.replay.smooth != app.smooth) { app.smooth = app.replay.smooth; updateTitle(); }
    if(app.replay.fullview != app.fullView) { app.fullView = app.replay.fullview; updateTitle(); }
    if(app.replay.tallRoad != app.tallRoad) { app.tallRoad = app.replay.tallRoad; updateTitle(); }
    if((app.replay.wide > 0) != app.wide) { app.wide = app.replay.wide > 0; updateTitle(); }
    if(app.replay.sideBySide != app.sideBySide) { app.sideBySide = app.replay.sideBySide; updateTitle(); }
    if(app.replay.ghost != app.ghost) { app.ghost = app.replay.ghost; updateTitle(); }
  }
  // Smooth motion runs the race logic every frame; the original updates it every third
  // frame (its pace is scaled by the frames elapsed, so the race takes the same time).
  tg_port_race_frames = app.smooth && app.smoothOk ? 1 : 3;
  int margin = app.replaying ? app.replay.wide : wantedMargin();
  tg_port_net = app.net;
  if(app.gameId == TG_GAME_TOPGEAR) {
    if(app.fullView != tg_port_full_view) tg_game_set_full_view(app.game, app.fullView);
    tg_game_set_tall_road(app.game, app.tallRoad);
    tg_game_set_hud_layout(app.game, app.mapTop, app.speedBottom);
    if(margin != tg_port_wide_margin) tg_game_set_wide(app.game, margin);
    if(app.sideBySide != tg_port_side_by_side) tg_game_set_side_by_side(app.game, app.sideBySide);
    if(app.ghost != tg_port_ghost) tg_game_set_ghost(app.game, app.ghost);
    if(app.highFps != tg_port_interp) tg_game_set_interp(app.game, app.highFps);
    // Not in network races: the text is in the game's memory, and each device has its own times.
    tg_game_set_best_times(app.game, app.bestTimes && app.wideOk && !app.net && !app.replaying, app.net ? net_local_player() : 0);
  } else if(app.wideOk) {
    if(margin != tg_port_wide_margin) tg_game_set_wide(app.game, margin);
    if(app.md && app.fullView != tg_port_full_view) tg_game_set_full_view(app.game, app.fullView);
    if(app.md) tg_game_set_md_smooth(app.game, app.smooth && app.smoothOk);
    // A race for two goes at the console's pace with in-between pictures only at the high frame
    // rate (it changes the race: the option is shared in a network race, and locked there).
    // A replay has it as recorded (its own high frame rate stays this device's: only the race).
    bool highFps = app.replaying ? app.replay.highFps : app.highFps && app.highFpsOk;
    if(app.md) tg_game_set_md_two_paced(app.game, app.smooth && app.smoothOk && highFps);
    if(app.ghost != tg_port_ghost) tg_game_set_ghost(app.game, app.ghost);
  }
  if(!app.md && app.wideOk) tg_game_set_camera_smoothing(app.game, app.camSmooth);
  if((app.gameId == TG_GAME_TOPGEAR2 || app.gameId == TG_GAME_TOPGEAR3000) && !app.md && app.wideOk) {
    if((app.highFps && app.highFpsOk) != tg_port_interp) tg_game_set_interp(app.game, app.highFps && app.highFpsOk);
  }
  if(app.gameId == TG_GAME_TOPGEAR2 && app.wideOk) {
    if(app.sideBySide != tg_port_side_by_side) tg_game_set_side_by_side(app.game, app.sideBySide);
  }
  // One view: only in network races; for checking it in a replay: TG_NET_PLAYER=1 or 2.
  static int test = -1;
  if(test < 0) test = SDL_getenv("TG_NET_PLAYER") ? SDL_atoi(SDL_getenv("TG_NET_PLAYER")) : 0;
  int solo = !app.netSolo || !app.wideOk ? 0 : app.net ? net_local_player() : app.replaying ? test : 0;
  if(solo != tg_port_solo_view || (solo && app.netInset) != tg_port_solo_inset) tg_game_set_solo_view(app.game, solo, app.netInset);
  // Progress kept on this device would make the two copies of a network race differ.
  tg2_autosave = app.autoSave && !app.replaying && !app.net && app.gameId == TG_GAME_TOPGEAR2 && !app.original;
  tg_port_rival_star = app.rivalHighlight && !app.net && app.gameId == TG_GAME_TOPGEAR && !app.original;
  tg_port_pit_map = app.gameId == TG_GAME_TOPGEAR && !app.original;
  cheevos_portuguese = app.langPt;
  tg_game_set_md_portuguese(app.game, app.langPt);
  tg_port_lang = app.langPt && (app.gameId == TG_GAME_TOPGEAR || app.gameId == TG_GAME_TOPGEAR2 || app.gameId == TG_GAME_TOPGEAR3000) && !app.original ? 1 : 0;
  if(app.record) {
    if(reset) fprintf(app.record, "%u reset\n", app.frame);
    if(app.smooth != app.recordedSmooth) {
      fprintf(app.record, "%u smooth %s\n", app.frame, app.smooth ? "on" : "off");
      app.recordedSmooth = app.smooth;
    }
    if((int) (app.highFps && app.highFpsOk) != app.recordedHighFps) {
      fprintf(app.record, "%u highfps %s\n", app.frame, app.highFps && app.highFpsOk ? "on" : "off");
      app.recordedHighFps = app.highFps && app.highFpsOk;
    }
    if(app.fullView != app.recordedFullView) {
      fprintf(app.record, "%u fullview %s\n", app.frame, app.fullView ? "on" : "off");
      app.recordedFullView = app.fullView;
    }
    if(app.tallRoad != app.recordedTallRoad) {
      fprintf(app.record, "%u tallroad %s\n", app.frame, app.tallRoad ? "on" : "off");
      app.recordedTallRoad = app.tallRoad;
    }
    if(margin != app.recordedWide) {
      fprintf(app.record, "%u wide %d\n", app.frame, margin);
      app.recordedWide = margin;
    }
    if(app.sideBySide != app.recordedSideBySide) {
      fprintf(app.record, "%u sidebyside %s\n", app.frame, app.sideBySide ? "on" : "off");
      app.recordedSideBySide = app.sideBySide;
    }
    if(app.ghost != app.recordedGhost) {
      fprintf(app.record, "%u ghost %s\n", app.frame, app.ghost ? "on" : "off");
      app.recordedGhost = app.ghost;
    }
    for(int p = 1; p <= 2; p++) {
      if(input[p] != app.recorded[p] || (app.frame == 0 && p == 1)) {
        char names[96];
        tg_format_buttons(input[p], names, sizeof(names));
        fprintf(app.record, "%u %d %s\n", app.frame, p, names);
        app.recorded[p] = input[p];
      }
    }
    if(app.net && app.frame % 120 == 0) {
      fflush(app.record);
      if(ftell(app.record) > kNetRecordMost) {
        fprintf(app.record, "# stopped at frame %u: the size limit\n", app.frame);
        fclose(app.record);
        app.record = NULL;
      }
    }
  }
  if(reset) tg_game_reset(app.game, false);
  if(resumeState) {
    if(loadCheckpointState(resumeSlot)) app.slot = resumeSlot;
    else slotNotice(1);
  }
  if(app.replaying && app.replay.unlockPending) {
    uint16_t u = app.replay.unlock;
    uint8_t open[3] = {u & 15, (u >> 4) & 15, (u >> 8) & 15};
    tg_game_unlock(app.game, open);
    app.replay.unlockPending = false;
  }
  if(app.autoSave && !app.replaying && !app.net && app.gameId == TG_GAME_TOPGEAR) {
    // Countries reached in earlier sessions are opened again (after power-on clears them).
    uint8_t open[3];
    tg_game_progress(app.game, open);
    if(open[0] < app.saved[0] || open[1] < app.saved[1] || open[2] < app.saved[2]) {
      tg_game_unlock(app.game, app.saved);
      uint8_t now[3];
      tg_game_progress(app.game, now);
      if(app.record && memcmp(now, open, 3) != 0) fprintf(app.record, "%u unlock %d %d %d\n", app.frame, app.saved[0], app.saved[1], app.saved[2]);
    }
  }
  crashReportFrame(input, margin, reset || resumeState);
  tg_game_set_input(app.game, 1, input[1]);
  tg_game_set_input(app.game, 2, input[2]);
  tg_game_run_frame(app.game);
  app.frame++;
  if(app.crashReportRequested) {
    app.crashReportRequested = false;
    crashReportSave();
  }
  if(reset) cheevos_reset();
  cheevos_frame();
  if(app.net && app.frame % kNetHashEvery == 0) {
    // A checksum of the RAM, compared with the other copy's.
    net_hash(app.frame, tg_game_net_hash(app.game));
  }
  if(tg_port_checkpoint_new) {
    tg_port_checkpoint_new = false;
    if(checkpointsOn()) saveCheckpoint();
  }
  if(tg_port_checkpoint_over) {
    // The championship's end: its checkpoint (before the last race) isn't offered again.
    tg_port_checkpoint_over = false;
    if(checkpointsOn() && slotUsed(app.slot, NULL)) removeCheckpoint(app.slot);
    app.slot = 0;
  }
  if(tg_port_checkpoint_fresh) {
    // Back at the title: what is started from here is another championship.
    tg_port_checkpoint_fresh = tg_port_raced = false;
    if(app.slot) app.slotBefore = app.slot;
    app.slot = 0;
  }
  // A new best race is saved straight away (not while replaying someone's recording).
  if(app.ghostOk && tg_game_ghosts_changed(app.game) && !app.replaying && app.ghostPath[0]) tg_game_save_ghosts(app.game, app.ghostPath);
  if(app.gameId == TG_GAME_TOPGEAR && tg_game_best_times_changed(app.game) && app.wideOk && !app.replaying && app.bestTimesPath[0])
    tg_game_save_best_times(app.game, app.bestTimesPath);
  if(app.autoSave && !app.replaying && !app.net && app.gameId == TG_GAME_TOPGEAR) {
    uint8_t open[3];
    tg_game_progress(app.game, open);
    bool more = false;
    for(int i = 0; i < 3; i++) {
      if(open[i] > app.saved[i]) {
        app.saved[i] = open[i];
        more = true;
      }
    }
    if(more) saveProgress();
  }
  if(tg2_password_changed) {
    tg2_password_changed = false;
    savePassword2();
  }
  rumble();
  rearWarnings();
  // A race is on while its race code runs (each game's own count of it).
  uint32_t raceCount = app.md ? tg_game_md_race_updates(app.game) : app.gameId == TG_GAME_TOPGEAR2 ? tg2_drive_updates :
                       app.gameId == TG_GAME_TOPGEAR3000 ? tg3_drive_updates : tg_port_race_irqs;
  // Top Gear 2 and 3000 move the cars every two or three frames only, so it is over after a
  // few frames without: else the triggers would turn from accelerator to shoulder buttons and
  // back all the time, and a network race (whose buttons come some frames late) read the wrong ones.
  static int raceQuiet;
  raceQuiet = raceCount != raceIrqsSeen ? 0 : raceQuiet < 100 ? raceQuiet + 1 : raceQuiet;
  raceNow = raceQuiet < 8 && raceCount != 0;
  raceIrqsSeen = raceCount;

  uploadPicture();

  static int16_t buffer[2048 * 2];
  tg_game_get_samples(app.game, buffer, samples);
  int queuedNow = SDL_GetAudioStreamQueued(app.audio);
  // The game makes sound exactly as fast as it plays, so the queue never builds a cushion
  // and any hiccup empties it. The device takes its sound in blocks (2052 sample frames,
  // 43 ms, on a Retroid Pocket 6), and a block that finds the queue short is filled out
  // with silence: a gap. So keep a block's worth queued plus two frames for the game's own
  // unevenness (it runs frames in pairs at 120 Hz). Silence tops it up at the start and
  // after a stall long enough to empty it (a gap has been heard by then), and the playback
  // rate is nudged by at most 0.5% (inaudible) to hold the queue's average there despite
  // clock drift. The average, not the queue itself: that rises and falls by a block each
  // time the device takes one, and following it would wobble the pitch.
  const int frameBytes = 800 * 4;
  static int target;
  static float average;
  if(!target) {
    SDL_AudioSpec spec;
    int blockFrames = 0;
    if(!SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(app.audio), &spec, &blockFrames) || blockFrames <= 0) blockFrames = 1024;
    target = SDL_min(blockFrames, 4096) * 4 + 2 * frameBytes;
    average = (float) target;
  }
  if(queuedNow < frameBytes) {
    static int16_t silence[8192 * 2];
    int fill = SDL_min(target - frameBytes - queuedNow, (int) sizeof silence) & ~3;  // and this frame's own sound
    if(fill > 0) SDL_PutAudioStreamData(app.audio, silence, fill);
    queuedNow += SDL_max(fill, 0);
    average = (float) target;
  }
  average += ((float) queuedNow - average) * 0.02f;  // about a second
  float ratio = 1.0f + 0.005f * (average - (float) target) / (float) frameBytes;
  SDL_SetAudioStreamFrequencyRatio(app.audio, SDL_clamp(ratio, 0.995f, 1.005f));
  // Frames caught up after a stall can pile up a few frames more than that: the rate
  // brings it back. Only far beyond (latency you'd notice) is a frame left out.
  if(queuedNow < target + 8 * frameBytes) {
    SDL_PutAudioStreamData(app.audio, buffer, samples * 4);
  }
  return true;
}


// ---------------------------------------------------------------------------------------
// The pause menu (Tab, a gamepad's guide button, Select + Start, or the touch MENU button):
// the game's options, its controls and RetroAchievements, as Android's GameMenu.java shows
// them, drawn with src/ui.c. The game waits while it is open. (Android has GameMenu.java.)

static struct {
  bool open;
  bool quit;
  int tab;      // 0 options, 1 RetroAchievements
  int page;     // options tab: 0 the options, 1 player 1's keys, 2 controller buttons, 3 player 2's keys
  int binding;  // a controls page: the SNES button waiting for a key or controller button, or -1
#ifndef __ANDROID__
  UiList list;
  SDL_FRect tabRect[2];
  SDL_FRect panel;
  bool usingPad, keyboardUsed;
  int heldDir;
  Uint64 nextRepeat;
  bool touchDown, touchDragged;
  float touchY, touchScroll;
  int editing;  // the text field taking typing (a row id), or -1
  char loginUser[128], loginPass[128];
  bool logoutArmed;
  int loginSeen;  // the login state last acted on
#endif
} menu = {.binding = -1};

static void setFullscreen(bool on) {
  app.fullscreen = on;
  SDL_SetWindowFullscreen(app.window, on);
  saveSettings();
}

static void setWide(bool on) {
  app.wide = on;
  if(!app.fullscreen) {
    // A window gets the shape of the picture: 16:9 for widescreen, else 4:3.
    int w, h;
    SDL_GetWindowSize(app.window, &w, &h);
    SDL_SetWindowSize(app.window, on ? h * 16 / 9 : h * 4 / 3, h);
  }
  updateTitle();
}

static void setHighFps(bool on) {
  // In-between frames need the race to move every frame: smooth motion comes on too.
  app.highFps = on;
  if(on && !app.replaying) app.smooth = true;
  updateTitle();
}

static void setSmooth(bool on) {
  app.smooth = on;
  if(!on) app.highFps = false;
  updateTitle();
}

// The names of a SNES button's keyboard (player's) or gamepad bindings.
static void bindingNames(int button, bool pad, int player, char* out, size_t size) {
  out[0] = 0;
  for(int i = 0; i < bindingCount; i++) {
    if(bindings[i].pad != pad || bindings[i].button != (uint16_t) (1 << button)) continue;
    if(!pad && bindings[i].player != player) continue;
    const char* name = pad ? SDL_GetGamepadStringForButton((SDL_GamepadButton) bindings[i].code) : SDL_GetKeyName((SDL_Keycode) bindings[i].code);
    if(out[0]) SDL_strlcat(out, ", ", size);
    SDL_strlcat(out, name ? name : "?", size);
  }
  if(!out[0]) SDL_strlcpy(out, "-", size);
}

static void saveControls(void) {
  char path[2400];
  controlsPath(path, sizeof(path));
  FILE* f = fopen(path, "w");
  if(f == NULL) return;
  // The comment lines of the defaults, then the bindings.
  for(const char* t = kDefaultControls; *t == '#'; ) {
    const char* end = strchr(t, '\n');
    fwrite(t, 1, (size_t) (end - t + 1), f);
    t = end + 1;
  }
  for(int i = 0; i < bindingCount; i++) {
    int b = 0;
    while(b < 12 && bindings[i].button != (uint16_t) (1 << b)) b++;
    if(bindings[i].pad) fprintf(f, "%s pad %s\n", kButtonNames[b], SDL_GetGamepadStringForButton((SDL_GamepadButton) bindings[i].code));
    else fprintf(f, "%s%s key %s\n", bindings[i].player == 2 ? "P2 " : "", kButtonNames[b], SDL_GetKeyName((SDL_Keycode) bindings[i].code));
  }
  fclose(f);
}

// Replaces a SNES button's keyboard (player's) or gamepad bindings with code.
static void rebind(int button, bool pad, int player, int code) {
  int n = 0;
  for(int i = 0; i < bindingCount; i++) {
    bool same = bindings[i].pad == pad && (pad || bindings[i].player == player);
    if(same && bindings[i].button == (uint16_t) (1 << button)) continue;
    if(bindings[i].pad == pad && bindings[i].code == code) continue;  // the key or button moves here
    bindings[n++] = bindings[i];
  }
  bindingCount = n;
  if(bindingCount < (int) SDL_arraysize(bindings)) bindings[bindingCount++] = (Binding) {pad, code, (uint16_t) (1 << button), player};
  saveControls();
}

// The options that can't change now (a replay sets the race's own; in a network race both
// devices must keep theirs alike), and the ones this game doesn't have: space-separated names.
static void menuRules(char* locked, size_t lockedSize, char* hidden, size_t hiddenSize) {
  locked[0] = hidden[0] = 0;
  if(app.replaying) SDL_strlcat(locked, "wide full_view side_by_side smooth high_fps ghost best_times ", lockedSize);
  if(app.net) {
    for(size_t i = 0; i < SDL_arraysize(kNetShared); i++) {
      if(!netShared(kNetShared[i])) continue;
      SDL_strlcat(locked, kNetShared[i], lockedSize);
      SDL_strlcat(locked, " ", lockedSize);
    }
    SDL_strlcat(locked, app.md ? "ghost " : "wide ghost best_times ", lockedSize);
    SDL_strlcat(hidden, "reset ", hiddenSize);
  }
  if(!app.highFpsOk || !app.smoothOk) SDL_strlcat(hidden, "high_fps ", hiddenSize);
  if(!app.smoothOk) SDL_strlcat(hidden, "smooth ", hiddenSize);
  if(!app.keepMusicOk) SDL_strlcat(hidden, "keep_music ", hiddenSize);
  // Top Gear 2 lists the Mega Drive music even without its ROM (locked: the menu then says
  // how to get it).
  if(app.gameId != TG_GAME_TOPGEAR2 || app.original) SDL_strlcat(hidden, "md_music ", hiddenSize);
  if(!app.md) SDL_strlcat(hidden, "md_mix ", hiddenSize);
  else if(!mdMusicOk()) SDL_strlcat(locked, "md_music ", lockedSize);
  if(!app.extrasOk) SDL_strlcat(hidden, "side_by_side ", hiddenSize);
  if(!app.net || !app.wideOk) SDL_strlcat(hidden, "net_own_view ", hiddenSize);
  if(!app.autoSaveOk) SDL_strlcat(hidden, "auto_save ", hiddenSize);
  if(!app.wideOk || !wideDisplay()) SDL_strlcat(hidden, "wide side_by_side ", hiddenSize);
  if(app.md || !app.wideOk) SDL_strlcat(hidden, "camera_smoothing ", hiddenSize);
  if(!app.ghostOk) SDL_strlcat(hidden, "ghost ", hiddenSize);
  if(app.gameId != TG_GAME_TOPGEAR) SDL_strlcat(hidden, "lap_counter rival_highlight best_times ", hiddenSize);
  // The Mega Drive game's full view is its races at full height, without the black bands.
  if(app.plain) SDL_strlcat(hidden, app.md ? "map_top speed_bottom " : "full_view map_top speed_bottom ", hiddenSize);
  if(!canContinue() || app.net) SDL_strlcat(hidden, "continue ", hiddenSize);
}

static bool listed(const char* list, const char* name) {
  size_t n = strlen(name);
  for(const char* p = list; (p = strstr(p, name)) != NULL; p += n)
    if((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0 || p[n] == '|')) return true;
  return false;
}

#ifndef __ANDROID__
// ---- The menu's rows ----

enum {
  M_RESUME = 1, M_CONTINUE, M_RESET, M_QUIT,
  M_VIEW, M_MAP, M_SPEED, M_CAMERA, M_SIDE, M_NETVIEW, M_LAPS, M_RIVAL, M_REAR, M_GHOST, M_BEST,
  M_MODERN, M_DEADZONE, M_RUMBLE, M_SWAP, M_KEYS1, M_KEYS2, M_PADS,
  M_LANGUAGE, M_AUTOSAVE, M_MUSIC, M_MDMUSIC, M_MDMIX,
  M_FULLSCREEN, M_WIDE, M_BLUR, M_ASPECT, M_FILTER, M_INTEGER, M_TV,
  M_SMOOTH, M_HIGHFPS, M_VSYNC,
  M_BIND = 100,  // + the SNES button
  M_BACK = 200,
  M_LOGIN_USER, M_LOGIN_PASS, M_LOGIN_GO, M_SIGNUP, M_LOGOUT, M_RETRY,
  M_ACH = 1000,
};

static const int kStickDeadZones[] = {1, 2, 4, 6, 8, 10, 12, 15, 20, 25};

static const char* menuOnOff(bool b) { return S(b ? S_on : S_off); }

static char menuLocked[512], menuHidden[384];

// An option row: key is its settings name (for the locked and hidden lists).
static void menuOption(int id, const char* key, int label, int desc, const char* value) {
  if(key && listed(menuHidden, key)) return;
  UiRow* r = ui_list_add(&menu.list, UI_ROW_OPTION, id, S(label), desc >= 0 ? S(desc) : NULL);
  SDL_strlcpy(r->value, value, sizeof(r->value));
  if(key && listed(menuLocked, key)) {
    r->dim = true;
    r->desc = S(app.net ? S_menu_locked_net : S_menu_locked_replay);
  }
}

static void menuToggle(int id, const char* key, int label, int desc, bool value) { menuOption(id, key, label, desc, menuOnOff(value)); }

static void menuSection(int title) { ui_list_add(&menu.list, UI_ROW_SECTION, 0, S(title), NULL); }

static UiRow* menuNote(const char* text, float size, UiColor c) {
  UiRow* r = ui_list_add(&menu.list, UI_ROW_NOTE, 0, text, NULL);
  r->noteSize = size;
  r->noteColor = c;
  return r;
}

static UiRow* menuAction(int id, const char* label, const char* desc) { return ui_list_add(&menu.list, UI_ROW_ACTION, id, label, desc); }

static void menuBuildOptions(void) {
  menuAction(M_RESUME, S(S_menu_resume), NULL);
  if(!listed(menuHidden, "continue")) menuAction(M_CONTINUE, S(S_menu_continue), NULL);
  if(!listed(menuHidden, "reset")) menuAction(M_RESET, S(S_menu_reset), NULL);
  menuAction(M_QUIT, S(S_menu_quit), NULL);
  menuSection(S_section_screen);
  {
    const int names[3] = {S_off, S_view_on, S_view_tall};
    menuOption(M_VIEW, "full_view", S_setting_view, S_setting_view_desc, S(names[!app.fullView ? 0 : app.tallRoad ? 2 : 1]));
  }
  menuOption(M_MAP, "map_top", S_setting_map, S_setting_map_desc, S(app.mapTop ? S_pos_top : S_pos_bottom));
  menuOption(M_SPEED, "speed_bottom", S_setting_speed, S_setting_speed_desc, S(app.speedBottom ? S_pos_bottom : S_pos_top));
  menuToggle(M_CAMERA, "camera_smoothing", S_setting_camera, S_setting_camera_desc, app.camSmooth);
  menuToggle(M_SIDE, "side_by_side", S_setting_side, S_setting_side_desc, app.sideBySide);
  {
    const int names[3] = {S_netview_both, S_netview_own, S_netview_inset};
    menuOption(M_NETVIEW, "net_own_view", S_setting_netview, S_setting_netview_desc, S(names[!app.netSolo ? 0 : app.netInset ? 2 : 1]));
  }
  menuSection(S_section_assists);
  menuToggle(M_LAPS, "lap_counter", S_setting_laps, S_setting_laps_desc, app.lapCounter);
  menuToggle(M_RIVAL, "rival_highlight", S_setting_rival, S_setting_rival_desc, app.rivalHighlight);
  menuToggle(M_REAR, "rear_warning", S_setting_rear, S_setting_rear_desc, app.rearWarning);
  menuToggle(M_GHOST, "ghost", S_setting_ghost, S_setting_ghost_desc, app.ghost);
  menuToggle(M_BEST, "best_times", S_setting_best, S_setting_best_desc, app.bestTimes);
  menuSection(S_menu_section_controls);
  menuToggle(M_MODERN, "modern_controls", S_setting_modern, S_setting_modern_desc, app.modernControls);
  char dz[16];
  SDL_snprintf(dz, sizeof(dz), "%d%%", app.stickDead);
  menuOption(M_DEADZONE, NULL, S_setting_deadzone, S_setting_deadzone_desc, dz);
  {
    const int names[3] = {S_off, S_rumble_light, S_rumble_strong};
    menuOption(M_RUMBLE, "rumble", S_setting_rumble, S_setting_rumble_desc, S(names[!app.rumble ? 0 : app.rumbleStrong ? 2 : 1]));
  }
  static char swapDesc[200];
  SDL_snprintf(swapDesc, sizeof(swapDesc), S(S_menu_swap_desc), app.pads[0] ? SDL_GetGamepadName(app.pads[0]) : S(S_menu_no_pad));
  if(app.pads[0] && app.pads[1]) menuAction(M_SWAP, S(S_menu_swap), swapDesc);
#ifndef SDL_PLATFORM_IOS
  menuAction(M_KEYS1, S(S_menu_keys1), S(S_menu_keys_desc));
  menuAction(M_KEYS2, S(S_menu_keys2), S(S_menu_keys_desc));
#endif
  menuAction(M_PADS, S(S_menu_pad_buttons), S(S_menu_pad_desc));
  menuSection(S_section_game);
  menuOption(M_LANGUAGE, "language", S_setting_language, S_setting_language_desc, S(app.langPt ? S_language_pt : S_language_en));
  menuToggle(M_AUTOSAVE, "auto_save", S_setting_autosave, S_setting_autosave_desc, app.autoSave);
  menuToggle(M_MUSIC, "keep_music", S_setting_music, S_setting_music_desc, app.keepMusic);
  menuToggle(M_MDMUSIC, "md_music", S_setting_md_music, S_setting_md_music_desc, app.mdMusic && mdMusicOk());
  if(app.mdRom == NULL && menu.list.count > 0 && menu.list.rows[menu.list.count - 1].id == M_MDMUSIC)
    menu.list.rows[menu.list.count - 1].desc = S(S_setting_md_music_need_rom);  // how to get it
  menuToggle(M_MDMIX, "md_mix", S_setting_md_mix, S_setting_md_mix_desc, app.mdMix);
  menuSection(S_section_video);
#ifndef SDL_PLATFORM_IOS
  menuToggle(M_FULLSCREEN, "fullscreen", S_setting_fullscreen, S_setting_fullscreen_desc, app.fullscreen);
#endif
  menuToggle(M_WIDE, "wide", S_setting_wide, S_setting_wide_desc, app.wide);
  menuToggle(M_BLUR, "blur_fill", S_setting_blur, S_setting_blur_desc, app.blurFill);
  menuOption(M_ASPECT, "aspect", S_setting_aspect, S_setting_aspect_desc, S(app.aspect == 1 ? S_aspect_87 : S_aspect_43));
  {
    const int names[3] = {S_filter_sharp, S_filter_smooth, S_filter_scanlines};
    menuOption(M_FILTER, "filter", S_setting_filter, S_setting_filter_desc, S(names[SDL_clamp((int) app.filter, 0, 2)]));
  }
  menuToggle(M_INTEGER, "integer_scale", S_setting_integer, S_setting_integer_desc, app.integerScale);
  menuToggle(M_TV, "tv_colour", S_setting_tv, S_setting_tv_desc, app.tvColour);
  menuSection(S_section_performance);
  menuToggle(M_SMOOTH, "smooth", S_setting_smooth, S_setting_smooth_desc, app.smooth);
  menuToggle(M_HIGHFPS, "high_fps", S_setting_highfps, S_setting_highfps_desc, app.highFps);
  if(app.smoothOk && !app.highFpsOk) {
    UiRow* r = ui_list_add(&menu.list, UI_ROW_OPTION, M_HIGHFPS, S(S_setting_highfps), S(S_menu_high_fps_off));
    SDL_strlcpy(r->value, S(S_off), sizeof(r->value));
    r->dim = true;
  }
  menuToggle(M_VSYNC, "vsync", S_setting_vsync, S_setting_vsync_desc, app.vsync);
}

// The SNES buttons, as the controls pages list them: their index in kButtonNames.
static const int kBindOrder[12] = {8, 0, 9, 1, 10, 11, 3, 2, 4, 5, 6, 7};

static const char* snesButtonName(int b) {
  switch(b) {
    case 8: return S(S_snes_a);
    case 0: return S(S_snes_b);
    case 9: return S(S_snes_x);
    case 1: return S(S_snes_y);
    case 10: return S(S_snes_l);
    case 11: return S(S_snes_r);
    case 3: return S(S_snes_start);
    case 2: return S(S_snes_select);
    case 4: return ui_portuguese ? "Cima" : "Up";
    case 5: return ui_portuguese ? "Baixo" : "Down";
    case 6: return ui_portuguese ? "Esquerda" : "Left";
    default: return ui_portuguese ? "Direita" : "Right";
  }
}

static void menuBuildBindings(void) {
  bool pad = menu.page == 2;
  menuNote(S(pad ? S_menu_pad_desc : S_menu_keys_desc), 14, UI_INK_DIM);
  for(int k = 0; k < 12; k++) {
    int b = kBindOrder[k];
    UiRow* r = ui_list_add(&menu.list, UI_ROW_ITEM, M_BIND + b, snesButtonName(b), NULL);
    if(menu.binding == b) SDL_strlcpy(r->value, S(pad ? S_controls_press : S_menu_press_key), sizeof(r->value));
    else bindingNames(b, pad, menu.page == 3 ? 2 : 1, r->value, sizeof(r->value));
  }
  menuAction(M_BACK, S(S_menu_back_row), NULL);
}

// Each achievement badge, fetched once.
typedef struct { char url[256]; SDL_Texture* tex; bool asked; } MenuBadge;
static MenuBadge menuBadges[96];

static void SDLCALL menuBadgeArrived(void* user, const void* data, size_t size) {
  MenuBadge* b = user;
  if(size) b->tex = ui_png(data, size, false);
}

static SDL_Texture* menuBadge(const char* url) {
  if(!url[0]) return NULL;
  MenuBadge* free = NULL;
  for(size_t i = 0; i < SDL_arraysize(menuBadges); i++) {
    if(menuBadges[i].asked && strcmp(menuBadges[i].url, url) == 0) return menuBadges[i].tex;
    if(!menuBadges[i].asked && free == NULL) free = &menuBadges[i];
  }
  if(free) {
    SDL_strlcpy(free->url, url, sizeof(free->url));
    free->asked = true;
    cheevos_get(url, menuBadgeArrived, free);
  }
  return NULL;
}

static bool cheevosLoggedIn(void) { return cheevos_login_state(NULL, 0) == CHEEVOS_LOGIN_DONE; }

static void menuBuildCheevos(void) {
  if(!cheevos_online()) {
    menuNote(S(S_cheevos_about), 15, UI_INK_DIM);
    menuNote(S(S_cheevos_offline), 15, UI_WARN);
    return;
  }
  if(app.replaying) {
    menuNote(S(S_menu_locked_replay), 15, UI_INK_DIM);
    return;
  }
  if(!cheevosLoggedIn()) {
    menuNote(S(S_cheevos_desc), 15, UI_INK_DIM);
    menuNote(S(S_cheevos_note), 13, UI_INK_DIM);
    UiRow* u = ui_list_add(&menu.list, UI_ROW_FIELD, M_LOGIN_USER, S(S_cheevos_user), NULL);
    SDL_strlcpy(u->value, menu.loginUser, sizeof(u->value));
    u->editing = menu.editing == M_LOGIN_USER;
    UiRow* p = ui_list_add(&menu.list, UI_ROW_FIELD, M_LOGIN_PASS, S(S_cheevos_password), NULL);
    SDL_strlcpy(p->value, menu.loginPass, sizeof(p->value));
    p->secret = true;
    p->editing = menu.editing == M_LOGIN_PASS;
    bool waiting = cheevos_login_state(NULL, 0) == CHEEVOS_LOGIN_WAITING;
    menuAction(M_LOGIN_GO, S(waiting ? S_cheevos_logging_in : S_cheevos_login_button), NULL);
    menuAction(M_SIGNUP, S(S_cheevos_sign_up), S(S_cheevos_sign_up_desc));
    return;
  }
  static char head[300], progress[200], outDesc[200];
  const char* user = cheevos_user_name() ? cheevos_user_name() : "";
  int score = cheevos_score();
  if(score >= 0) SDL_snprintf(head, sizeof(head), S(S_cheevos_user_line), user, score);
  else SDL_strlcpy(head, user, sizeof(head));
  menuNote(head, 16, UI_INK);
  char err[200] = "";
  int state = cheevos_game_state(err, sizeof(err));
  if(state == CHEEVOS_GAME_LOADING || state == CHEEVOS_GAME_NONE) {
    menuNote(S(S_cheevos_loading), 15, UI_INK);
  } else if(state == CHEEVOS_GAME_ERROR) {
    menuNote(err[0] ? err : S(S_cheevos_no_answer), 15, UI_INK);
    menuAction(M_RETRY, S(S_cheevos_retry), NULL);
  } else if(state == CHEEVOS_GAME_NO_SET) {
    menuNote(S(S_cheevos_no_set), 15, UI_INK);
  } else {
    static CheevosAch list[96];
    int n = cheevos_list(list, (int) SDL_arraysize(list));
    int unlocked = 0, points = 0, pointsUnlocked = 0;
    for(int i = 0; i < n; i++) {
      points += (int) list[i].points;
      if(list[i].unlocked) { unlocked++; pointsUnlocked += (int) list[i].points; }
    }
    SDL_snprintf(progress, sizeof(progress), S(S_cheevos_progress), unlocked, n, pointsUnlocked, points);
    menuNote(progress, 14, UI_ACCENT);
    for(int i = 0; i < n; i++) {
      UiRow* r = ui_list_add(&menu.list, UI_ROW_ITEM, M_ACH + i, list[i].title, list[i].description);
      r->keepDesc = true;
      SDL_snprintf(r->value, sizeof(r->value), "%s%u", list[i].unlocked ? "✓  " : "", list[i].points);
      r->alpha = list[i].unlocked ? 1 : 0.75f;
      r->icon = menuBadge(list[i].badge);
    }
  }
  SDL_snprintf(outDesc, sizeof(outDesc), S(S_cheevos_logout_desc), user);
  menuAction(M_LOGOUT, S(menu.logoutArmed ? S_cheevos_logout_confirm : S_cheevos_logout), outDesc);
}

static void menuBuild(void) {
  ui_list_begin(&menu.list);
  menu.list.margin = 16;
  menu.list.gap = 6;
  menu.list.padY = 10;
  menu.list.descOnSelected = true;
  menuRules(menuLocked, sizeof(menuLocked), menuHidden, sizeof(menuHidden));
  if(menu.tab == 1) menuBuildCheevos();
  else if(menu.page != 0) menuBuildBindings();
  else menuBuildOptions();
  ui_list_fix_selection(&menu.list);
}

static void menuStopEditing(void) {
  if(menu.editing < 0) return;
  menu.editing = -1;
  SDL_StopTextInput(app.window);
}

static void menuShow(int tab, int page, int select) {
  menuStopEditing();
  menu.tab = tab;
  menu.page = page;
  menu.binding = -1;
  menu.logoutArmed = false;
  menu.list.sel = 0;
  menu.list.scroll = 0;
  menu.list.freeScroll = false;
  menuBuild();
  if(select) ui_list_select_id(&menu.list, select);
}

static void cheevosPath(char* out, size_t size) {
  char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
  SDL_snprintf(out, size, "%scheevos.txt", pref ? pref : "");
  SDL_free(pref);
}

static const char* cheevosOs(void) {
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

static void menuLogin(void) {
  if(!menu.loginUser[0] || !menu.loginPass[0]) return;
  menuStopEditing();
  cheevos_login(menu.loginUser, menu.loginPass, cheevosOs());
  SDL_memset(menu.loginPass, 0, sizeof(menu.loginPass));  // the password isn't kept
}

// The answer to a login from this menu: the token is saved and the game's set loads.
static void menuPollLogin(void) {
  int state = cheevos_login_state(NULL, 0);
  if(state == menu.loginSeen) return;
  int was = menu.loginSeen;
  menu.loginSeen = state;
  if(was != CHEEVOS_LOGIN_WAITING) return;  // only answers to a login asked for here
  if(state == CHEEVOS_LOGIN_DONE && cheevos_token()) {
    char path[2400];
    cheevosPath(path, sizeof(path));
    cheevos_write_login(path, cheevos_user_name(), cheevos_token());
    if(cheevosRom) cheevosLoad();
    menu.list.sel = 0;
    menu.list.scroll = 0;
  }
}

static void menuLogout(void) {
  cheevos_stop();
  char path[2400];
  cheevosPath(path, sizeof(path));
  SDL_RemovePath(path);
  menu.loginSeen = CHEEVOS_LOGIN_NONE;
}

static int wrap3(int v) { return ((v % 3) + 3) % 3; }

// A row chosen (A, Enter, a click: chosen) or stepped (◀ ▶): dir -1 or +1.
static void menuRow(int id, int dir, bool chosen) {
  int s = dir < 0 ? -1 : 1;
  const UiRow* row = menu.list.sel >= 0 ? &menu.list.rows[menu.list.sel] : NULL;
  if(row && row->id == id && row->dim) return;  // locked
  switch(id) {
    case M_RESUME: if(chosen) menu.open = false; return;
    case M_CONTINUE: if(chosen && !app.net) { app.resetRequested = app.continueRequested = true; menu.open = false; } return;
    case M_RESET: if(chosen && !app.net) { app.resetRequested = true; menu.open = false; } return;
    case M_QUIT: if(chosen) menu.quit = true; return;
    case M_VIEW: {
      if(app.md) {  // on or off: there's no tall road
        app.fullView = !app.fullView;
        app.tallRoad = false;
        break;
      }
      int v = wrap3((!app.fullView ? 0 : app.tallRoad ? 2 : 1) + s);
      app.fullView = v > 0;
      app.tallRoad = v == 2;
      break;
    }
    case M_MAP: app.mapTop = !app.mapTop; break;
    case M_SPEED: app.speedBottom = !app.speedBottom; break;
    case M_SIDE: app.sideBySide = !app.sideBySide; break;
    case M_NETVIEW: {
      int v = wrap3((!app.netSolo ? 0 : app.netInset ? 2 : 1) + s);
      app.netSolo = v > 0;
      app.netInset = v == 2;
      break;
    }
    case M_LAPS: app.lapCounter = !app.lapCounter; break;
    case M_RIVAL: app.rivalHighlight = !app.rivalHighlight; break;
    case M_REAR: app.rearWarning = !app.rearWarning; break;
    case M_GHOST: app.ghost = !app.ghost; break;
    case M_CAMERA: app.camSmooth = !app.camSmooth; break;
    case M_BEST: app.bestTimes = !app.bestTimes; break;
    case M_MODERN: app.modernControls = !app.modernControls; break;
    case M_DEADZONE: {
      int i = 0, n = (int) SDL_arraysize(kStickDeadZones);
      while(i < n - 1 && kStickDeadZones[i] < app.stickDead) i++;
      app.stickDead = kStickDeadZones[SDL_clamp(i + s, 0, n - 1)];
      break;
    }
    case M_RUMBLE: {
      int v = wrap3((!app.rumble ? 0 : app.rumbleStrong ? 2 : 1) + s);
      app.rumble = v > 0;
      app.rumbleStrong = v == 2;
      break;
    }
    case M_SWAP: {
      if(!chosen) return;
      SDL_Gamepad* t = app.pads[0];
      app.pads[0] = app.pads[1];
      app.pads[1] = t;
      return;
    }
    case M_KEYS1: if(chosen) menuShow(0, 1, 0); return;
    case M_KEYS2: if(chosen) menuShow(0, 3, 0); return;
    case M_PADS: if(chosen) menuShow(0, 2, 0); return;
    case M_BACK: if(chosen) menuShow(0, 0, menu.page == 1 ? M_KEYS1 : menu.page == 3 ? M_KEYS2 : M_PADS); return;
    case M_LANGUAGE: app.langPt = !app.langPt; ui_portuguese = app.langPt; break;
    case M_AUTOSAVE: app.autoSave = !app.autoSave; break;
    case M_MUSIC: app.keepMusic = !app.keepMusic; applyMusic(); break;
    case M_MDMUSIC: if(!mdMusicOk()) return; app.mdMusic = !app.mdMusic; applyMusic(); break;
    case M_MDMIX: app.mdMix = !app.mdMix; applyMusic(); break;
    case M_FULLSCREEN: setFullscreen(!app.fullscreen); return;
    case M_WIDE: setWide(!app.wide); return;
    case M_BLUR: app.blurFill = !app.blurFill; break;
    case M_ASPECT: app.aspect = (app.aspect + 1) % ASPECT_COUNT; break;
    case M_FILTER: app.filter = (FilterMode) ((app.filter + (s < 0 ? FILTER_COUNT - 1 : 1)) % FILTER_COUNT); break;
    case M_INTEGER: app.integerScale = !app.integerScale; break;
    case M_TV: app.tvColour = !app.tvColour; uploadPicture(); break;
    case M_SMOOTH: setSmooth(!app.smooth); return;
    case M_HIGHFPS: setHighFps(!app.highFps); return;
    case M_VSYNC: app.vsync = !app.vsync; break;
    case M_LOGIN_USER: case M_LOGIN_PASS:
      if(!chosen) return;
      if(menu.editing == id) menuStopEditing();
      else { menu.editing = id; SDL_StartTextInput(app.window); }
      return;
    case M_LOGIN_GO: if(chosen) menuLogin(); return;
    case M_SIGNUP: if(chosen) SDL_OpenURL("https://retroachievements.org/createaccount.php"); return;
    case M_RETRY: if(chosen && cheevosRom) cheevosLoad(); return;
    case M_LOGOUT:
      if(!chosen) return;
      if(!menu.logoutArmed) { menu.logoutArmed = true; return; }
      menu.logoutArmed = false;
      menuLogout();
      return;
    default:
      if(id >= M_BIND && id < M_BIND + 12 && chosen) menu.binding = id - M_BIND;
      return;
  }
  updateTitle();  // saves the settings
}

static void menuChoose(void) {
  if(menu.list.sel >= 0) menuRow(menu.list.rows[menu.list.sel].id, 1, true);
}

static void menuStep(int dir) {
  if(menu.list.sel < 0) return;
  const UiRow* r = &menu.list.rows[menu.list.sel];
  if(r->kind == UI_ROW_OPTION && r->value[0] && r->id < M_BIND) menuRow(r->id, dir, false);
}

static void menuTab(int d) {
  if(menu.binding >= 0) return;
  menuShow(menu.tab == 0 ? 1 : 0, 0, 0);
  (void) d;
}

static void menuBack(void) {
  if(menu.editing >= 0) menuStopEditing();
  else if(menu.binding >= 0) menu.binding = -1;
  else if(menu.tab == 0 && menu.page != 0) menuRow(M_BACK, 1, true);
  else menu.open = false;
}
#endif

static void openMenu(void) {
  menu.open = true;
  menu.page = 0;
  menu.binding = -1;
  app.keys[1] = app.keys[2] = 0;
#ifdef __ANDROID__
  // GameMenu.java shows it: the options, the ones that can't change now and the ones this
  // game doesn't have.
  char settings[1024], locked[768], hidden[384];
  settingsText(settings, sizeof(settings), false);
  menuRules(locked, sizeof(locked), hidden, sizeof(hidden));
  SDL_strlcat(locked, "|", sizeof(locked));  // then the hidden ones
  SDL_strlcat(locked, hidden, sizeof(locked));
  SDL_SetAtomicInt(&menuAction, MENU_NONE);
  androidCall("showMenu", settings, locked, (int) app.gameId, 0);
#else
  menu.editing = -1;
  menu.usingPad = app.pads[0] || app.pads[1];
  menu.heldDir = -1;  // a direction already held doesn't move the selection
  menu.loginSeen = cheevos_login_state(NULL, 0);
  ui_portuguese = app.langPt;
  menuShow(0, 0, M_RESUME);
#endif
}

static void closeMenu(void) {
  menu.open = false;
#ifndef __ANDROID__
  menuStopEditing();
#endif
}

#ifdef __ANDROID__
// What GameMenu.java changed and chose, applied between frames.
static void androidMenuPoll(void) {
  char changes[sizeof(menuChanges)];
  SDL_LockSpinlock(&menuChangesLock);
  SDL_strlcpy(changes, menuChanges, sizeof(changes));
  menuChanges[0] = 0;
  SDL_UnlockSpinlock(&menuChangesLock);
  if(changes[0]) {
    bool keepMusic = app.keepMusic, mdMusic = app.mdMusic, mdMix = app.mdMix, tv = app.tvColour;
    applySettingsText(changes);
    if(app.keepMusic != keepMusic || app.mdMusic != mdMusic || app.mdMix != mdMix) applyMusic();
    if(app.tvColour != tv) uploadPicture();
    updateTitle();
  }
  switch(SDL_SetAtomicInt(&menuAction, MENU_NONE)) {
    case MENU_RESUME: menu.open = false; break;
    case MENU_RESET: if(!app.net) app.resetRequested = true; menu.open = false; break;
    case MENU_CONTINUE: if(!app.net) app.resetRequested = app.continueRequested = true; menu.open = false; break;
    case MENU_QUIT: menu.quit = true; break;
    case MENU_CRASH_REPORT: app.crashReportRequested = true; menu.open = false; break;
    default: break;
  }
}

static bool menuOpen(void) { return menu.open; }
#else

static char* menuEditedText(size_t* size) {
  if(menu.editing == M_LOGIN_USER) { *size = sizeof(menu.loginUser); return menu.loginUser; }
  if(menu.editing == M_LOGIN_PASS) { *size = sizeof(menu.loginPass); return menu.loginPass; }
  return NULL;
}

// A key while the menu is open.
static void menuKey(SDL_Keycode key) {
  menu.usingPad = false;
  menu.keyboardUsed = true;
  if(menu.binding >= 0) {
    if(key == SDLK_ESCAPE) menu.binding = -1;
    else if(menu.page == 1 || menu.page == 3) {
      rebind(menu.binding, false, menu.page == 3 ? 2 : 1, (int) key);
      menu.binding = -1;
    }
    return;
  }
  size_t size;
  char* t = menuEditedText(&size);
  if(t) {
    if(key == SDLK_BACKSPACE) {
      size_t n = strlen(t);
      while(n > 0 && ((unsigned char) t[n - 1] & 0xC0) == 0x80) n--;
      if(n > 0) n--;
      t[n] = 0;
      return;
    }
    if(key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_TAB) {
      int was = menu.editing;
      menuStopEditing();
      if(was == M_LOGIN_USER) { ui_list_select_id(&menu.list, M_LOGIN_PASS); menu.editing = M_LOGIN_PASS; SDL_StartTextInput(app.window); }
      else { ui_list_select_id(&menu.list, M_LOGIN_GO); if(key != SDLK_TAB) menuLogin(); }
      return;
    }
    if(key == SDLK_ESCAPE) { menuStopEditing(); return; }
    if(key != SDLK_UP && key != SDLK_DOWN) return;  // the letters come as text
    menuStopEditing();
  }
  switch(key) {
    case SDLK_UP: ui_list_move(&menu.list, -1); break;
    case SDLK_DOWN: ui_list_move(&menu.list, 1); break;
    case SDLK_LEFT: menuStep(-1); break;
    case SDLK_RIGHT: menuStep(1); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: menuChoose(); break;
    case SDLK_PAGEUP: case SDLK_PAGEDOWN: case SDLK_Q: case SDLK_E: menuTab(key == SDLK_PAGEUP || key == SDLK_Q ? -1 : 1); break;
    case SDLK_ESCAPE: case SDLK_BACKSPACE: menuBack(); break;
    case SDLK_TAB: closeMenu(); break;
    default: break;
  }
}

static void menuPadButton(SDL_GamepadButton b) {
  menu.usingPad = true;
  if(menu.binding >= 0) {
    if(menu.page == 2 && b != SDL_GAMEPAD_BUTTON_GUIDE) {
      rebind(menu.binding, true, 1, (int) b);
      menu.binding = -1;
    }
    return;
  }
  switch(b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: menuChoose(); break;
    case SDL_GAMEPAD_BUTTON_EAST: menuBack(); break;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: menuTab(-1); break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: menuTab(1); break;
    case SDL_GAMEPAD_BUTTON_GUIDE: case SDL_GAMEPAD_BUTTON_START: closeMenu(); break;
    default: break;  // the directions: menuPoll, which repeats them while held
  }
}

// Held directions (d-pad or stick) move, and repeat: 0 none, 1 up, 2 down, 3 left, 4 right.
static int menuPadDirection(void) {
  for(int i = 0; i < 2; i++) {
    SDL_Gamepad* p = app.pads[i];
    if(p == NULL) continue;
    Sint16 x = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY);
    if(SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -16000) return 1;
    if(SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > 16000) return 2;
    if(SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -16000) return 3;
    if(SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > 16000) return 4;
  }
  return 0;
}

static void menuDirection(int dir) {
  if(menu.binding >= 0) return;
  menu.usingPad = true;
  if(dir <= 2) ui_list_move(&menu.list, dir == 1 ? -1 : 1);
  else menuStep(dir == 3 ? -1 : 1);
}

static void menuPoll(void) {
  int dir = menuPadDirection();
  Uint64 now = SDL_GetTicks();
  if(menu.heldDir < 0) {  // just opened: wait for the direction held to let go
    if(dir == 0) menu.heldDir = 0;
  } else if(dir != menu.heldDir) {
    menu.heldDir = dir;
    if(dir) { menuDirection(dir); menu.nextRepeat = now + 380; }
  } else if(dir && now >= menu.nextRepeat) {
    menuDirection(dir);
    menu.nextRepeat = now + (dir <= 2 ? 110 : 180);
  }
  menuPollLogin();
}

// Mouse, touch and typing while the menu is open. Returns true when the event was the menu's.
static bool menuEvent(SDL_Event* e) {
  switch(e->type) {
    case SDL_EVENT_TEXT_INPUT: {
      size_t size;
      char* t = menuEditedText(&size);
      if(t) SDL_strlcat(t, e->text.text, size);
      return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
      ui_list_wheel(&menu.list, -e->wheel.y * dp(40));
      return true;
    case SDL_EVENT_MOUSE_MOTION:
      SDL_ConvertEventToRenderCoordinates(app.renderer, e);
      if(menu.touchDown) {
        float dy = e->motion.y - menu.touchY;
        if(SDL_fabsf(dy) > dp(10)) menu.touchDragged = true;
        if(menu.touchDragged) { menu.list.freeScroll = true; menu.list.scroll = menu.touchScroll - dy; }
      } else if(e->motion.which != SDL_TOUCH_MOUSEID && SDL_fabsf(e->motion.xrel) + SDL_fabsf(e->motion.yrel) > 1) {
        menu.usingPad = false;
        int i = ui_list_hit(&menu.list, e->motion.x, e->motion.y, NULL);
        if(i >= 0) menu.list.sel = i;
      }
      return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      SDL_ConvertEventToRenderCoordinates(app.renderer, e);
      if(e->button.button == SDL_BUTTON_RIGHT) { menuBack(); return true; }
      if(e->button.button == SDL_BUTTON_LEFT) {
        menu.touchDown = true;
        menu.touchDragged = false;
        menu.touchY = e->button.y;
        menu.touchScroll = menu.list.scroll;
      }
      return true;
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      SDL_ConvertEventToRenderCoordinates(app.renderer, e);
      if(e->button.button != SDL_BUTTON_LEFT || !menu.touchDown) return true;
      menu.touchDown = false;
      if(menu.touchDragged) return true;
      menu.usingPad = false;
      float x = e->button.x, y = e->button.y;
      if(!ui_inside(menu.panel, x, y)) { closeMenu(); return true; }  // outside the panel: back to the game
      for(int t = 0; t < 2; t++)
        if(ui_inside(menu.tabRect[t], x, y)) { if(t != menu.tab) menuShow(t, 0, 0); return true; }
      if(menu.binding >= 0) return true;
      bool back = false;
      int i = ui_list_hit(&menu.list, x, y, &back);
      if(i >= 0) {
        menu.list.sel = i;
        const UiRow* r = &menu.list.rows[i];
        if(r->kind == UI_ROW_OPTION && r->value[0] && r->id < M_BIND) menuRow(r->id, back ? -1 : 1, false);
        else menuRow(r->id, 1, true);
      }
      return true;
    }
    default:
      return false;
  }
}

static bool menuOpen(void) { return menu.open; }

static void drawMenu(void) {
  int ow, oh;
  SDL_GetCurrentRenderOutputSize(app.renderer, &ow, &oh);
  float W = (float) ow, H = (float) oh;
  SDL_SetRenderScale(app.renderer, 1, 1);
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  ui_frame(W, H);
  ui_portuguese = app.langPt;
  menuBuild();
  ui_rect((SDL_FRect) {0, 0, W, H}, (UiColor) {0, 0, 0, 150});
  float pw = SDL_min(W - dp(32), dp(760));
  SDL_FRect panel = {(W - pw) / 2, dp(14), pw, H - dp(28)};
  menu.panel = panel;
  ui_rrect(panel, dp(22), UI_PANEL);
  ui_rrect_stroke(panel, dp(22), dp(2), (UiColor) {255, 160, 70, 120});
  float x = panel.x + dp(22), y = panel.y + dp(16), right = panel.x + panel.w - dp(22);
  ui_text(x, y, 26, true, UI_INK, S(S_menu_title));
  float bw = ui_text_width_spaced(13, true, 0.2f, "TP4DROID");
  ui_text_spaced(right - bw, y + (ui_line(26) - ui_line(13)) / 2, 13, true, 0.2f, UI_ACCENT, "TP4DROID");
  y += ui_line(26) + dp(8);
  // The tabs (or, on a controls page, its name).
  if(menu.tab == 0 && menu.page != 0) {
    int title = menu.page == 1 ? S_menu_keys1 : menu.page == 3 ? S_menu_keys2 : S_menu_pad_buttons;
    ui_text_spaced(x + dp(4), y + dp(4), 14, true, 0.15f, UI_ACCENT, S(title));
    menu.tabRect[0] = menu.tabRect[1] = (SDL_FRect) {0, 0, 0, 0};
  } else {
    float cx = x;
    cx += ui_chip(cx, y, S(S_menu_tab_options), menu.tab == 0, false, false, &menu.tabRect[0]) + dp(8);
    cx += ui_chip(cx, y, S(S_cheevos), menu.tab == 1, false, false, &menu.tabRect[1]) + dp(8);
    bool pad = menu.usingPad || ((app.pads[0] || app.pads[1]) && !menu.keyboardUsed);
#ifdef SDL_PLATFORM_IOS
    if(pad)
#endif
    ui_text(cx + dp(6), y + dp(5), 13, false, UI_INK_DIM, pad ? "L1 / R1" : "PgUp / PgDn");
  }
  y += ui_line(14) + dp(10) + dp(10);
  // The hints at the bottom.
  const char* pairs[12];
  int n = 0;
  bool pad = menu.usingPad || ((app.pads[0] || app.pads[1]) && !menu.keyboardUsed);
  if(menu.binding >= 0) {
    pairs[n++] = pad ? "B" : "Esc"; pairs[n++] = S(S_net_cancel);
  } else {
    pairs[n++] = pad ? "✥" : S(S_hint_keys_move); pairs[n++] = S(S_hint_move);
    pairs[n++] = pad ? "A" : S(S_hint_keys_select); pairs[n++] = S(S_hint_select);
    if(menu.tab == 0 && menu.page == 0) { pairs[n++] = "◀▶"; pairs[n++] = S(S_hint_change); }
    pairs[n++] = pad ? "B" : S(S_hint_keys_back); pairs[n++] = S(S_hint_back);
    pairs[n++] = pad ? "Start" : "Tab"; pairs[n++] = S(S_menu_resume);
  }
  pairs[n] = NULL;
#ifdef SDL_PLATFORM_IOS
  if(!pad) pairs[0] = NULL;
#endif
  float hintsH = pairs[0] ? ui_line(13) + dp(12) : 0;
  if(pairs[0]) ui_hints(x, panel.y + panel.h - dp(12) - ui_line(13), 13, pairs, true);
  ui_list_draw(&menu.list, (SDL_FRect) {panel.x, y, panel.w, panel.y + panel.h - dp(10) - hintsH - y});
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
}
#endif

#ifdef __ANDROID__
static char* pickedRom;
static SDL_AtomicInt pickDone;

static void SDLCALL pickRomDone(void* userdata, const char* const* files, int filter) {
  (void) userdata; (void) filter;
  if(files && files[0]) pickedRom = SDL_strdup(files[0]);
  SDL_SetAtomicInt(&pickDone, 1);
}

// Shows the system file picker and copies the chosen file into the app's folder, where
// findRom looks. Only needed the first time.

static bool androidPickRom(void) {
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Top Gear",
    "Choose your Top Gear (USA) ROM (.sfc, .smc or .zip).\n\nA copy is kept in the app's folder, so this is only asked once.", NULL);
  SDL_SetAtomicInt(&pickDone, 0);
  SDL_ShowOpenFileDialog(pickRomDone, NULL, NULL, NULL, 0, NULL, false);
  while(!SDL_GetAtomicInt(&pickDone)) {
    SDL_Event e;
    if(SDL_WaitEventTimeout(&e, 100) && e.type == SDL_EVENT_QUIT) return false;
  }
  if(pickedRom == NULL) return false;
  size_t size = 0;
  void* data = SDL_LoadFile(pickedRom, &size);
  SDL_free(pickedRom);
  pickedRom = NULL;
  if(data == NULL) return false;
  size_t romSize = 0;
  void* rom = tg_unzip_rom(data, size, &romSize);
  if(rom) {
    SDL_free(data);
    data = rom;
    size = romSize;
  }
  char path[2048];
  SDL_snprintf(path, sizeof(path), "%s%s", SDL_GetBasePath(), defaultRomNames[0]);
  bool ok = SDL_SaveFile(path, data, size);
  SDL_free(data);
  return ok;
}
#endif

// While a network race waits for the other device: what's happening, in the debug font.
#ifdef __ANDROID__
// 2-player race screens are GameMenu.java's (translated, in the launcher's look): what is
// showing (0 none, 1 waiting, 2 failed), and the player this device is.
static void androidNetScreen(int what) {
  static int shown;
  if(what == shown) return;
  shown = what;
  char player[8];
  snprintf(player, sizeof(player), "%d", net_local_player());
  androidCall("netScreen", net_local_address(), player, what, (int) net_error());
}

// A race that can't go on: GameMenu.java says why, and the game ends when it's read.
static void androidNetFailed(void) {
  androidNetScreen(2);
  SDL_SetAtomicInt(&menuAction, MENU_NONE);
  for(bool done = false; !done; ) {
    SDL_Event e;
    while(SDL_PollEvent(&e)) if(e.type == SDL_EVENT_QUIT) done = true;
    if(SDL_GetAtomicInt(&menuAction) != MENU_NONE) done = true;
    SDL_SetRenderDrawColor(app.renderer, 18, 9, 32, 255);
    SDL_RenderClear(app.renderer);
    SDL_RenderPresent(app.renderer);
    SDL_Delay(30);
  }
}
#endif

static void drawNetScreen(void) {
  SDL_SetRenderDrawColor(app.renderer, 18, 9, 32, 255);
  SDL_RenderClear(app.renderer);
#ifdef __ANDROID__
  androidNetScreen(1);
  SDL_RenderPresent(app.renderer);
  SDL_Delay(16);
  return;
#endif
  int w, h;
  SDL_GetCurrentRenderOutputSize(app.renderer, &w, &h);
  float scale = SDL_max(1.0f, (float) h / 240.0f);
  SDL_SetRenderScale(app.renderer, scale, scale);
  char text[256];
  SDL_strlcpy(text, net_message(), sizeof(text));
  float y = h / scale / 2 - 24;
  SDL_SetRenderDrawColor(app.renderer, 255, 160, 70, 255);
  SDL_RenderDebugText(app.renderer, 20, y - 24, net_local_player() == 1 ? "2-PLAYER RACE: HOST" : "2-PLAYER RACE: JOIN");
  SDL_SetRenderDrawColor(app.renderer, 250, 240, 232, 255);
  for(char* line = text; line; ) {
    char* nl = strchr(line, '\n');
    if(nl) *nl = 0;
    SDL_RenderDebugText(app.renderer, 20, y, line);
    y += 14;
    line = nl ? nl + 1 : NULL;
  }
  SDL_SetRenderDrawColor(app.renderer, 196, 180, 206, 255);
  SDL_RenderDebugText(app.renderer, 20, y + 16, "Back: cancel");
  SDL_SetRenderScale(app.renderer, 1, 1);
  SDL_RenderPresent(app.renderer);
  SDL_Delay(16);
}

// How long the game's frames and the pictures take, written to the log every two seconds
// (adb logcat -s SDL/APP). "emu" is the game running one frame; "pic" is drawing and showing a
// picture, which waits for the display's refresh when vsync is on. A phone or box that cannot
// keep up shows emu averaging near or above 16.7 ms, or emu/s under 60.
static struct { Uint64 emuNs, emuMax, picNs, picMax, since; int emu, pic; } perf;

static void perfReport(Uint64 now) {
  if(perf.since == 0) { perf.since = now; return; }
  if(now - perf.since < 2000000000ull) return;
  double secs = (double) (now - perf.since) / 1e9;
  SDL_Log("perf: emu %.1f/s avg %.1f ms max %.1f ms | pic %.1f/s avg %.1f ms max %.1f ms",
    perf.emu / secs, perf.emu ? perf.emuNs / 1e6 / perf.emu : 0.0, perf.emuMax / 1e6,
    perf.pic / secs, perf.pic ? perf.picNs / 1e6 / perf.pic : 0.0, perf.picMax / 1e6);
  perf.emuNs = perf.emuMax = perf.picNs = perf.picMax = 0;
  perf.emu = perf.pic = 0;
  perf.since = now;
}

static bool runFrame(int samples) {
  Uint64 t0 = SDL_GetTicksNS();
  bool ok = runFrameImpl(samples);
  Uint64 d = SDL_GetTicksNS() - t0;
  perf.emu++;
  perf.emuNs += d;
  if(d > perf.emuMax) perf.emuMax = d;
  return ok;
}

static void present(void) {
  Uint64 t0 = SDL_GetTicksNS();
  presentImpl();
  Uint64 t1 = SDL_GetTicksNS();
  perf.pic++;
  perf.picNs += t1 - t0;
  if(t1 - t0 > perf.picMax) perf.picMax = t1 - t0;
  perfReport(t1);
}

int main(int argc, char** argv) {
  SDL_SetAppMetadata("Top Gear", "0.1", "topgear-pc");
#ifdef __ANDROID__
  // Landscape only, and the Back button opens the options menu instead of closing the app.
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
  SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
  if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear", SDL_GetError(), NULL);
    return 1;
  }
#ifdef SDL_PLATFORM_IOS
  // The launcher first (choose the game, its ROM and the options); the settings it saves are
  // read just below.
  static char launcherRom[1024];
  bool launcherChose = tg_launcher_run(launcherRom, sizeof(launcherRom), NULL, NULL);
#elif defined(TG_LAUNCHER_INPROCESS)
  // Linux: started with no arguments, the launcher comes first, and the game then plays in
  // its window (Steam's Game Mode keeps showing it; see src/launcher.c).
  static char launcherRom[2048];
  SDL_Window* launcherWindow = NULL;
  SDL_Renderer* launcherRenderer = NULL;
  bool launcherChose = false;
  if(argc == 1) {
    launcherChose = tg_launcher_run(launcherRom, sizeof(launcherRom), &launcherWindow, &launcherRenderer);
    if(!launcherChose) {
      SDL_Quit();
      return 0;
    }
  }
#endif

  // Remembered options first; the command line can turn more on.
  app.aspect = ASPECT_4_3;
  app.vsync = true;
  app.rearWarning = true;
  app.netSolo = app.netInset = true;
  app.modernControls = true;
  app.stickDead = 4;
  app.rivalHighlight = true;
  app.lapCounter = true;
  app.blurFill = true;
  {
    // The menus in Portuguese when the system's first language is.
    int n = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&n);
    if(locales && n > 0 && locales[0]->language && strcmp(locales[0]->language, "pt") == 0) app.langPt = true;
    if(tg_steam_language_pt()) app.langPt = true;  // Steam in Portuguese, the system not
    SDL_free(locales);
  }
  // Everywhere: widescreen (unless the screen is 4:3), the full-screen view (1-player races fill the screen, no
  // computer's view below), smooth motion, rumble and auto-save. Pictures drawn between
  // frames only on a screen of 120 Hz or more (and always on a Steam Deck, as before).
  // settings.txt and the menus still change them.
  // The Mega Drive music in the SNES Top Gear 2 stays off until it is asked for.
  app.wide = wideDisplay();
  app.fullView = true;
  app.smooth = true;
  app.rumble = true;
  app.autoSave = true;
  app.mdMix = true;
  app.highFps = fastDisplay();
  if(tg_is_steam_deck()) {
    app.highFps = true;
    app.fullscreen = true;  // full screen from the start
  }
  char* prefDir = SDL_GetPrefPath("topgear-pc", "Top Gear");
  if(prefDir) {
    snprintf(app.settingsPath, sizeof(app.settingsPath), "%ssettings.txt", prefDir);
    snprintf(app.progressPath, sizeof(app.progressPath), "%sprogress.txt", prefDir);
    snprintf(app.checkpointPath, sizeof(app.checkpointPath), "%schampionship.bin", prefDir);
    snprintf(app.password2Path, sizeof(app.password2Path), "%spassword2.txt", prefDir);
    SDL_free(prefDir);
    loadSettings();
    if(!wideDisplay()) app.wide = false;  // a 4:3 screen: never widescreen, even if saved on
    loadProgress();
    loadPassword2();
  }
#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
  app.fullscreen = true;  // hides Android's status and navigation bars
#endif
  // Steam's Game Mode (gamescope) shows one window over the whole screen: the picture fits
  // the screen's shape (16:10 on a Steam Deck) only when the window is full screen too.
  if(SDL_getenv("GAMESCOPE_WAYLAND_DISPLAY") || (SDL_getenv("SteamGameId") && tg_is_steam_deck())) app.fullscreen = true;
  const char* romArg = NULL;
  const char* replayPath = NULL;
  const char* dspArg = NULL;
  const char* netJoin = NULL;
  const char* netRecord = NULL;  // --net-record: where a network race's buttons go (Android)
  int netHostPort = 0;
#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
  bool record = false;  // Android closes apps without warning: the files would stay empty
#else
  bool record = true;
#endif
  bool original = false;
  for(int i = 1; i < argc; i++) {
    if(strcmp(argv[i], "--no-record") == 0) record = false;
    else if(strcmp(argv[i], "--original") == 0) original = true;
    else if(strcmp(argv[i], "--smooth") == 0) app.smooth = true;
    else if(strcmp(argv[i], "--rumble") == 0) app.rumble = true;
    else if(strcmp(argv[i], "--keep-music") == 0) app.keepMusic = true;
    else if(strcmp(argv[i], "--smooth-scaling") == 0) {}  // removed; still accepted
    else if(strcmp(argv[i], "--full-view") == 0) app.fullView = true;
    else if(strcmp(argv[i], "--tall-road") == 0) app.tallRoad = true;
    else if(strcmp(argv[i], "--map-top") == 0) app.mapTop = true;
    else if(strcmp(argv[i], "--speed-bottom") == 0) app.speedBottom = true;
    else if(strcmp(argv[i], "--wide") == 0) app.wide = true;
    else if(strcmp(argv[i], "--side-by-side") == 0) app.sideBySide = true;
    else if(strcmp(argv[i], "--ghost") == 0) app.ghost = true;
    else if(strcmp(argv[i], "--smooth-camera") == 0) app.camSmooth = true;
    else if(strcmp(argv[i], "--best-times") == 0) app.bestTimes = true;
    else if(strcmp(argv[i], "--lap-counter") == 0) app.lapCounter = true;
    else if(strcmp(argv[i], "--rival") == 0) app.rivalHighlight = true;
    else if(strcmp(argv[i], "--auto-save") == 0) app.autoSave = true;
    else if(strcmp(argv[i], "--continue") == 0) app.resetRequested = app.continueRequested = true;  // as Shift+F5 at start
    else if(strcmp(argv[i], "--slot") == 0 && i + 1 < argc) {  // the championship to carry on, or to replace
      int slot = atoi(argv[++i]);
      app.slotReplace = slot >= 1 && slot <= kSlots ? slot : 0;
    }
    else if(strcmp(argv[i], "--tv-colour") == 0) app.tvColour = true;
    else if(strcmp(argv[i], "--high-fps") == 0) app.highFps = app.smooth = true;
    else if(strcmp(argv[i], "--vsync") == 0) app.vsync = true;
    else if(strcmp(argv[i], "--no-vsync") == 0) app.vsync = false;
    else if(strcmp(argv[i], "--filter") == 0 && i + 1 < argc) {
      i++;
      for(int f = 0; f < FILTER_COUNT; f++) if(strcmp(argv[i], filterNames[f]) == 0) app.filter = f;
    }
    else if(strcmp(argv[i], "--replay") == 0 && i + 1 < argc) replayPath = argv[++i];
    else if(strcmp(argv[i], "--dsp") == 0 && i + 1 < argc) dspArg = argv[++i];
    // A network race: --net-host [port] waits for player 2; --net-join address[:port] joins.
    else if(strcmp(argv[i], "--net-host") == 0) netHostPort = i + 1 < argc && atoi(argv[i + 1]) > 0 ? atoi(argv[++i]) : TG_NET_PORT;
    else if(strcmp(argv[i], "--net-join") == 0 && i + 1 < argc) netJoin = argv[++i];
    else if(strcmp(argv[i], "--net-name") == 0 && i + 1 < argc) net_set_name(argv[++i]);
    else if(strcmp(argv[i], "--net-record") == 0 && i + 1 < argc) netRecord = argv[++i];
    else romArg = argv[i];
  }

#if defined(TG_LAUNCHER_INPROCESS) || defined(SDL_PLATFORM_IOS)
  // The launcher's 2 players page: host a race, or join one.
  if(launcherChose && tg_launcher_net[0]) {
    if(strcmp(tg_launcher_net, "host") == 0) netHostPort = TG_NET_PORT;
    else netJoin = tg_launcher_net;
  }
#endif
  TgRom rom;
  char message[4096];
#if defined(TG_LAUNCHER_INPROCESS) && !defined(SDL_PLATFORM_IOS)
  if(romArg == NULL && launcherChose) romArg = launcherRom;
#endif
#ifdef SDL_PLATFORM_IOS
  // The ROMs in Documents (Files app): the one there, or the game the player picks.
  char iosRom[1024];
  if(romArg == NULL && launcherChose) romArg = launcherRom;
  bool iosHasRom = romArg == NULL && tg_ios_choose_rom(iosRom, sizeof(iosRom));
  if(iosHasRom) romArg = iosRom;
#endif
  bool found = findRom(romArg, &rom, message, sizeof(message));
#ifdef SDL_PLATFORM_IOS
  if(!found && !iosHasRom)
    SDL_strlcpy(message, "TP4Droid needs your own copy of the game (USA ROM, .sfc or .smc, not zipped).\n\n"
      "Open the Files app, go to On My iPhone > TP4Droid and put the ROM there, then open TP4Droid again.", sizeof(message));
#endif
#ifdef __ANDROID__
  // No ROM in the app's folder yet: let the player choose it once, and keep a copy.
  if(!found && romArg == NULL && androidPickRom()) found = findRom(NULL, &rom, message, sizeof(message));
#endif
  if(!found) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear", message, NULL);
    SDL_Quit();
    return 1;
  }
  app.game = tg_game_create(&rom);
  if(app.game == NULL) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear", "Failed to start the game.", NULL);
    return 1;
  }
  if(rom.game == TG_GAME_TOPGEAR3000 && dspArg && !loadDspFirmware(dspArg)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear 3000",
      "That file isn't the DSP-4 chip's firmware (8192 bytes).", NULL);
    return 1;
  }
  // The translated C code runs the races; --original runs the game's own code throughout,
  // with its slowdown and loading pauses (recordings made that way can be checked call by
  // call: tg_headless --port verify).
  // The Mega Drive Top Gear 2 is the original game on our Mega Drive: none of the SNES games'
  // extras (they are made from the SNES code), its music with the effects instead.
  app.md = rom.game == TG_GAME_MD_TOPGEAR2;
  if(app.md) {
    original = true;
    app.mdGameRom = rom.data;
  }
  app.original = original;
  app.gameId = rom.game;
  app.plain = original || rom.game != TG_GAME_TOPGEAR;
  // The Mega Drive Top Gear 2 is still the original game, but the widescreen view is
  // available for its races: only that enhancement is released for it.
  app.wideOk = !original || app.md;
  // Smooth motion: the C port runs the race every frame; the Mega Drive game's race is run in C
  // too and drawn from its state, at any moment (md_tg2_set_smooth).
  app.smoothOk = !original || app.md;
  app.highFpsOk = !original || app.md;
  // Top Gear 3000 has no side by side yet (nor countries to remember: its auto-save is the
  // championship's checkpoint only).
  app.extrasOk = !original && rom.game != TG_GAME_TOPGEAR3000;
  app.autoSaveOk = !original || app.md;
  app.ghostOk = !original;
  // Sound only, so it's fine with recordings and --original alike.
  app.keepMusicOk = rom.game == TG_GAME_TOPGEAR2 && !app.md;
  if(rom.game == TG_GAME_TOPGEAR2 && !original) loadMdRom();
  // Top Gear 3000's C port is under way: its translated routines run, the rest is the original.
  tg_game_set_port_mode(app.game, original ? TG_PORT_OFF : TG_PORT_NATIVE);

  if(replayPath) {
    if(!tg_input_script_load(replayPath, &app.replay, message, sizeof(message))) {
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear", message, NULL);
      return 1;
    }
    app.replaying = true;
    record = false;
  }
  // START skips Top Gear's title. Off for replays: recordings from before it would go astray.
  tg_port_quick_title = !app.replaying;
  applyMusic();
  if(record) startRecording();
  // Ghost cars: the best race on each course, kept with the settings.
  char* pref = SDL_GetPrefPath("topgear-pc", "Top Gear");
  if(pref) {
    // One file per game: Top Gear 2's courses are numbered differently.
    snprintf(app.ghostPath, sizeof(app.ghostPath), app.gameId == TG_GAME_TOPGEAR2 ? "%sghosts2.bin" : app.gameId == TG_GAME_TOPGEAR3000 ? "%sghosts3.bin" : "%sghosts.bin", pref);
    if(app.gameId == TG_GAME_TOPGEAR) snprintf(app.bestTimesPath, sizeof(app.bestTimesPath), "%sbest-times.txt", pref);
    SDL_free(pref);
    if(app.bestTimesPath[0] && app.wideOk) tg_game_load_best_times(app.game, app.bestTimesPath);
    if(app.ghostOk) tg_game_load_ghosts(app.game, app.ghostPath);
  }
  startCheevos(&rom);

  loadControls();
#if defined(TG_LAUNCHER_INPROCESS) && !defined(SDL_PLATFORM_IOS)
  if(launcherWindow) {
    // The launcher's window, kept: Steam's Game Mode shows this window the whole time.
    app.window = launcherWindow;
    app.renderer = launcherRenderer;
    SDL_SetWindowTitle(app.window, "Top Gear");
    SDL_SetRenderVSync(app.renderer, app.vsync ? 1 : 0);
    if(!app.fullscreen && !(SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN)) SDL_SetWindowSize(app.window, app.wide ? 1366 : 1024, 768);
    // The launcher took the "gamepad added" events of the pads already connected.
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for(int i = 0; ids && i < count; i++) openPad(ids[i]);
    SDL_free(ids);
  } else
#endif
  if(!SDL_CreateWindowAndRenderer("Top Gear", app.wide ? 1366 : 1024, 768, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &app.window, &app.renderer)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear", SDL_GetError(), NULL);
    return 1;
  }
  SDL_SetWindowMinimumSize(app.window, SNES_W, SNES_H);
#ifndef __ANDROID__
  ui_init(app.renderer);  // the pause menu's look (src/ui.c)
#endif
  if(app.fullscreen) SDL_SetWindowFullscreen(app.window, true);
  app.texture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, tg_game_fb_width(app.game), TG_FB_HEIGHT);
  SDL_SetTextureScaleMode(app.texture, SDL_SCALEMODE_NEAREST);
  updateTitle();

  SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, AUDIO_RATE};
  app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
  if(app.audio) SDL_ResumeAudioStreamDevice(app.audio);

  if(netHostPort || netJoin) {
    keepOwnSettings();
    app.net = true;
    applyMusic();
    record = false;
    bool ok;
    if(netJoin) {
      char address[256];
      SDL_strlcpy(address, netJoin, sizeof(address));
      int port = TG_NET_PORT;
      char* colon = strrchr(address, ':');
      if(colon) { *colon = 0; port = atoi(colon + 1); }
      ok = net_join(address, port, (int) app.gameId);
    } else {
      // The host's options that change how the game runs go to the guest with the welcome.
      char settings[1024];
      int n = 0;
      for(size_t i = 0; i < SDL_arraysize(kSettings) && n < (int) sizeof(settings) - 40; i++)
        if(netShared(kSettings[i].name)) n += snprintf(settings + n, sizeof(settings) - n, "%s %d\n", kSettings[i].name, *kSettings[i].value ? 1 : 0);
      ok = net_host(netHostPort, (int) app.gameId, settings);
    }
    if(!ok) {
#ifdef __ANDROID__
      androidNetFailed();
#else
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TP4Droid", net_message(), app.window);
#endif
      return 1;
    }
    app.ghost = false;  // ghosts are this device's own races
    if(netRecord) startNetRecording(netRecord);
  }

  Uint64 next = SDL_GetTicksNS();
  double sampleAcc = 0;
  bool running = true;
  while(running) {
    SDL_Event e;
#ifndef __ANDROID__
    {
      // For checking the menu's layout: TG_MENU_AT=n opens it after n passes of this loop
      // (TG_MENU_TAB=1: on RetroAchievements; TG_MENU_PAGE=n: a controls page; with
      // TG_SHOT_DIR, devShot saves it).
      static int at = -2, passes;
      if(at == -2) at = SDL_getenv("TG_MENU_AT") ? SDL_atoi(SDL_getenv("TG_MENU_AT")) : -1;
      if(at >= 0 && ++passes == at) {
        openMenu();
        if(SDL_getenv("TG_MENU_TAB") || SDL_getenv("TG_MENU_PAGE"))
          menuShow(SDL_getenv("TG_MENU_TAB") ? SDL_atoi(SDL_getenv("TG_MENU_TAB")) : 0, SDL_getenv("TG_MENU_PAGE") ? SDL_atoi(SDL_getenv("TG_MENU_PAGE")) : 0, 0);
      }
    }
#endif
    while(SDL_PollEvent(&e)) {
#ifndef __ANDROID__
      if(menu.open && menuEvent(&e)) continue;
#endif
      switch(e.type) {
        case SDL_EVENT_QUIT: running = false; break;
        case SDL_EVENT_GAMEPAD_ADDED: openPad(e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_REMOVED: closePad(e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
          if(menu.open) {
#ifndef __ANDROID__
            menuPadButton((SDL_GamepadButton) e.gbutton.button);  // on Android GameMenu.java has the buttons
#endif
          }
          else if(e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) openMenu();
          else {
            // Handhelds keep the guide button for the system: Select + Start, or both stick
            // buttons (L3 + R3), open the menu too.
            SDL_Gamepad* pad = SDL_GetGamepadFromID(e.gbutton.which);
            if(pad && ((SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK) && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) ||
                       (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_STICK) && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK))))
              openMenu();
          }
          break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
          bool down = e.type == SDL_EVENT_KEY_DOWN;
          // Android's Back button: opens the options menu, and goes back inside it.
          if(e.key.key == SDLK_AC_BACK) e.key.key = menu.open ? SDLK_ESCAPE : SDLK_TAB;
          if(menu.open) {
#ifndef __ANDROID__
            if(down) menuKey(e.key.key);
#endif
            break;
          }
          if(down && !e.key.repeat && e.key.key == SDLK_TAB) {
            openMenu();
            break;
          }
          if(down && !e.key.repeat) {
            if(e.key.key == SDLK_F11 || (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
              app.fullscreen = !app.fullscreen;
              SDL_SetWindowFullscreen(app.window, app.fullscreen);
              saveSettings();
              break;
            }
            if(e.key.key == SDLK_ESCAPE && app.fullscreen) {
              app.fullscreen = false;
              SDL_SetWindowFullscreen(app.window, false);
              saveSettings();
              break;
            }
            if(e.key.key == SDLK_F2) { app.aspect = (app.aspect + 1) % ASPECT_COUNT; updateTitle(); break; }
            if(e.key.key == SDLK_F3) { app.integerScale = !app.integerScale; updateTitle(); break; }
            if(e.key.key == SDLK_F4) { app.filter = (app.filter + 1) % FILTER_COUNT; updateTitle(); break; }
            if(e.key.key == SDLK_F5) { app.resetRequested = true; app.continueRequested = (e.key.mod & SDL_KMOD_SHIFT) != 0; break; }
            if(e.key.key == SDLK_F6 && (e.key.mod & SDL_KMOD_SHIFT) && app.highFpsOk && !app.net) {
              // In-between frames need the race to move every frame: smooth motion comes on too.
              app.highFps = !app.highFps;
              if(app.highFps && !app.replaying) app.smooth = true;
              updateTitle();
              break;
            }
            if(e.key.key == SDLK_F6 && !app.replaying) {
              app.smooth = !app.smooth;
              if(!app.smooth) app.highFps = false;
              updateTitle();
              break;
            }
            if(e.key.key == SDLK_F8) { app.rumble = !app.rumble; updateTitle(); break; }
            if(e.key.key == SDLK_F9 && !app.replaying) {
              // Off, then full view with the original's low horizon, then with a tall road.
              if(app.md) app.fullView = !app.fullView, app.tallRoad = false;
              else if(!app.fullView) app.fullView = true;
              else if(!app.tallRoad) app.tallRoad = true;
              else app.fullView = app.tallRoad = false;
              updateTitle();
              break;
            }
            if(e.key.key == SDLK_F12 && !app.replaying) { app.sideBySide = !app.sideBySide; updateTitle(); break; }
            if(e.key.key == SDLK_F1 && (e.key.mod & SDL_KMOD_SHIFT)) { app.autoSave = !app.autoSave; updateTitle(); break; }
            if(e.key.key == SDLK_F1 && !app.replaying) { app.ghost = !app.ghost; updateTitle(); break; }
            if(e.key.key == SDLK_F10 && !app.replaying) {
              app.wide = !app.wide;
              if(!app.fullscreen) {
                // A window gets the shape of the picture: 16:9 for widescreen, else 4:3.
                int w, h;
                SDL_GetWindowSize(app.window, &w, &h);
                SDL_SetWindowSize(app.window, app.wide ? h * 16 / 9 : h * 4 / 3, h);
              }
              updateTitle();
              break;
            }
          }
          for(int p = 1; p <= 2; p++) {
            uint16_t button = keyToButton(e.key.key, p);
            if(button && !(e.key.mod & SDL_KMOD_ALT)) {
              if(down) app.keys[p] |= button;
              else app.keys[p] &= ~button;
            }
          }
          break;
        }
      }
    }

#ifdef __ANDROID__
    // Touch: the MENU button opens the options menu (GameMenu.java, which takes the buttons
    // and touches while it shows).
    if(SDL_SetAtomicInt(&touchMenu, 0) && !menu.open) openMenu();
    androidMenuPoll();
#endif
#ifdef SDL_PLATFORM_IOS
    {
      // Touch: MENU opens the menu, which then takes touches itself (menuEvent).
      static bool lastMenu;
      tg_ios_touch_buttons();
      bool menuNow = !menu.open && tg_ios_touch_menu();
      if(menuNow && !lastMenu) openMenu();
      lastMenu = menuNow;
    }
#endif
    if(menu.quit) break;
    if(app.net) {
      NetState ns = net_poll();
      if(ns == NET_FAILED) {
#ifdef __ANDROID__
        androidNetFailed();
#else
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "TP4Droid", net_message(), app.window);
#endif
        break;
      }
#ifdef __ANDROID__
      if(ns != NET_WAITING) androidNetScreen(0);
#endif
      if(ns == NET_PLAYING && !app.netSettingsApplied) {
        // Before the first frame: the guest takes the host's options that change the game.
        const char* hs = net_host_settings();
        if(hs) {
          char* copy = SDL_strdup(hs);
          for(char* line = copy; line && *line; ) {  // only the shared ones count
            char* next = strchr(line, '\n');
            if(next) *next++ = 0;
            char name[32];
            int value;
            if(sscanf(line, "%31s %d", name, &value) == 2 && netShared(name))
              for(size_t i = 0; i < SDL_arraysize(kSettings); i++) if(strcmp(name, kSettings[i].name) == 0) *kSettings[i].value = value != 0;
            line = next;
          }
          SDL_free(copy);
          app.ghost = false;
          updateTitle();
        }
        app.netSettingsApplied = true;
        recordSettings("options after the host's came");
      }
      if(ns == NET_WAITING) {
        if(menu.open) break;  // Back while waiting: give up
        drawNetScreen();
        next = SDL_GetTicksNS();
        continue;
      }
    }
    if(app.vsync != app.vsyncNow) {
      // VSync only changes when pictures are shown; the game keeps its own 60 Hz clock below.
      SDL_SetRenderVSync(app.renderer, app.vsync ? 1 : 0);
      app.vsyncNow = app.vsync;
    }
    // The sound holds while the menu shows, and goes on from where it stopped.
    if(app.audio && menu.open != app.audioPaused) {
      if(menu.open) SDL_PauseAudioStreamDevice(app.audio);
      else SDL_ResumeAudioStreamDevice(app.audio);
      app.audioPaused = menu.open;
    }
    Uint64 now = SDL_GetTicksNS();
#ifdef __ANDROID__
    if(SDL_SetAtomicInt(&cheevosLogin, 0) && cheevosRom) startCheevos(cheevosRom);
#endif
    if(menu.open) {
#ifndef __ANDROID__
      menuPoll();
#endif
      cheevos_idle();
      // The game waits; the picture stays, with the menu over it.
      present();
      if(!app.vsyncNow) SDL_DelayPrecise((Uint64) FRAME_NS);
      next = SDL_GetTicksNS();
      continue;
    }
    if(now - next > (Uint64) (FRAME_NS * 8) && now > next) next = now;  // resync after a stall
    bool highFps = app.highFps && app.highFpsOk;
    if(highFps) {
      // A picture every refresh of the display (with vsync), or as fast as they can be drawn.
      // Every frame due runs, so the game keeps its pace when pictures take longer than a
      // frame to draw.
      for(int k = 0; k < 4 && now >= next; k++) {
        sampleAcc += AUDIO_RATE * FRAME_NS / 1e9;
        int samples = (int) sampleAcc;
        sampleAcc -= samples;
        if(!runFrame(samples)) { next = now; break; }  // waiting for the other player
        next += (Uint64) FRAME_NS;
        now = SDL_GetTicksNS();
      }
      // The picture between the last two frames, as far on as the time since the last.
      double t = 1.0 - (double) (next > now ? next - now : 0) / FRAME_NS;
      if(tg_game_interp(app.game, (float) t)) uploadPicture();
      present();
    } else if(now >= next) {
      // As above: frames that are late run before the next picture.
      for(int k = 0; k < 4 && now >= next; k++) {
        sampleAcc += AUDIO_RATE * FRAME_NS / 1e9;
        int samples = (int) sampleAcc;
        sampleAcc -= samples;
        if(!runFrame(samples)) { next = now; break; }  // waiting for the other player
        next += (Uint64) FRAME_NS;
        now = SDL_GetTicksNS();
      }
      present();
    } else {
      SDL_DelayPrecise(next - now);
    }
  }

  stopRecording();
  cheevos_stop();
  tg_input_script_free(&app.replay);
  tg_game_destroy(app.game);
  tg_rom_free(&rom);
  for(int i = 0; i < 2; i++) if(app.pads[i]) SDL_CloseGamepad(app.pads[i]);
  if(app.audio) SDL_DestroyAudioStream(app.audio);
  SDL_DestroyTexture(app.texture);
  if(app.insetTexture) SDL_DestroyTexture(app.insetTexture);
#ifndef __ANDROID__
  for(size_t i = 0; i < SDL_arraysize(menuBadges); i++) if(menuBadges[i].tex) SDL_DestroyTexture(menuBadges[i].tex);
  ui_quit();
#endif
  SDL_DestroyRenderer(app.renderer);
  SDL_DestroyWindow(app.window);
  SDL_Quit();
  return 0;
}
