// A race for two of the Mega Drive Top Gear 2 over the network (netplay.h), as the app runs it.
//
//   md_net_test <rom>
//
// Two copies in two processes, one for each player, swap their buttons through the loopback
// address: from power-on, through the menus, into a race where both drive, with the stick and
// the triggers part-way for some of it. The two screens differ (one wide and at full height),
// the rest is as the host has it; the second time each shows only its own player's view, player
// 2's with the other's in a small window. Their RAM is compared every frame at the end, and by the
// network's own checksums on the way. The third time the race goes at the console's pace, drawn
// with pictures in between (the high frame rate).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "md/md.h"
#include "md/md_tg2.h"
#include "netplay.h"

enum { kFrames = 6000, kPort = 47931, kGame = 3, kDrive = 3500 };

static uint8_t rom[0x200000];
static size_t romSize;

// Bits 0..15: MD_*; 16..23 the stick, 24..29 the accelerator.
static uint32_t buttonsAt(int player, long frame) {
  static const struct { long frame; int players; uint16_t button; } press[] = {
    {1700, 1, MD_START}, {1800, 1, MD_START},  // 1P GAME becomes 2P GAME
    {1840, 1, MD_DOWN}, {1870, 1, MD_DOWN}, {1900, 1, MD_DOWN}, {1930, 1, MD_DOWN}, {1960, 1, MD_START},
    {2150, 3, MD_START}, {2350, 3, MD_START}, {2550, 3, MD_START}, {2750, 3, MD_START},
  };
  uint32_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if((press[i].players & player) && frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame < kDrive) return b;
  b |= MD_B;
  long t = (frame + 77 * player) % 400;
  if(t < 60) b |= MD_LEFT;
  else if(t >= 200 && t < 270) b |= MD_RIGHT;
  if(frame >= 4500) b |= 150u << 16 | (player == 1 ? 40u : 50u) << 24;
  return b;
}

static void set(MdTg2* g, int player, uint32_t b) {
  md_tg2_set_player_buttons(g, player, (uint16_t) b);
  md_tg2_set_player_analog(g, player, (int) (b >> 16 & 0xFF), (int) (b >> 24), 0);
}

static uint32_t hashOf(const MdTg2* g) {
  const uint8_t* ram = md_tg2_ram(g);
  uint32_t h = 2166136261u;
  for(int i = 0; i < 0x10000; i++) h = (h ^ ram[i]) * 16777619u;
  return h;
}

