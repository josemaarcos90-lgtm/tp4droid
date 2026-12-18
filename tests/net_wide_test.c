// Network races of the SNES games let each screen show its own width (src/main.c): the same
// race, run with two widescreen margins, has to be the same game.
//
//   net_wide_test <rom> <script> <frames> [margin margin [smooth [full view [side by side [solo]]]]]
//
// With solo 1, each shows only its own player's view, the second with the other's in a small
// window (tg_game_set_solo_view); that choice is each device's own too.
//
// Two copies in two processes play the recording, one for each margin. The checksum the two
// sides of a network race compare (tg_game_net_hash) has to match after every frame. Set
// TG_REPORT=1 to list the RAM that differs all the same.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "game.h"
#include "input_script.h"
#include "port/port.h"
#include "rom.h"

enum { kRam = 0x20000 };
typedef struct { uint32_t hash; uint8_t ram[kRam]; } Frame;  // the RAM left out: as zeros
static Frame a, b;
static bool report, seen[kRam];
static long firstAt[kRam];

static bool all(int fd, void* p, size_t size, bool out) {
  for(size_t n = 0; n < size; ) {
    ssize_t k = out ? write(fd, (char*) p + n, size - n) : read(fd, (char*) p + n, size - n);
    if(k <= 0) return false;
    n += (size_t) k;
  }
  return true;
}

typedef struct { int margin, smooth, full, side, solo; } Set;

static int play(const char* romPath, const char* inputPath, long frames, Set s, int out) {
  TgRom rom;
  TgInputScript script = {0};
  char error[256];
  if(tg_rom_load_any(romPath, &rom) != TG_ROM_OK || !tg_input_script_load(inputPath, &script, error, sizeof error)) return 1;
  TgGame* g = tg_game_create(&rom);
  if(g == NULL) return 1;
  tg_game_set_port_mode(g, TG_PORT_NATIVE);
  tg_port_net = true;
  static Frame f;
  bool raced = false;
  static int16_t sound[2048];
  static uint8_t pixels[TG_FB_WIDTH * TG_FB_HEIGHT * 4];
  for(long n = 0; n < frames; n++) {
    tg_input_script_advance(&script, (uint32_t) n);
    for(int i = 0; i < script.pokeCount; i++) ((uint8_t*) tg_game_wram(g))[script.pokeAdr[i]] = script.pokeVal[i];
    script.pokeCount = 0;
    tg_port_race_frames = s.smooth ? 1 : 3;
    if(s.full != tg_port_full_view) tg_game_set_full_view(g, s.full);
    if(s.margin != tg_port_wide_margin) tg_game_set_wide(g, s.margin);
    if(s.side != tg_port_side_by_side) tg_game_set_side_by_side(g, s.side);
    if(s.solo != tg_port_solo_view) tg_game_set_solo_view(g, s.solo, s.solo == 2);
    tg_game_set_input(g, 1, script.state[1]);
    tg_game_set_input(g, 2, script.state[2]);
    tg_game_run_frame(g);
    tg_game_get_pixels(g, pixels);
    tg_game_get_samples(g, sound, 534);
    raced = raced || tg_game_race_view(g) != 0;
    f.hash = tg_game_net_hash(g);
    memcpy(f.ram, tg_game_wram(g), kRam);
    for(uint32_t i = 0; i < 0x2000; i++) if(tg_game_net_drawing(g, i)) f.ram[i] = 0;
    if(!all(out, &f, sizeof f, true)) return 1;
  }
  // A recording that never gets to a race would prove nothing. (The original's own picture, as
  // margin 0 shows two views, isn't reported: the other copy tells.)
  if(s.margin == 0 && !s.solo) return 0;
  if(!raced) { printf("no race in %s\n", inputPath); fflush(stdout); }
  return raced ? 0 : 1;
}

int main(int argc, char** argv) {
  if(argc < 4 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
#define ARG(i, d) (argc > (i) ? atoi(argv[i]) : (d))
  long frames = strtol(argv[3], NULL, 10);
  Set sets[2] = {{ARG(4, 0), ARG(6, 1), ARG(7, 1), ARG(8, 0), ARG(9, 0) ? 1 : 0}, {ARG(5, 43), ARG(6, 1), ARG(7, 1), ARG(8, 0), ARG(9, 0) ? 2 : 0}};
  report = getenv("TG_REPORT") != NULL;
  int fd[2];
  for(int i = 0; i < 2; i++) {
    int p[2];
    if(pipe(p) != 0) return 1;
    if(fork() == 0) { close(p[0]); _exit(play(argv[1], argv[2], frames, sets[i], p[1])); }
    close(p[1]);
    fd[i] = p[0];
  }
  long apart = -1, n = 0;
  for(; n < frames; n++) {
    if(!all(fd[0], &a, sizeof a, false) || !all(fd[1], &b, sizeof b, false)) break;
    if(a.hash != b.hash && apart < 0) apart = n;
    if(report && memcmp(a.ram, b.ram, kRam) != 0)
      for(int i = 0; i < kRam; i++) if(a.ram[i] != b.ram[i] && !seen[i]) { seen[i] = true; firstAt[i] = n; }
  }
  close(fd[0]);
  close(fd[1]);
  int status;
  bool good = true;
  while(wait(&status) > 0) good = good && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  if(report)
    for(int i = 0; i < kRam; i++) if(seen[i]) {
      int e = i;
      long first = firstAt[i];
      for(int k = i; k < kRam && k <= e + 8; k++) if(seen[k]) { e = k; if(firstAt[k] < first) first = firstAt[k]; }
      printf("  %05X-%05X from frame %ld\n", i, e, first);
      i = e;
    }
  bool ok = n == frames && apart < 0 && good;
  printf("%s margins %d and %d, smooth %d, full %d, side by side %d, solo %d: the same game in both (%ld frames, first apart: %ld)\n",
         ok ? "ok  " : "FAIL", sets[0].margin, sets[1].margin, sets[0].smooth, sets[0].full, sets[0].side, sets[0].solo, n, apart);
  return ok ? 0 : 1;
}
