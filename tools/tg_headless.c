// Runs the game without a window, for tests and investigation.
//
//   tg_headless --rom <file> [--frames N] [--input script.txt]
//               [--screenshot out.ppm] [--shots-every N --shots-dir DIR [--shots-from F]]
//               [--expect-wram HEX] [--expect-frame HEX] [--coverage FILE] [--dump-wram FILE]
//               [--trace-frame N [--trace-count K] --trace-out FILE] [--port off|verify|native]
//               [--frame-hashes FILE] [--race-frames N] [--ghosts FILE] [--best-times FILE]
//               [--interp-steps K]
//
// Prints the SHA-256 of work RAM and of the final frame so runs can be compared.
// With --expect-*, exits non-zero when a hash differs (used by the regression tests).
// With --coverage, adds this run's code/data coverage to FILE (created if missing).
// With --port verify, every call to a translated routine is checked against the original
// (see src/lockstep.h); any mismatch makes the run fail.
// With --frame-hashes, writes a 64-bit hash of every frame's picture, one line per frame,
// for comparing runs whose timing differs (tools/shift_compare.py).
// --race-frames sets the video frames per race update when the race loop runs in C
// (native mode); the default is 3, the original's pace without its slowdown.
// --interp-steps turns on high frame rate and, with --shots-every, also writes each shot's
// in-between pictures from the frame before (frameNNNNNN_k.ppm, k of K of the way).
// --auto-save turns on Top Gear 2's auto-save and prints the password it keeps; --password2
// gives it a kept password to start with.
// --best-times turns on the course preview's own best times, loaded from FILE and saved back when
// a better race is driven.
// --ghosts loads ghost-car races from FILE and saves them back if a better race is driven.
// --state-out writes the whole machine at the end, as the app saves Top Gear 3000's
// championship (to load again with --resume).

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coverage.h"
#include "game.h"
#include "port/port.h"
#include "ppu.h"
#include "input_script.h"
#include "rom.h"
#include "sha256.h"

static TgGame* g_game;

