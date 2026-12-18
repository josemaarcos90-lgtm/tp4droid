// Runs the Mega Drive Top Gear 2 with its translated routines (md_lockstep.h) and reports how
// each one did.
//
//   md_lockstep --rom <file> [--port off|verify|native] [--frames N]
//               [--state start.state --input input.txt] [--options] [--check-unchanged] [--counts]
//
// Without --state, the race script from the briefing (the first race from power-on, B held
// from frame 3480). With --state and --input, an app's crash report: its saved machine and
// both players' buttons and analog levels by frame. --options: also its smooth motion and high
// frame rate, as the app had them (with both, a race for two runs at the console's pace and is
// drawn: md_tg2_set_two_paced; one player's then runs natively, unchecked). --check-unchanged runs the same frames again
// with the port off and fails if the machine ends any different (verify mode must not change
// the game). --counts: how many 68000 instructions still ran emulated per frame.
// Exit status: 1 on any mismatch (or a changed game), 0 otherwise.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/md.h"
#include "md/md_lockstep.h"
#include "md/md_tg2.h"

static uint16_t scriptAt(long frame) {
  static const struct { long frame; uint16_t button; } press[] = {
    {1700, MD_START}, {1800, MD_DOWN}, {1830, MD_DOWN}, {1860, MD_DOWN}, {1890, MD_DOWN},
    {1920, MD_START}, {2100, MD_START}, {2700, MD_START}, {3000, MD_START},
  };
  uint16_t b = 0;
  for(size_t i = 0; i < sizeof press / sizeof press[0]; i++)
    if(frame >= press[i].frame && frame < press[i].frame + 6) b |= press[i].button;
  if(frame >= 3480) b |= MD_B;
  return b;
}

// A crash report's input.txt: "frame player BUTTON+BUTTON+S12+T40..." with the app's names, for
// both players, and "frame smooth on|off" and "frame highfps on|off" (the race for two's pace,
// md_tg2_set_two_paced).
enum { kMaxInput = 65536 };
static long inputFrame[kMaxInput];
static uint8_t inputPlayer[kMaxInput];
static uint16_t inputButtons[kMaxInput];
static int inputLevels[kMaxInput][3];  // steer, gas, brake (S, T, K)
static int inputCount;
static long optionFrame[1024];
static uint8_t optionKind[1024], optionOn[1024];   // kind 0 smooth, 1 high frame rate
static int optionCount;
static bool useOptions;   // --options

static void loadInput(const char* path) {
  FILE* f = fopen(path, "r");
  if(f == NULL) { perror(path); exit(2); }
  char line[256];
  while(fgets(line, sizeof line, f) && inputCount < kMaxInput) {
    long fr; int player; char names[200], word[16], value[16];
    if(sscanf(line, "%ld %15s %15s", &fr, word, value) == 3 && (!strcmp(word, "smooth") || !strcmp(word, "highfps"))) {
      if(optionCount < 1024) {
        optionFrame[optionCount] = fr;
        optionKind[optionCount] = !strcmp(word, "highfps");
        optionOn[optionCount++] = !strcmp(value, "on");
      }
      continue;
    }
    if(sscanf(line, "%ld %d %199s", &fr, &player, names) != 3 || (player != 1 && player != 2)) continue;
    uint16_t m = 0;
    int lv[3] = {0, 0, 0};
    for(char* t = strtok(names, "+"); t; t = strtok(NULL, "+")) {
      if((t[0] == 'S' || t[0] == 'T' || t[0] == 'K') && t[1] >= '0' && t[1] <= '9') {
        lv[t[0] == 'S' ? 0 : t[0] == 'T' ? 1 : 2] = atoi(t + 1);
        continue;
      }
      if(!strcmp(t, "UP")) m |= MD_UP; else if(!strcmp(t, "DOWN")) m |= MD_DOWN;
      else if(!strcmp(t, "LEFT")) m |= MD_LEFT; else if(!strcmp(t, "RIGHT")) m |= MD_RIGHT;
      else if(!strcmp(t, "Y")) m |= MD_A; else if(!strcmp(t, "B")) m |= MD_B;
      else if(!strcmp(t, "A")) m |= MD_C; else if(!strcmp(t, "START")) m |= MD_START;
    }
    memcpy(inputLevels[inputCount], lv, sizeof lv);
    inputPlayer[inputCount] = (uint8_t) player;
    inputFrame[inputCount] = fr;
    inputButtons[inputCount++] = m;
  }
  fclose(f);
}

