// The players' championships (Top Gear 2, Mega Drive) are saved machines: an update must go on
// reading the files of the versions before it. The numbers here are of those files, as 1.0.0 to
// 1.0.4 wrote them on 64-bit devices; they are not to follow the structs.
//
//   md_save_test <Top Gear 2 (Mega Drive)>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_tg2.h"

enum {
  FILE_SIZE = 157376,
  RAM_AT = 16,          // the 68000's memory
  MACHINE = 147424,     // the machine's part of the file
  REST = FILE_SIZE - MACHINE,
  TEST_SIZE = FILE_SIZE + 24,   // the test versions of 1.1.0
};

static int failed;

static void check(bool ok, const char* what, long a, long b) {
  printf("  %s %s (%ld, %ld)\n", ok ? "ok  " : "FAIL", what, a, b);
  if(!ok) failed = 1;
}

static void run(MdTg2* g, long i) {
  md_tg2_set_buttons(g, i % 120 < 8 ? MD_START : i > 1500 ? MD_B : 0);
  md_tg2_run_frame(g);
}

// The machine the file gives goes on as the one that was saved.
static void loads(const uint8_t* rom, size_t size, const uint8_t* file, int n, const uint8_t* ram, const uint8_t* later, const char* what) {
  MdTg2* g = md_tg2_create(rom, size);
  md_tg2_set_wide(g, 64);
  bool ok = md_tg2_load_state(g, file, n);
  check(ok, what, n, 0);
  if(ok) {
    check(memcmp(md_tg2_ram(g), ram, 0x10000) == 0, "  the same memory", 0, 0);
    for(long i = 2000; i < 2300; i++) run(g, i);
    check(memcmp(md_tg2_ram(g), later, 0x10000) == 0, "  the same game 300 frames on", 0, 0);
    int again = md_tg2_save_state(g, NULL);
    check(again == FILE_SIZE, "  saved again in the same format", again, FILE_SIZE);
  }
  md_tg2_free(g);
}

int main(int argc, char** argv) {
  if(argc < 2 || argv[1][0] == 0) { printf("no ROM given\n"); return 77; }
  if(sizeof(void*) != 8) return 77;
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { perror(argv[1]); return 1; }
  static uint8_t rom[0x400000], file[FILE_SIZE], other[TEST_SIZE], ram[0x10000], later[0x10000];
  size_t size = fread(rom, 1, sizeof rom, f);
  fclose(f);

  MdTg2* a = md_tg2_create(rom, size);
  md_tg2_set_wide(a, 64);
  for(long i = 0; i < 2000; i++) run(a, i);
  int n = md_tg2_save_state(a, NULL);
  check(n == FILE_SIZE, "the file's size", n, FILE_SIZE);
  if(n != FILE_SIZE) return 1;
  md_tg2_save_state(a, file);
  memcpy(ram, md_tg2_ram(a), sizeof ram);
  check(memcmp(file + RAM_AT, ram, sizeof ram) == 0, "the memory's place in it", RAM_AT, 0);
  for(long i = 2000; i < 2300; i++) run(a, i);
  memcpy(later, md_tg2_ram(a), sizeof later);
  md_tg2_free(a);

  loads(rom, size, file, n, ram, later, "1.0's file");
  // The test versions': 20 bytes before the three flags, and 4 after them. `flags` is found from
  // the end of the machine, whose size it doesn't change.
  size_t flags = offsetof(Md, wide.extraCount) + 4;
  memset(other, 0xA5, sizeof other);
  memcpy(other, file, flags);
  memcpy(other + flags + 20, file + flags, 4);
  memcpy(other + flags + 28, file + flags + 4, FILE_SIZE - flags - 4);
  loads(rom, size, other, TEST_SIZE, ram, later, "the 1.1.0 tests' file");
  MdTg2* g = md_tg2_create(rom, size);
  check(!md_tg2_load_state(g, file, FILE_SIZE - 1), "a cut file is refused", FILE_SIZE - 1, 0);
  md_tg2_free(g);
  return failed;
}
