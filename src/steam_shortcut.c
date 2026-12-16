// "Add to Steam" (Linux, for the Steam Deck's Game Mode): see steam_shortcut.h.
//
// Steam keeps its non-Steam games in userdata/<account>/config/shortcuts.vdf, a binary
// key-value file: 0x00 starts a map, 0x01 a string, 0x02 a 32-bit number, 0x08 ends a map.
// The shortcut gets an id (crc32 of the quoted program path and the name, top bit set), and
// the library art goes in config/grid/ under that id: <id>p.png (portrait capsule), <id>.png
// (header), <id>_hero.png, <id>_logo.png and <id>_icon.png.

#include "steam_shortcut.h"

#ifdef SDL_PLATFORM_LINUX

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define APP_NAME "TP4Droid"

static uint32_t crc32(const char* s) {
  uint32_t c = 0xFFFFFFFFu;
  for(; *s; s++) {
    c ^= (uint8_t) *s;
    for(int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}

typedef struct {
  uint8_t* data;
  size_t size, cap;
} Buf;

static void put(Buf* b, const void* p, size_t n) {
  if(b->size + n > b->cap) {
    b->cap = (b->size + n) * 2 + 256;
    b->data = SDL_realloc(b->data, b->cap);
  }
  memcpy(b->data + b->size, p, n);
  b->size += n;
}
static void putByte(Buf* b, uint8_t v) { put(b, &v, 1); }
static void putStr(Buf* b, const char* s) { put(b, s, strlen(s) + 1); }
static void field(Buf* b, const char* key, const char* value) { putByte(b, 1); putStr(b, key); putStr(b, value); }
static void number(Buf* b, const char* key, uint32_t v) {
  putByte(b, 2);
  putStr(b, key);
  uint8_t le[4] = {(uint8_t) v, (uint8_t) (v >> 8), (uint8_t) (v >> 16), (uint8_t) (v >> 24)};
  put(b, le, 4);
}

// Walks one map starting after its name; returns the offset just past its 0x08, or 0 if the
// file is malformed. When appname is TP4Droid, *ours is set (and *ourId to its appid).
static size_t skipMap(const uint8_t* d, size_t n, size_t p, bool* ours, uint32_t* ourId) {
  uint32_t id = 0;
  bool mine = false;
  while(p < n) {
    uint8_t type = d[p++];
    if(type == 0x08) {
      if(mine && ours) { *ours = true; if(id) *ourId = id; }
      return p;
    }
    const char* key = (const char*) d + p;
    size_t kl = strnlen(key, n - p);
    if(p + kl >= n) return 0;
    p += kl + 1;
    if(type == 0x00) {
      p = skipMap(d, n, p, NULL, NULL);
      if(p == 0) return 0;
    } else if(type == 0x01) {
      const char* v = (const char*) d + p;
      size_t vl = strnlen(v, n - p);
      if(p + vl >= n) return 0;
      if(SDL_strcasecmp(key, "appname") == 0 && strcmp(v, APP_NAME) == 0) mine = true;
      p += vl + 1;
    } else if(type == 0x02) {
      if(p + 4 > n) return 0;
      if(SDL_strcasecmp(key, "appid") == 0) id = d[p] | d[p + 1] << 8 | d[p + 2] << 16 | (uint32_t) d[p + 3] << 24;
      p += 4;
    } else if(type == 0x07) {
      p += 8;
    } else {
      return 0;
    }
  }
  return 0;
}

static bool copyFile(const char* from, const char* to) {
  size_t size = 0;
  void* data = SDL_LoadFile(from, &size);
  if(data == NULL) return false;
  FILE* f = fopen(to, "wb");
  bool ok = f && fwrite(data, 1, size, f) == size;
  if(f) fclose(f);
  SDL_free(data);
  return ok;
}

// One Steam account: adds the shortcut (unless it is there) and the art.
static bool addTo(const char* config, const char* exe, const char* startDir, const char* artDir, char* why, size_t whySize) {
  char path[2048], quoted[2048];
  snprintf(quoted, sizeof(quoted), "\"%s\"", exe);
  // Steam's own id for a shortcut: crc32 of the quoted program and the name, top bit set.
  char key[4096];
  snprintf(key, sizeof(key), "%s%s", quoted, APP_NAME);
  uint32_t id = crc32(key) | 0x80000000u;
  snprintf(path, sizeof(path), "%s/shortcuts.vdf", config);
  size_t size = 0;
  uint8_t* old = SDL_LoadFile(path, &size);
  Buf out = {0};
  bool ours = false;
  uint32_t ourId = 0;
  if(old && size > 0) {
    // 0x00 "shortcuts" { entries } 0x08, then the root's 0x08.
    static const char head[] = "\0shortcuts";
    if(size < sizeof(head) + 2 || memcmp(old, head, sizeof(head)) != 0) {
      snprintf(why, whySize, "Steam's shortcuts.vdf isn't in the expected format.");
      SDL_free(old);
      return false;
    }
    size_t p = sizeof(head);
    int count = 0;
    size_t end = 0;
    while(p < size) {
      if(old[p] == 0x08) { end = p; break; }
      if(old[p] != 0x00) break;
      p++;
      size_t kl = strnlen((const char*) old + p, size - p);
      p += kl + 1;
      bool mine = false;
      uint32_t mid = 0;
      p = skipMap(old, size, p, &mine, &mid);
      if(p == 0) break;
      if(mine) { ours = true; ourId = mid; }
      count++;
    }
    if(end == 0) {
      snprintf(why, whySize, "Steam's shortcuts.vdf couldn't be read.");
      SDL_free(old);
      return false;
    }
    if(ours) {
      if(ourId) id = ourId;  // already there: only the art is refreshed
    } else {
      // A backup first, then the old entries with ours after them.
      char backup[2100];
      snprintf(backup, sizeof(backup), "%s/shortcuts.vdf.tp4droid-backup", config);
      copyFile(path, backup);
      put(&out, old, end);
      char index[16];
      snprintf(index, sizeof(index), "%d", count);
      putByte(&out, 0);
      putStr(&out, index);
    }
  } else {
    put(&out, "\0shortcuts", 11);
    putByte(&out, 0);
    putStr(&out, "0");
  }
  if(!ours) {
    char icon[2100], start[2100];
    snprintf(icon, sizeof(icon), "%s/grid/%u_icon.png", config, id);
    snprintf(start, sizeof(start), "\"%s\"", startDir);
    number(&out, "appid", id);
    field(&out, "AppName", APP_NAME);
    field(&out, "Exe", quoted);
    field(&out, "StartDir", start);
    field(&out, "icon", icon);
    field(&out, "ShortcutPath", "");
    field(&out, "LaunchOptions", "");
    number(&out, "IsHidden", 0);
    number(&out, "AllowDesktopConfig", 1);
    number(&out, "AllowOverlay", 1);
    number(&out, "OpenVR", 0);
    number(&out, "Devkit", 0);
    field(&out, "DevkitGameID", "");
    number(&out, "DevkitOverrideAppID", 0);
    number(&out, "LastPlayTime", 0);
    field(&out, "FlatpakAppID", "");
    putByte(&out, 0);
    putStr(&out, "tags");
    putByte(&out, 8);  // end of tags
    putByte(&out, 8);  // end of our entry
    putByte(&out, 8);  // end of shortcuts
    putByte(&out, 8);  // end of the file's root
    char tmp[2100];
    snprintf(tmp, sizeof(tmp), "%s/shortcuts.vdf.tp4droid-new", config);
    FILE* f = fopen(tmp, "wb");
    bool ok = f && fwrite(out.data, 1, out.size, f) == out.size;
    if(f) ok = fclose(f) == 0 && ok;
    if(!ok || rename(tmp, path) != 0) {
      remove(tmp);
      snprintf(why, whySize, "Couldn't write Steam's shortcuts.vdf.");
      SDL_free(out.data);
      SDL_free(old);
      return false;
    }
  }
  SDL_free(out.data);
  SDL_free(old);
  // The art, named by the shortcut's id.
  char grid[2100];
  snprintf(grid, sizeof(grid), "%s/grid", config);
  mkdir(grid, 0755);
  static const char* const art[][2] = {
    {"capsule.png", "p.png"}, {"header.png", ".png"}, {"hero.png", "_hero.png"},
    {"logo.png", "_logo.png"}, {"icon.png", "_icon.png"}};
  for(size_t i = 0; i < sizeof art / sizeof art[0]; i++) {
    char from[2100], to[2200];
    snprintf(from, sizeof(from), "%s%s", artDir, art[i][0]);
    snprintf(to, sizeof(to), "%s/%u%s", grid, id, art[i][1]);
    copyFile(from, to);
  }
  return true;
}

static const char* steamDir(void) {
  static char dir[1024];
  const char* home = SDL_getenv("HOME");
  if(home == NULL) return NULL;
  const char* tries[] = {"/.local/share/Steam", "/.steam/steam"};
  for(size_t i = 0; i < 2; i++) {
    snprintf(dir, sizeof(dir), "%s%s/userdata", home, tries[i]);
    struct stat st;
    if(stat(dir, &st) == 0 && S_ISDIR(st.st_mode)) {
      snprintf(dir, sizeof(dir), "%s%s", home, tries[i]);
      return dir;
    }
  }
  return NULL;
}

bool tg_steam_available(void) {
  // Not when started by Steam itself (already a shortcut there).
  if(SDL_getenv("SteamAppId") || SDL_getenv("SteamGameId")) return false;
  return steamDir() != NULL;
}

bool tg_steam_running(void) {
  DIR* proc = opendir("/proc");
  if(proc == NULL) return false;
  bool running = false;
  struct dirent* e;
  while(!running && (e = readdir(proc))) {
    if(e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    char path[300], comm[64] = "";
    snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
    FILE* f = fopen(path, "r");
    if(f == NULL) continue;
    if(fgets(comm, sizeof(comm), f)) running = strcmp(comm, "steam\n") == 0;
    fclose(f);
  }
  closedir(proc);
  return running;
}

bool tg_steam_add(const char* exe, const char* startDir, const char* artDir, char* why, size_t whySize) {
  const char* steam = steamDir();
  if(steam == NULL) {
    snprintf(why, whySize, "Steam isn't installed.");
    return false;
  }
  char userdata[1100];
  snprintf(userdata, sizeof(userdata), "%s/userdata", steam);
  DIR* dir = opendir(userdata);
  if(dir == NULL) {
    snprintf(why, whySize, "Steam has no account here yet.");
    return false;
  }
  int added = 0;
  why[0] = 0;
  struct dirent* e;
  while((e = readdir(dir))) {
    // Each account (a number; 0 is the logged-out one).
    if(e->d_name[0] < '1' || e->d_name[0] > '9') continue;
    char config[1400];
    snprintf(config, sizeof(config), "%s/%s/config", userdata, e->d_name);
    struct stat st;
    if(stat(config, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
    if(addTo(config, exe, startDir, artDir, why, whySize)) added++;
  }
  closedir(dir);
  if(added == 0 && why[0] == 0) snprintf(why, whySize, "Steam has no account here yet.");
  return added > 0;
}

#endif