static uint8_t* readFile(const char* path, size_t* size) {
  FILE* f = fopen(path, "rb");
  if(f == NULL) { perror(path); return NULL; }
  fseek(f, 0, SEEK_END);
  *size = (size_t) ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* data = malloc(*size ? *size : 1);
  if(data == NULL || fread(data, 1, *size, f) != *size) { fclose(f); free(data); return NULL; }
  fclose(f);
  return data;
}

static uint64_t hashBytes(uint64_t h, const void* p, size_t n) {
  const uint8_t* b = p;
  for(size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; }
  return h;
}

static uint64_t machineHash(const Md* md) {
  uint64_t h = 0xCBF29CE484222325ull;
  h = hashBytes(h, md->ram, sizeof md->ram);
  h = hashBytes(h, md->vdp.vram, sizeof md->vdp.vram);
  h = hashBytes(h, md->vdp.cram, sizeof md->vdp.cram);
  h = hashBytes(h, md->vdp.vsram, sizeof md->vdp.vsram);
  h = hashBytes(h, md->cpu.d, sizeof md->cpu.d);
  h = hashBytes(h, md->cpu.a, sizeof md->cpu.a);
  h = hashBytes(h, &md->cpu.pc, sizeof md->cpu.pc);
  return h;
}

typedef struct {
  const uint8_t* rom;
  size_t romSize;
  const uint8_t* state;
  size_t stateSize;
  long frames;
  bool counts;
} Run;

// Runs the frames with the port in `mode`; returns the machine's hash at the end, or 0 if it
// couldn't start. `ls` is kept for the report (NULL with the port off).
static uint64_t run(const Run* r, MdPortMode mode, MdLockstep** lsOut) {
  MdTg2* g = md_tg2_create(r->rom, r->romSize);
  if(g == NULL) { fprintf(stderr, "not the Mega Drive Top Gear 2 (USA)\n"); return 0; }
  MdLockstep* ls = mode == MD_PORT_OFF ? NULL : md_lockstep_create(mode);
  if(r->state && !md_tg2_load_state(g, r->state, (int) r->stateSize)) {
    fprintf(stderr, "cannot load the state\n");
    md_tg2_free(g);
    return 0;
  }
  md_tg2_set_port(g, ls);
  int16_t sound[2048 * 2];
  unsigned long emulatedAll = 0, coveredAll = 0, raceFrames = 0;
  long lastRace = -1000;
  for(long frame = 0; frame < r->frames; frame++) {
    uint16_t b;
    if(inputCount) {
      uint16_t b2 = 0;
      int lv[2][3] = {{0, 0, 0}, {0, 0, 0}};
      b = 0;
      for(int k = 0; k < inputCount && inputFrame[k] <= frame; k++) {
        int p = inputPlayer[k] - 1;
        if(p == 0) b = inputButtons[k]; else b2 = inputButtons[k];
        memcpy(lv[p], inputLevels[k], sizeof lv[p]);
      }
      md_tg2_set_analog(g, lv[0][0], lv[0][1], lv[0][2]);
      md_tg2_set_player_buttons(g, 2, b2);
      md_tg2_set_player_analog(g, 2, lv[1][0], lv[1][1], lv[1][2]);
      bool on[2] = {false, false};
      for(int k = 0; k < optionCount && optionFrame[k] <= frame; k++) on[optionKind[k]] = optionOn[k];
      if(useOptions) {
        md_tg2_set_smooth(g, on[0]);
        md_tg2_set_two_paced(g, on[0] && on[1]);
      }
    } else {
      b = r->state ? 0 : scriptAt(frame);
    }
    md_tg2_set_buttons(g, b);
    uint32_t before = md_tg2_race_updates(g);
    md_tg2_run_frame(g);
    md_tg2_get_samples(g, sound, 800, 48000);
    if(ls && r->counts) {
      unsigned long emulated, translated, covered;
      md_lockstep_take_counts(ls, &emulated, &translated, &covered);
      // A frame of a race: the object loop ran in it or a few frames before (a picture takes
      // the game about three frames to build, and the loop comes near its end).
      if(md_tg2_race_updates(g) != before) lastRace = frame;
      if(frame - lastRace <= 4) { emulatedAll += emulated; coveredAll += covered; raceFrames++; }
    }
  }
  if(ls && r->counts && raceFrames) {
    printf("race frames %lu, 68000 instructions run per race frame %lu (wait loops left out)\n", raceFrames,
      emulatedAll / raceFrames);
    if(mode == MD_PORT_VERIFY)
      printf("in C: %lu per race frame, %.1f%% of the race's work\n", coveredAll / raceFrames,
        emulatedAll ? 100.0 * (double) coveredAll / (double) emulatedAll : 0.0);
  }
  uint64_t h = machineHash(md_tg2_md(g));
  md_tg2_free(g);
  *lsOut = ls;
  return h;
}

