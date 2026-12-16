// Holds the DSP-4 done in C (third_party/lakesnes/dsp4.c) against the chip run from its
// firmware, on logs of what the game sent it (tg_headless --dsp dsp4.bin --dsp-log FILE).
// Every word the game reads has to match, and the chip's memory at each command.
//
//   cc -O2 -Ithird_party/lakesnes tools/dsp4_check.c third_party/lakesnes/necdsp.c \
//      third_party/lakesnes/dsp4.c -o dsp4_check
//   ./dsp4_check dsp4.bin attract.log first_race.log ...
//
// The firmware dump is yours and stays local.

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dsp4.h"
#include "necdsp.h"

// Runs the chip on to where it waits for the next transfer ("jump to itself while RQM"),
// however long its work takes; that's where ours stops too.
static void ready(NecDsp* n) {
  for(int i = 0; i < 100000; i++) {
    uint32_t w = n->programRom[n->pc & 0x7ff];
    bool atWait = w >> 22 == 2 && ((w >> 13) & 0x1ff) == 0x0be && ((w >> 2) & 0x7ff) == (n->pc & 0x7ff);
    if(atWait && (n->sr & 0x8000)) return;
    necdsp_runUntilReady(n, n->cycles, false);
  }
}

// Timing (--timing): after each transfer, how many instructions the chip took to be ready
// again (k1) and ran after that before waiting (k2), against ours. Each stretch of our code
// (resume point before and after) that gets it wrong is shown once, with what the chip ran.
extern uint64_t necdsp_steps, necdsp_rqmStep;
extern uint16_t* necdsp_pcLog;
extern uint32_t necdsp_pcLogN;
static uint16_t pcLog[65536];
static bool timing;
static uint64_t before;
static uint32_t logAt;
static uint16_t fromResume;
static long timingBad, timingAll;
static uint32_t seen[4096];
static int seenN;
static void mark(Dsp4* d) { before = necdsp_steps; fromResume = d->resume; logAt = necdsp_pcLogN; }
static void took(NecDsp* n, Dsp4* d) {
  (void) n;
  if(!timing) return;
  timingAll++;
  uint32_t k1 = necdsp_rqmStep > before ? (uint32_t) (necdsp_rqmStep - before) : 0;
  uint32_t k2 = (uint32_t) (necdsp_steps - before) - k1;
  if(k1 == d->k1 && k2 == d->k2) return;
  timingBad++;
  uint32_t key = (uint32_t) fromResume << 16 | d->resume;
  for(int i = 0; i < seenN; i++) if(seen[i] == key) return;
  if(seenN < 4096) seen[seenN++] = key;
  if(seenN > 400) return;
  printf("lines %u -> %u: chip %u+%u, ours %u+%u; ran", fromResume, d->resume, k1, k2, d->k1, d->k2);
  uint32_t end = necdsp_pcLogN;
  for(uint32_t i = logAt; i < end && i - logAt < 400; i++) {
    uint16_t pc = pcLog[i & 0xffff];
    uint32_t j = i;
    while(j + 1 < end && pcLog[(j + 1) & 0xffff] == pcLog[j & 0xffff] + 1) j++;
    if(j > i) printf(" %03x-%03x", pc, pcLog[j & 0xffff]);
    else printf(" %03x", pc);
    i = j;
  }
  printf("\n");
}

static const char* flags(Dsp4Flags f) {
  static char s[2][8];
  static int i;
  char* p = s[i++ & 1];
  sprintf(p, "%c%c%c", f.s ? 'S' : '-', f.z ? 'Z' : '-', f.c ? 'C' : '-');
  return p;
}

static int compareState(NecDsp* n, Dsp4* d, const char* where) {
  for(int i = 0; i < 256; i++) {
    if(n->dataRam[i] != d->ram[i]) {
      printf("%s: RAM[%02x] chip %04x, ours %04x\n", where, i, n->dataRam[i], d->ram[i]);
      return 1;
    }
  }
  return 0;
}