static void writePpm(const char* path, const uint8_t* xrgb) {
  // Writes the visible 256x224 picture (every other pixel of the 512x448 area), or the
  // wide picture in widescreen.
  const uint32_t* wide = tg_game_wide_pixels(g_game);
  int w = 256 + 2 * tg_game_wide_margin(g_game);
  FILE* f = fopen(path, "wb");
  if(f == NULL) {
    fprintf(stderr, "cannot write %s\n", path);
    return;
  }
  if(wide) {
    fprintf(f, "P6\n%d 224\n255\n", w);
    for(int i = 0; i < w * 224; i++) {
      uint8_t rgb[3] = {(uint8_t) (wide[i] >> 16), (uint8_t) (wide[i] >> 8), (uint8_t) wide[i]};
      fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return;
  }
  fprintf(f, "P6\n256 224\n255\n");
  for(int y = 0; y < 224; y++) {
    for(int x = 0; x < 256; x++) {
      const uint8_t* p = xrgb + ((16 + y * 2) * TG_FB_WIDTH + x * 2) * 4;
      uint8_t rgb[3] = {p[2], p[1], p[0]};
      fwrite(rgb, 1, 3, f);
    }
  }
  fclose(f);
}

// Prints the hash; returns false if expected is set and differs.
static bool checkHash(const char* label, const uint8_t* data, size_t len, const char* expected) {
  uint8_t d[32];
  char hex[65];
  tg_sha256(data, len, d);
  for(int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", d[i]);
  bool ok = expected == NULL || strcmp(hex, expected) == 0;
  printf("%s %s%s\n", label, hex, ok ? "" : "  MISMATCH");
  if(!ok) printf("%s expected %s\n", label, expected);
  return ok;
}

int main(int argc, char** argv) {
  const char* romPath = NULL;
  const char* dspPath = NULL;  // DSP-4 firmware, for Top Gear 3000
  const char* inputPath = NULL;
  const char* screenshot = NULL;
  const char* shotsDir = NULL;
  const char* expectWram = NULL;
  const char* expectFrame = NULL;
  const char* coveragePath = NULL;
  const char* dumpWram = NULL;
  const char* stateOut = NULL;
  long watchWord = -1;  // print this WRAM word once a second
  const char* frameHashes = NULL;
  const char* ghostsPath = NULL;
  const char* bestPath = NULL;
  int interpSteps = 0;
  const char* traceOut = NULL;
  long traceFrame = -1;
  long traceCount = 1;
  FILE* trace = NULL;
  long frames = 600;
  long shotsEvery = 0;
  long shotsFrom = 0;
  const char* dumpPpu = NULL;
  const char* checkpointOut = NULL;  // each championship checkpoint, as it is made
  const char* resumePath = NULL;
  TgPortMode portMode = TG_PORT_OFF;
  long nativeFrom = -1;  // switch to the C code from this frame (to look at enhancements in a recording made with the original)
  for(int i = 1; i < argc; i++) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if(strcmp(argv[i], "--rom") == 0 && next) romPath = argv[++i];
    else if(strcmp(argv[i], "--frames") == 0 && next) frames = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--input") == 0 && next) inputPath = argv[++i];
    else if(strcmp(argv[i], "--screenshot") == 0 && next) screenshot = argv[++i];
    else if(strcmp(argv[i], "--shots-every") == 0 && next) shotsEvery = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--shots-dir") == 0 && next) shotsDir = argv[++i];
    else if(strcmp(argv[i], "--dump-ppu") == 0 && next) dumpPpu = argv[++i];
    else if(strcmp(argv[i], "--shots-from") == 0 && next) shotsFrom = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--expect-wram") == 0 && next) expectWram = argv[++i];
    else if(strcmp(argv[i], "--expect-frame") == 0 && next) expectFrame = argv[++i];
    else if(strcmp(argv[i], "--coverage") == 0 && next) coveragePath = argv[++i];
    else if(strcmp(argv[i], "--dump-wram") == 0 && next) dumpWram = argv[++i];
    else if(strcmp(argv[i], "--state-out") == 0 && next) stateOut = argv[++i];
    else if(strcmp(argv[i], "--watch-word") == 0 && next) watchWord = strtol(argv[++i], NULL, 16);
    else if(strcmp(argv[i], "--frame-hashes") == 0 && next) frameHashes = argv[++i];
    else if(strcmp(argv[i], "--ghosts") == 0 && next) ghostsPath = argv[++i];
    else if(strcmp(argv[i], "--best-times") == 0 && next) bestPath = argv[++i];
    else if(strcmp(argv[i], "--auto-save") == 0) tg2_autosave = true;
    else if(strcmp(argv[i], "--password2") == 0 && next) {  // the kept password, as 44 hex digits
      const char* hex = argv[++i];
      for(int k = 0; k < TG2_PASSWORD_LETTERS && hex[k * 2] && hex[k * 2 + 1]; k++) {
        char two[3] = {hex[k * 2], hex[k * 2 + 1], 0};
        tg2_saved_password[k] = (uint8_t) strtol(two, NULL, 16);
      }
    }
    else if(strcmp(argv[i], "--quick-title") == 0) tg_port_quick_title = true;
    else if(strcmp(argv[i], "--rival") == 0) tg_port_rival_star = true;
    else if(strcmp(argv[i], "--pit-map") == 0) tg_port_pit_map = true;
    else if(strcmp(argv[i], "--checkpoint-out") == 0 && next) checkpointOut = argv[++i];
    else if(strcmp(argv[i], "--resume") == 0 && next) resumePath = argv[++i];  // a championship checkpoint to carry on from
    else if(strcmp(argv[i], "--interp-steps") == 0 && next) interpSteps = (int) strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--dsp") == 0 && next) dspPath = argv[++i];
    else if(strcmp(argv[i], "--dsp-log") == 0 && next) {
      extern FILE* necdsp_wordlog;
      necdsp_wordlog = fopen(argv[++i], "w");
    }
    else if(strcmp(argv[i], "--race-frames") == 0 && next) tg_port_race_frames = (int) strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--trace-frame") == 0 && next) traceFrame = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--trace-out") == 0 && next) traceOut = argv[++i];
    else if(strcmp(argv[i], "--trace-count") == 0 && next) traceCount = strtol(argv[++i], NULL, 10);
    else if(strcmp(argv[i], "--port") == 0 && next && strcmp(next, "off") == 0) { portMode = TG_PORT_OFF; i++; }
    else if(strcmp(argv[i], "--port") == 0 && next && strcmp(next, "verify") == 0) { portMode = TG_PORT_VERIFY; i++; }
    else if(strcmp(argv[i], "--port") == 0 && next && strcmp(next, "native") == 0) { portMode = TG_PORT_NATIVE; i++; }
    else if(strcmp(argv[i], "--native-from") == 0 && next) { nativeFrom = atol(next); i++; }
    else {
      fprintf(stderr, "usage: %s --rom <file> [--frames N] [--input script] [--screenshot out.ppm] [--shots-every N --shots-dir DIR [--shots-from F]] [--expect-wram HEX] [--expect-frame HEX] [--coverage FILE] [--dump-wram FILE] [--watch-word HEX] [--trace-frame N [--trace-count K] --trace-out FILE] [--port off|verify|native] [--native-from F] [--frame-hashes FILE] [--race-frames N] [--ghosts FILE] [--interp-steps K]\n", argv[0]);
      return 2;
    }
  }
  if(romPath == NULL) {
    fprintf(stderr, "--rom is required\n");
    return 2;
  }

  TgRom rom;
  TgRomStatus status = tg_rom_load_any(romPath, &rom);
  if(status != TG_ROM_OK) {
    fprintf(stderr, "%s: %s\n", romPath, tg_rom_status_message(status));
    return 1;
  }
  TgInputScript script = {0};
  if(inputPath) {
    char error[256];
    if(!tg_input_script_load(inputPath, &script, error, sizeof(error))) {
      fprintf(stderr, "%s\n", error);
      return 1;
    }
  }

  TgGame* game = tg_game_create(&rom);

  g_game = game;
  if(dspPath != NULL) {
    static uint8_t fw[8192];
    FILE* f = fopen(dspPath, "rb");
    size_t n = f ? fread(fw, 1, sizeof(fw), f) : 0;
    if(f) fclose(f);
    if(game == NULL || !tg_game_set_dsp_firmware(game, fw, n)) {
      fprintf(stderr, "%s: not a DSP firmware file (8192 bytes)\n", dspPath);
      return 1;
    }
  }
  if(ghostsPath != NULL) tg_game_load_ghosts(game, ghostsPath);
  if(bestPath != NULL) {
    tg_game_load_best_times(game, bestPath);
    tg_game_set_best_times(game, true, 0);
  }
  if(interpSteps > 0) tg_game_set_interp(game, true);
  if(game == NULL) {
    fprintf(stderr, "failed to start game\n");
    return 1;
  }
  TgCoverage* coverage = NULL;
  if(coveragePath) {
    coverage = malloc(sizeof(TgCoverage));
    tg_coverage_load(coverage, coveragePath);
    tg_game_set_coverage(game, coverage);
  }
  tg_game_set_port_mode(game, portMode);
  if(resumePath) {
    // Top Gear and Top Gear 2: the menus' or season's block, for the power-on; Top Gear
    // 3000: the saved machine, loaded now.
    FILE* f = fopen(resumePath, "rb");
    static uint8_t data[1 << 21];
    size_t n = f ? fread(data, 1, sizeof(data), f) : 0;
    if(f) fclose(f);
    if(rom.game == TG_GAME_TOPGEAR3000) {
      if(!getenv("TG_RESUME_ON_RESET") && !tg_game_load_state(game, data, (int) n)) fprintf(stderr, "%s: not a saved state of this build\n", resumePath);
    } else if(n == (rom.game == TG_GAME_TOPGEAR2 ? TG2_CHECKPOINT_SIZE : TG_CHECKPOINT_SIZE)) {
      memcpy(tg_port_checkpoint, data, n);
      tg_port_resume = true;
    } else {
      fprintf(stderr, "%s: not a checkpoint for this game\n", resumePath);
    }
  }
  if(getenv("TG_MUSIC_KEEP")) tg_game_set_music_keep(game, true);  // the music-under-effects option
  if(getenv("TG_CAMERA")) tg_game_set_camera_smoothing(game, atoi(getenv("TG_CAMERA")) != 0);  // hills move the horizon gently
  // TG_SOLO=1 or 2: 2-player races show only that player's view ("1i", "2i": and the other's, small).
  // TG_NET=1: as in a network race (tg_port_net).
  if(getenv("TG_NET")) tg_port_net = true;
  if(getenv("TG_SOLO")) tg_game_set_solo_view(game, atoi(getenv("TG_SOLO")), strchr(getenv("TG_SOLO"), 'i') != NULL);
  if(getenv("TG_LANG")) tg_port_lang = (uint8_t) atoi(getenv("TG_LANG"));  // 1: the menus in Portuguese
  long langFrom = getenv("TG_LANG_FROM") ? strtol(getenv("TG_LANG_FROM"), NULL, 10) : -1;
  // TG_SERIAL=1: draw on one core (to compare with two).
  if(getenv("TG_SERIAL")) ppu_parallel = false;
  FILE* wav = getenv("TG_AUDIO") ? fopen(getenv("TG_AUDIO"), "wb") : NULL;  // raw 16-bit stereo, 534 samples a frame
  if(getenv("TG_MD_ROM")) {  // Top Gear 2 with the Mega Drive game's music (from that ROM)
    FILE* f = fopen(getenv("TG_MD_ROM"), "rb");
    static uint8_t md[0x400000];
    size_t n = f ? fread(md, 1, sizeof(md), f) : 0;
    if(f) fclose(f);
    if(!tg_game_set_md_music(game, md, n, 534 * 60)) fprintf(stderr, "no Mega Drive music from %s\n", getenv("TG_MD_ROM"));
  }
  int raceFrames = tg_port_race_frames;
  uint8_t* pixels = calloc(TG_FB_WIDTH * TG_FB_HEIGHT, 4);
  FILE* hashes = frameHashes ? fopen(frameHashes, "w") : NULL;
  for(long frame = 0; frame < frames; frame++) {
    tg_input_script_advance(&script, (uint32_t) frame);
    if(frame == nativeFrom) tg_game_set_port_mode(game, TG_PORT_NATIVE);
    if(script.resetPending) {
      tg_game_reset(game, false);
      script.resetPending = false;
      // TG_RESUME_ON_RESET=1: a reset carries on from --resume, as Continue championship does
      // in the app (Top Gear 3000: the saved machine over the one just reset).
      if(resumePath && getenv("TG_RESUME_ON_RESET") && rom.game == TG_GAME_TOPGEAR3000) {
        FILE* f = fopen(resumePath, "rb");
        static uint8_t again[1 << 21];
        size_t n = f ? fread(again, 1, sizeof(again), f) : 0;
        if(f) fclose(f);
        if(!tg_game_load_state(game, again, (int) n)) fprintf(stderr, "%s: not a saved state of this build\n", resumePath);
      }
    }
    for(int i = 0; i < script.pokeCount; i++) ((uint8_t*) tg_game_wram(game))[script.pokeAdr[i]] = script.pokeVal[i];
    script.pokeCount = 0;
    if(script.unlockPending) {
      uint8_t open[3] = {script.unlock & 15, (script.unlock >> 4) & 15, (script.unlock >> 8) & 15};
      tg_game_unlock(game, open);
      script.unlockPending = false;
    }
    if(langFrom >= 0 && frame >= langFrom) tg_port_lang = 1;  // TG_LANG_FROM: Portuguese from that frame on
    tg_port_race_frames = script.smooth ? 1 : raceFrames;
    if(script.fullview != tg_port_full_view) tg_game_set_full_view(game, script.fullview);
    tg_game_set_tall_road(game, script.tallRoad);
    tg_game_set_hud_layout(game, script.mapTop, script.speedBottom);
    if(script.wide != tg_port_wide_margin) tg_game_set_wide(game, script.wide);
    if(script.sideBySide != tg_port_side_by_side) tg_game_set_side_by_side(game, script.sideBySide);
    if(script.ghost != tg_port_ghost) tg_game_set_ghost(game, script.ghost);
    {
      // TG_AUTOSTEER=F (Top Gear 2, for measuring handling): from frame F, player 1 steers
      // to keep the car near the middle of the road (bang-bang with a dead band, looking at
      // the lateral position $0206:$0204 and its change).
      static int32_t lastLat;
      static uint16_t held;
      uint16_t pad = script.state[1];
      long every = getenv("TG_AUTOSTEER_HOLD") ? atol(getenv("TG_AUTOSTEER_HOLD")) : 1;
      if(getenv("TG_AUTOSTEER") && frame >= atol(getenv("TG_AUTOSTEER")) && frame % every) {
        pad = (uint16_t) ((pad & ~(TG_BTN_LEFT | TG_BTN_RIGHT)) | held);
      } else if(getenv("TG_AUTOSTEER") && frame >= atol(getenv("TG_AUTOSTEER"))) {
        const uint8_t* w = tg_game_wram(game);
        int32_t lat = (int32_t) ((uint32_t) (w[0x0206] | w[0x0207] << 8) << 16 | (w[0x0204] | w[0x0205] << 8));
        int32_t vel = (lat - lastLat) / (int32_t) every;
        lastLat = lat;
        int32_t aim = lat / 64 + vel / 2;  // in units of 1/1024 of the half road
        double band = getenv("TG_AUTOSTEER_BAND") ? atof(getenv("TG_AUTOSTEER_BAND")) : 0.1;
        pad &= (uint16_t) ~(TG_BTN_LEFT | TG_BTN_RIGHT);
        if(aim > (int32_t) (band * 1024)) pad |= getenv("TG_AUTOSTEER_FLIP") ? TG_BTN_RIGHT : TG_BTN_LEFT;
        else if(aim < -(int32_t) (band * 1024)) pad |= getenv("TG_AUTOSTEER_FLIP") ? TG_BTN_LEFT : TG_BTN_RIGHT;
        held = pad & (TG_BTN_LEFT | TG_BTN_RIGHT);
      }
      tg_game_set_input(game, 1, pad);
    }
    tg_game_set_input(game, 2, script.state[2]);
    if(frame == traceFrame && traceOut) {
      trace = fopen(traceOut, "w");
      tg_game_set_trace(game, trace);
    }
    if(trace) fprintf(trace, "# frame %ld\n", frame);
    if(getenv("TG_POKE")) {
      // TG_POKE=frame:addr:word,...: write WRAM words before those frames (for tests).
      for(const char* c = getenv("TG_POKE"); *c;) {
        char* end;
        long f = strtol(c, &end, 10), a = 0, v = 0;
        if(*end == ':') a = strtol(end + 1, &end, 16);
        if(*end == ':') v = strtol(end + 1, &end, 16);
        if(f == frame) {
          uint8_t* w = (uint8_t*) tg_game_wram(game);
          w[a & 0x1FFFF] = (uint8_t) v;
          w[(a + 1) & 0x1FFFF] = (uint8_t) (v >> 8);
        }
        if(*end != ',') break;
        c = end + 1;
      }
    }
    {
      // TG_DSP_FRAME=N: every byte to and from the DSP-4 in frame N, on stderr.
      extern int necdsp_trace;
      const char* t = getenv("TG_DSP_FRAME");
      if(t) necdsp_trace = frame == atol(t);
    }
    tg_game_run_frame(game);
    if(tg_port_checkpoint_fresh) {  // at the title (said once each time it is come back to)
      static long last = -1000;
      if(frame - last > 1) printf("frame %ld title\n", frame);
      last = frame;
      tg_port_checkpoint_fresh = false;
    }
    if(tg_port_checkpoint_over) {  // (every step of Top Gear 3000's ending text says so: once is enough)
      tg_port_checkpoint_over = false;
      static bool told;
      if(!told) printf("frame %ld championship over\n", frame);
      told = true;
    }
    if(tg_port_checkpoint_new) {
      tg_port_checkpoint_new = false;
      printf("frame %ld checkpoint (course %d)\n", frame, tg_port_checkpoint[6]);
      char name[1024];
      snprintf(name, sizeof(name), "%s.%ld", checkpointOut ? checkpointOut : "", frame);
      FILE* f = checkpointOut ? fopen(name, "wb") : NULL;
      if(f && rom.game == TG_GAME_TOPGEAR3000) {
        int size = tg_game_save_state(game, NULL);
        uint8_t* data = malloc((size_t) size);
        tg_game_save_state(game, data);
        fwrite(data, 1, (size_t) size, f);
        free(data);
      } else if(f) {
        fwrite(tg_port_checkpoint, 1, rom.game == TG_GAME_TOPGEAR2 ? TG2_CHECKPOINT_SIZE : TG_CHECKPOINT_SIZE, f);
      }
      if(f) fclose(f);
    }
    if(wav) { int16_t a[534 * 2]; tg_game_get_samples(game, a, 534); fwrite(a, 2, 534 * 2, wav); }
    if(getenv("TG_RUMBLE_DUMP")) {  // controller rumble, Top Gear 2 and 3000: each player's knocks, nitro bursts and skidding updates so far
      static FILE* out;
      static uint32_t was[6];
      uint32_t now[6] = {tg2_rumble_bump[0], tg2_rumble_bump[1], tg2_rumble_nitro[0], tg2_rumble_nitro[1], tg2_rumble_skid[0], tg2_rumble_skid[1]};
      if(out == NULL) out = fopen(getenv("TG_RUMBLE_DUMP"), "w");
      if(out && memcmp(was, now, sizeof was)) fprintf(out, "%ld %u %u %u %u %u %u\n", frame, now[0], now[1], now[2], now[3], now[4], now[5]);
      memcpy(was, now, sizeof was);
    }
    if(getenv("TG_REAR_DUMP")) {
      // Developer's aid (Top Gear): at each race update, the frame, the length of a lap, the
      // players' records and each car's id, distance and side, for studying the rear warning.
      static FILE* rear;
      static uint32_t last;
      if(rear == NULL) rear = fopen(getenv("TG_REAR_DUMP"), "w");
      extern uint32_t tg_port_race_irqs;
      if(rear && tg_port_race_irqs != last) {
        last = tg_port_race_irqs;
        const uint8_t* w = tg_game_wram(game);
        fprintf(rear, "%ld %d %d %d", frame, w[0x0200] | w[0x0201] << 8, w[0x0204] | w[0x0205] << 8, w[0x1FF6]);
        for(int k = 1; k <= 20; k++) {
          int a = 0x0200 + k * 0x12;
          fprintf(rear, " %d:%d:%d", w[a] & 0x1F, w[a + 7] | w[a + 8] << 8, (int16_t) (w[a + 2] | w[a + 3] << 8));
        }
        fputc('\n', rear);
      }
    }
    if(watchWord >= 0 && (getenv("TG_WATCH_ALL") || frame % 60 == 0)) {
      const uint8_t* w = tg_game_wram(game);
      printf("frame %ld word %04lX = %04X\n", frame, watchWord, w[watchWord & 0x1FFFF] | w[(watchWord + 1) & 0x1FFFF] << 8);
    }
    if(getenv("TG_WATCH") && frame % (getenv("TG_WATCH_EVERY") ? atol(getenv("TG_WATCH_EVERY")) : 60) == 0) {  // TG_WATCH=1ECE,FAD3: these WRAM words once a second (TG_WATCH_EVERY=n: every n frames)
      const uint8_t* w = tg_game_wram(game);
      printf("frame %ld", frame);
      for(const char* c = getenv("TG_WATCH"); *c;) {
        char* end;
        long a = strtol(c, &end, 16);
        if(end == c) break;
        printf(" %04lX=%04X", a, w[a & 0x1FFFF] | w[(a + 1) & 0x1FFFF] << 8);
        c = *end ? end + 1 : end;
      }
      printf("\n");
    }
    if(trace && frame == traceFrame + traceCount - 1) {
      tg_game_set_trace(game, NULL);
      fclose(trace);
      trace = NULL;
    }
    if(hashes) {
      tg_game_get_pixels(game, pixels);
      uint64_t h = 0xcbf29ce484222325ull;  // FNV-1a
      for(size_t j = 0; j < (size_t) TG_FB_WIDTH * TG_FB_HEIGHT * 4; j++) h = (h ^ pixels[j]) * 0x100000001b3ull;
      // The wide picture too (widescreen), and with --interp-steps the pictures between
      // frames: a check that drawing changes leave every picture as it was.
      for(int k = 0; k < (interpSteps > 0 ? interpSteps : 1); k++) {
        if(k > 0) {
          if(!tg_game_interp(game, (float) k / interpSteps)) break;
          tg_game_get_pixels(game, pixels);
          for(size_t j = 0; j < (size_t) TG_FB_WIDTH * TG_FB_HEIGHT * 4; j++) h = (h ^ pixels[j]) * 0x100000001b3ull;
        }
        const uint32_t* wide = tg_game_wide_pixels(game);
        if(wide) {
          size_t n = (size_t) (256 + 2 * tg_game_wide_margin(game)) * 224;
          for(size_t j = 0; j < n; j++) h = (h ^ wide[j]) * 0x100000001b3ull;
        }
      }
      fprintf(hashes, "%016llx\n", (unsigned long long) h);
    }
    // TG_INTERP_SCORE=K: the pictures a display K times the game's rate shows (t = 1/K .. 1,
    // from --shots-from on), each checked against the one before and the one after: a picture
    // that differs from both by far more than they differ from each other flashes. Prints
    // "flash FRAME K PIXELS" for those (TG_INTERP_SCORE_MIN pixels, 300 by default).
    if(getenv("TG_INTERP_SCORE") && interpSteps > 0 && frame + 1 >= shotsFrom) {
      static uint32_t* seq[3];
      static long seqFrame[3];
      static int seqK[3], have;
      int K = atoi(getenv("TG_INTERP_SCORE"));
      long least = getenv("TG_INTERP_SCORE_MIN") ? atol(getenv("TG_INTERP_SCORE_MIN")) : 300;
      size_t n = (size_t) TG_FB_WIDTH * TG_FB_HEIGHT;
      for(int k = 1; k <= K; k++) {
        tg_game_interp(game, (float) k / K);  // the frame itself when there is no picture before
        tg_game_get_pixels(game, pixels);
        if(seq[0] == NULL) for(int i = 0; i < 3; i++) seq[i] = malloc(n * 4);
        uint32_t* t = seq[0];
        seq[0] = seq[1], seq[1] = seq[2], seq[2] = t;
        seqFrame[0] = seqFrame[1], seqFrame[1] = seqFrame[2], seqFrame[2] = frame + 1;
        seqK[0] = seqK[1], seqK[1] = seqK[2], seqK[2] = k;
        memcpy(seq[2], pixels, n * 4);
        if(getenv("TG_INTERP_SCORE_DIR")) {
          char path[1024];
          snprintf(path, sizeof(path), "%s/frame%06ld_s%d.ppm", getenv("TG_INTERP_SCORE_DIR"), frame + 1, k);
          writePpm(path, pixels);
        }
        if(++have < 3) continue;
        long ab = 0, bc = 0, ac = 0;
        for(size_t j = 0; j < n; j++) {
          ab += seq[0][j] != seq[1][j];
          bc += seq[1][j] != seq[2][j];
          ac += seq[0][j] != seq[2][j];
        }
        long score = (ab < bc ? ab : bc) - ac;
        if(score >= least) printf("flash %ld %d %ld (ab %ld bc %ld ac %ld)\n", seqFrame[1], seqK[1], score, ab, bc, ac);
      }
    }
    if(shotsEvery > 0 && shotsDir && frame + 1 >= shotsFrom && (frame + 1) % shotsEvery == 0) {
      char path[1024];
      snprintf(path, sizeof(path), "%s/frame%06ld.ppm", shotsDir, frame + 1);
      tg_game_get_pixels(game, pixels);
      writePpm(path, pixels);
      const uint32_t* inset = tg_game_inset_pixels(game);
      if(inset) {
        snprintf(path, sizeof(path), "%s/frame%06ld_inset.ppm", shotsDir, frame + 1);
        FILE* f = fopen(path, "wb");
        if(f) {
          fprintf(f, "P6\n%d %d\n255\n", TG_INSET_W, TG_INSET_H);
          for(int j = 0; j < TG_INSET_W * TG_INSET_H; j++) {
            uint8_t rgb[3] = {(uint8_t) (inset[j] >> 16), (uint8_t) (inset[j] >> 8), (uint8_t) inset[j]};
            fwrite(rgb, 1, 3, f);
          }
          fclose(f);
        }
      }
      for(int k = 1; k < interpSteps; k++) {
        if(!tg_game_interp(game, getenv("TG_INTERP_T") ? (float) atof(getenv("TG_INTERP_T")) : (float) k / interpSteps)) break;
        snprintf(path, sizeof(path), "%s/frame%06ld_%d.ppm", shotsDir, frame + 1, k);
        tg_game_get_pixels(game, pixels);
        writePpm(path, pixels);
      }
    }
  }
  if(hashes) fclose(hashes);
  if(wav) fclose(wav);
  tg_game_get_pixels(game, pixels);
  if(screenshot) writePpm(screenshot, pixels);
  if(getenv("TG_PPU_DUMP")) tg_game_dump_lines(game, stdout);
  if(getenv("TG_OBJ_SPLIT")) {  // high frame rate: objects whose pieces were two objects apart (ppu_full.c)
    extern int ppu_objSplit;
    printf("obj split %d\n", ppu_objSplit);
  }
  if(dumpPpu) tg_game_dump_ppu(game, dumpPpu);
  if(getenv("TG_ARAM_DUMP")) {  // the sound chip's RAM at the end
    FILE* f = fopen(getenv("TG_ARAM_DUMP"), "wb");
    if(f) { fwrite(tg_game_aram(game), 1, 0x10000, f); fclose(f); }
  }
  if(dumpWram) {
    FILE* f = fopen(dumpWram, "wb");
    if(f == NULL || fwrite(tg_game_wram(game), 1, 0x20000, f) != 0x20000) fprintf(stderr, "cannot write %s\n", dumpWram);
    if(f) fclose(f);
  }
  if(stateOut) {
    int size = tg_game_save_state(game, NULL);
    uint8_t* data = size > 0 ? malloc((size_t) size) : NULL;
    FILE* f = data ? fopen(stateOut, "wb") : NULL;
    if(f) tg_game_save_state(game, data);
    if(f == NULL || fwrite(data, 1, (size_t) size, f) != (size_t) size) fprintf(stderr, "cannot write %s\n", stateOut);
    if(f) fclose(f);
    free(data);
  }

  printf("frames %ld\n", frames);
  bool ok = checkHash("wram", tg_game_wram(game), 0x20000, expectWram);
  ok &= checkHash("frame", pixels, (size_t) TG_FB_WIDTH * TG_FB_HEIGHT * 4, expectFrame);
  if(portMode != TG_PORT_OFF && tg_game_port_report(game, stdout) > 0) ok = false;

  if(coverage) {
    if(!tg_coverage_save(coverage, coveragePath)) {
      fprintf(stderr, "cannot write %s\n", coveragePath);
      ok = false;
    }
    free(coverage);
  }
  free(pixels);
  if(ghostsPath != NULL && tg_game_ghosts_changed(game)) tg_game_save_ghosts(game, ghostsPath);
  if(bestPath != NULL && tg_game_best_times_changed(game)) tg_game_save_best_times(game, bestPath);
  if(tg2_password_changed) {  // --auto-save: the Top Gear 2 password it kept
    printf("auto-save password:");
    for(int i = 0; i < TG2_PASSWORD_LETTERS; i++) printf(" %02x", tg2_saved_password[i]);
    printf("\n");
  }
  tg_game_destroy(game);
  tg_input_script_free(&script);
  tg_rom_free(&rom);
  return ok ? 0 : 1;
}