int main(int argc, char** argv) {
  const char* romPath = NULL;
  const char* statePath = NULL;
  const char* inputPath = NULL;
  Run r = { .frames = 4200 };
  MdPortMode mode = MD_PORT_VERIFY;
  bool checkUnchanged = false;
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(!strcmp(argv[i], "--rom") && next) romPath = argv[++i];
    else if(!strcmp(argv[i], "--state") && next) statePath = argv[++i];
    else if(!strcmp(argv[i], "--input") && next) inputPath = argv[++i];
    else if(!strcmp(argv[i], "--frames") && next) r.frames = strtol(argv[++i], NULL, 10);
    else if(!strcmp(argv[i], "--port") && next) {
      const char* m = argv[++i];
      mode = !strcmp(m, "off") ? MD_PORT_OFF : !strcmp(m, "native") ? MD_PORT_NATIVE : MD_PORT_VERIFY;
    } else if(!strcmp(argv[i], "--check-unchanged")) checkUnchanged = true;
    else if(!strcmp(argv[i], "--options")) useOptions = true;
    else if(!strcmp(argv[i], "--counts")) r.counts = true;
    else { fprintf(stderr, "bad argument %s\n", argv[i]); return 2; }
  }
  if(romPath == NULL) { fprintf(stderr, "usage: md_lockstep --rom <file> [--port verify] [--frames N]\n"); return 2; }
  uint8_t* rom = readFile(romPath, &r.romSize);
  if(rom == NULL) return 2;
  r.rom = rom;
  uint8_t* state = NULL;
  if(statePath) {
    state = readFile(statePath, &r.stateSize);
    if(state == NULL) return 2;
    r.state = state;
  }
  if(inputPath) loadInput(inputPath);

  MdLockstep* ls = NULL;
  uint64_t h = run(&r, mode, &ls);
  if(h == 0) return 2;
  printf("machine hash %016llx after %ld frames\n", (unsigned long long) h, r.frames);
  int status = 0;
  if(ls) {
    if(md_lockstep_report(ls, stdout) > 0) status = 1;
    md_lockstep_destroy(ls);
  }
  if(checkUnchanged) {
    MdLockstep* none = NULL;
    uint64_t ref = run(&r, MD_PORT_OFF, &none);
    if(ref != h) {
      printf("the game changed: %016llx with the port off\n", (unsigned long long) ref);
      status = 1;
    } else {
      printf("same machine as with the port off\n");
    }
  }
  free(state);
  free(rom);
  return status;
}