static void regs(NecDsp* n, Dsp4* d) {
  Dsp4Flags fa = {n->fa.s0, n->fa.z, n->fa.c}, fb = {n->fb.s0, n->fb.z, n->fb.c};
  printf("  chip: a=%04x b=%04x k=%04x l=%04x tr=%04x trb=%04x rp=%03x dp=%02x fa=%s fb=%s pc=%03x\n",
    n->a, n->b, n->k, n->l, n->tr, n->trb, n->rp, n->dp, flags(fa), flags(fb), n->pc);
  printf("  ours: a=%04x b=%04x k=%04x l=%04x tr=%04x trb=%04x rp=%03x dp=%02x fa=%s fb=%s\n",
    d->a, d->b, d->k, d->l, d->tr, d->trb, d->rp, d->dp, flags(d->fa), flags(d->fb));
}

// Random conversations: each step reads or writes (at random) whatever the chip is waiting
// for, so both sides go down paths the game may never take.
static uint32_t rng = 1;
static uint32_t rnd(void) {
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}
static uint16_t value(void) {
  switch(rnd() % 10) {
    case 0: return 0;
    case 1: return 0x8000 + rnd() % 4;
    case 2: return (uint16_t) -(int) (rnd() % 64);
    case 3: case 4: return rnd() % 16;
    case 5: return rnd() % 256;
    case 6: return 0xffff;
    default: return (uint16_t) rnd();
  }
}

static int fuzz(NecDsp* n, Dsp4* d, long steps) {
  char where[64];
  for(long i = 0; i < steps; i++) {
    snprintf(where, sizeof(where), "fuzz step %ld (seed %u)", i, rng);
    if(rnd() % 6 == 0) {
      unsigned c = necdsp_readDr(n);
      mark(d);
      c |= necdsp_readDr(n) << 8;
      ready(n);
      unsigned o = dsp4_readDr(d, 0);
      o |= dsp4_readDr(d, 0) << 8;
      dsp4_sync(d, 0);
      took(n, d);
      if(c != o) {
        printf("%s: read chip %04x, ours %04x\n", where, c, o);
        return 1;
      }
    } else {
      // At the command prompt, mostly real commands.
      uint16_t v = n->pc == 1 && rnd() % 8 ? rnd() % 0x15 : value();
      necdsp_writeDr(n, (uint8_t) v);
      mark(d);
      necdsp_writeDr(n, (uint8_t) (v >> 8));
      ready(n);
      dsp4_writeDr(d, (uint8_t) v, 0);
      dsp4_writeDr(d, (uint8_t) (v >> 8), 0);
      dsp4_sync(d, 0);
      took(n, d);
    }
    if(compareState(n, d, where)) return 1;
    if(necdsp_readSr(n) != dsp4_readSr(d, 0)) {
      printf("%s: status chip %02x, ours %02x\n", where, necdsp_readSr(n), dsp4_readSr(d, 0));
      return 1;
    }
  }
  return 0;
}