// One copy of the game, as this player; a hash for every frame and where the cars end to out.
// smooth: 0 off, 1 on (in a race for two the 68000 runs twice as fast), 2 on at the console's
// pace with pictures in between (md_tg2_set_two_paced).
static int play(int player, int smooth, int out) {
  MdTg2* g = md_tg2_create(rom, romSize);
  if(g == NULL) return 1;
  md_tg2_set_smooth(g, smooth != 0);
  md_tg2_set_two_paced(g, smooth == 2);
  md_tg2_set_portuguese(g, smooth != 0);
  if(player == 2) {
    md_tg2_set_wide(g, 43);
    md_tg2_set_full_height(g, true);
  }
  bool solo = smooth != 0;
  if(solo) md_tg2_set_solo(g, player, player == 2);
  bool ok = player == 1 ? net_host(kPort, kGame, "") : net_join("127.0.0.1", kPort, kGame);
  static uint32_t hashes[kFrames + 2];
  static int16_t sound[800 * 2];
  int waits = 0;
  for(uint32_t f = 0; ok && f < kFrames; ) {
    NetState s = net_poll();
    if(s == NET_FAILED || waits > 200000) { ok = false; break; }
    if(s == NET_PLAYING)
      for(uint32_t k = f; k <= f + kNetDelay; k++)
        if(!net_have_local(k)) net_set_local(k, k < kNetDelay ? 0 : buttonsAt(player, k));
    if(!net_ready(f)) { waits++; usleep(100); continue; }
    waits = 0;
    set(g, player, net_local(f));
    set(g, 3 - player, net_remote(f));
    md_tg2_run_frame(g);
    md_tg2_get_samples(g, sound, 800, 48000);
    if(smooth == 2) md_tg2_between(g, 0.5);   // only drawn: nothing of the game changes
    // The menu for two has a black backdrop (a scroll value once ended up as its colour).
    const MdVdp* v = &md_tg2_md(g)->vdp;
    if(f >= 2012 && f < 2140 && (v->cram[0] | v->cram[1])) { fprintf(stderr, "player %d: a coloured backdrop at %u\n", player, f); return 1; }
    // One view: lit from top to bottom, and the small window's picture only where it was asked for.
    if(solo && f == 3000) {
      int w = 0, dark = 0, lit = 0;
      const uint32_t* p = md_tg2_wide_pixels(g, &w);
      const uint32_t* inset = md_tg2_inset_pixels(g);
      for(int y = 0; p && y < 224; y++) dark += (p[y * w + w / 4] & 0xFFFFFF) == 0;
      for(int i = 0; inset && i < 256 * 104; i++) lit += (inset[i] & 0xFFFFFF) != 0;
      if(p == NULL || dark > 60 || (inset != NULL) != (player == 2) || (inset && lit < 256 * 104 / 2)) {
        fprintf(stderr, "player %d's own view isn't whole (%d dark, window %d)\n", player, dark, lit);
        return 1;
      }
    }
    // At full height player 2's picture has no black bands around the two views.
    if(player == 2 && f == 3000) {
      int w = 0;
      const uint32_t* p = md_tg2_wide_pixels(g, &w);
      static const int kRows[4] = {0, 109, 112, 223};
      for(int k = 0; k < 4; k++) {
        int lit = 0;
        for(int x = 0; p && x < w; x++) lit += (p[kRows[k] * w + x] & 0xFFFFFF) != 0;
        if(lit < w / 2) { fprintf(stderr, "a black band on row %d\n", kRows[k]); return 1; }
      }
    }
    hashes[f++] = hashOf(g);
    if(f % kNetHashEvery == 0) net_hash(f, hashes[f - 1]);
  }
  if(!ok) fprintf(stderr, "player %d: %s\n", player, net_message());
  // The other one may still want the last buttons.
  for(int i = 0; ok && i < 300; i++) { net_poll(); usleep(1000); }
  net_close();
  const uint8_t* r = md_tg2_ram(g);
  hashes[kFrames] = (uint32_t) (r[0x18CA] << 8 | r[0x18CB]);
  hashes[kFrames + 1] = (uint32_t) (r[0x1D22] << 8 | r[0x1D23]) | (uint32_t) (r[0x189F] != 0) << 16;
  for(size_t n = 0; n < sizeof hashes; ) {
    ssize_t w = write(out, (const uint8_t*) hashes + n, sizeof hashes - n);
    if(w <= 0) return 1;
    n += (size_t) w;
  }
  return ok ? 0 : 1;
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == '\0') { printf("no ROM given: skipped\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  romSize = fread(rom, 1, sizeof rom, f);
  fclose(f);
  int failed = 0;
  for(int smooth = 0; smooth < 3; smooth++) {
    int fd[2][2];
    pid_t pid[2];
    fflush(stdout);
    for(int p = 0; p < 2; p++) {
      if(pipe(fd[p]) != 0) return 1;
      pid[p] = fork();
      if(pid[p] == 0) _exit(play(p + 1, smooth, fd[p][1]));
      close(fd[p][1]);
    }
    static uint32_t h[2][kFrames + 2];
    for(int p = 0; p < 2; p++) {
      size_t n = 0;
      ssize_t r;
      while(n < sizeof h[p] && (r = read(fd[p][0], (uint8_t*) h[p] + n, sizeof h[p] - n)) > 0) n += (size_t) r;
      int status = 1;
      waitpid(pid[p], &status, 0);
      if(status != 0 || n != sizeof h[p]) { printf("FAIL player %d's copy stopped\n", p + 1); failed = 1; }
      close(fd[p][0]);
    }
    long first = -1;
    for(long i = 0; i < kFrames && first < 0; i++) if(h[0][i] != h[1][i]) first = i;
    uint32_t car1 = h[0][kFrames], car2 = h[0][kFrames + 1] & 0xFFFF;
    bool two = h[0][kFrames + 1] >> 16;
    printf("%s smooth %d: the same game in both, frame by frame (first apart: %ld)\n", first < 0 ? "ok  " : "FAIL", smooth, first);
    printf("%s smooth %d: a race for two, both on their way (%u, %u)\n", two && car1 > 150 && car2 > 150 ? "ok  " : "FAIL", smooth, car1, car2);
    if(first >= 0 || !two || car1 <= 150 || car2 <= 150) failed = 1;
  }
  return failed;
}