int main(int argc, char** argv) {
  if(argc < 3) {
    fprintf(stderr, "usage: %s dsp4.bin log...\n", argv[0]);
    return 2;
  }
  FILE* f = fopen(argv[1], "rb");
  static uint8_t fw[8192];
  if(f == NULL || fread(fw, 1, sizeof(fw), f) != sizeof(fw)) {
    fprintf(stderr, "%s: not an 8192-byte firmware file\n", argv[1]);
    return 2;
  }
  fclose(f);
  int bad = 0;
  extern uint8_t* necdsp_coverage;
  static uint8_t cover[2048];
  necdsp_coverage = cover;
  necdsp_pcLog = pcLog;
  if(strcmp(argv[2], "--timing") == 0) {
    timing = true;
    argv++;
    argc--;
  }
  if(strcmp(argv[2], "--fuzz") == 0) {
    // --fuzz STEPS [SEED]: random conversations, restarting both every so often.
    long steps = argc > 3 ? atol(argv[3]) : 1000000;
    rng = argc > 4 ? (uint32_t) atol(argv[4]) : 1;
    static NecDsp n;
    static Dsp4 d;
    for(long done = 0; done < steps && !bad; done += 20000) {
      necdsp_load(&n, fw, sizeof(fw));
      ready(&n);
      dsp4_reset(&d, 0);
      bad = fuzz(&n, &d, 20000);
    }
    if(bad) regs(&n, &d);
    else printf("fuzz: %ld steps, all the same\n", steps);
    argc = 2;
  }
  for(int a = 2; a < argc && !bad; a++) {
    static NecDsp n;
    static Dsp4 d;
    necdsp_load(&n, fw, sizeof(fw));
    ready(&n);
    dsp4_reset(&d, 0);
    FILE* log = fopen(argv[a], "r");
    if(log == NULL) {
      perror(argv[a]);
      return 2;
    }
    char line[64], where[256];
    long lineNo = 0, words = 0, commands = 0;
    unsigned cmd = 0xffff;
    long inCmd = 0;
    while(fgets(line, sizeof(line), log) && !bad) {
      lineNo++;
      char kind[4];
      unsigned v;
      if(sscanf(line, "%3s %x", kind, &v) != 2) continue;
      snprintf(where, sizeof(where), "%s:%ld (command %x, word %ld)", argv[a], lineNo, cmd, inCmd);
      if(strcmp(kind, "C") == 0) {
        cmd = v;
        inCmd = 0;
        commands++;
        bad = compareState(&n, &d, where);
      } else if(strcmp(kind, "W") == 0) {
        necdsp_writeDr(&n, (uint8_t) v);
        mark(&d);
        necdsp_writeDr(&n, (uint8_t) (v >> 8));
        ready(&n);
        dsp4_writeDr(&d, (uint8_t) v, 0);
        dsp4_writeDr(&d, (uint8_t) (v >> 8), 0);
        dsp4_sync(&d, 0);
        took(&n, &d);
        inCmd++;
        words++;
      } else if(strcmp(kind, "R") == 0) {
        unsigned c = necdsp_readDr(&n);
        mark(&d);
        c |= necdsp_readDr(&n) << 8;
        ready(&n);
        unsigned o = dsp4_readDr(&d, 0);
        o |= dsp4_readDr(&d, 0) << 8;
        dsp4_sync(&d, 0);
        took(&n, &d);
        if(c != v || o != c) {
          printf("%s: read chip %04x, ours %04x (log %04x)\n", where, c, o, v);
          bad = 1;
        }
        inCmd++;
        words++;
      } else {
        printf("%s: unexpected '%s'\n", where, kind);
        bad = 1;
      }
      if(!bad && (necdsp_readSr(&n) & 0x80) != (dsp4_readSr(&d, 0) & 0x80)) {
        printf("%s: status chip %02x, ours %02x\n", where, necdsp_readSr(&n), dsp4_readSr(&d, 0));
        bad = 1;
      }
    }
    if(bad) regs(&n, &d);
    else printf("%s: %ld words, %ld commands, all the same\n", argv[a], words, commands);
    fclose(log);
  }
  if(timing) printf("timing: %ld of %ld transfers wrong, %d stretches\n", timingBad, timingAll, seenN);
  // Firmware words never run (only meaningful against firmware that has code there).
  int never = 0;
  for(int i = 0; i < 0x6ce; i++) if(!cover[i]) never++;
  printf("program words not run: %d", never);
  for(int i = 0, shown = 0; i < 0x6ce && shown < 60; i++) {
    if(!cover[i] && (i == 0 || cover[i - 1])) {
      int j = i;
      while(j + 1 < 0x6ce && !cover[j + 1]) j++;
      printf(shown++ ? ", %03x-%03x" : " (%03x-%03x", i, j);
    }
  }
  printf(never ? ")\n" : "\n");
  return bad;
}
