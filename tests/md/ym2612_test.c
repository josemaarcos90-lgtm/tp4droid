// Standalone checks for the YM2612 and SN76489 synthesizers (src/md).
//   ym2612_test               run the checks
//   ym2612_test --wav PATH    also render a 2-second demo patch to a 16-bit stereo WAV

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/psg.h"
#include "md/ym2612.h"

static int g_failures;

#define CHECK(cond, ...)                         \
  do {                                           \
    if (!(cond)) {                               \
      printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                       \
      printf("\n");                              \
      g_failures++;                              \
    }                                            \
  } while (0)

static const double kYmRate = (double)YM2612_CLOCK_NTSC / YM2612_CLOCKS_PER_SAMPLE;

static void reg(Ym2612* y, int part, uint8_t a, uint8_t v) {
  ym2612_write(y, part * 2, a);
  ym2612_write(y, part * 2 + 1, v);
}

static int fnum_for(double hz, int block) {
  return (int)lround(hz * 1048576.0 / (kYmRate * (double)(1 << (block - 1))));
}

static void set_freq(Ym2612* y, int ch, double hz, int block) {
  int part = ch / 3, c = ch % 3;
  int f = fnum_for(hz, block);
  reg(y, part, (uint8_t)(0xA4 + c), (uint8_t)((block << 3) | (f >> 8)));
  reg(y, part, (uint8_t)(0xA0 + c), (uint8_t)(f & 0xFF));
}

// Channel 1, algorithm 7, only S4 audible: a plain sine.
static void sine_patch(Ym2612* y, uint8_t s4_tl) {
  reg(y, 0, 0x40, 0x7F);
  reg(y, 0, 0x44, 0x7F);
  reg(y, 0, 0x48, 0x7F);
  reg(y, 0, 0x3C, 0x01);   // DT 0, MUL 1
  reg(y, 0, 0x4C, s4_tl);
  reg(y, 0, 0x5C, 0x1F);   // AR 31
  reg(y, 0, 0x6C, 0x00);
  reg(y, 0, 0x7C, 0x00);
  reg(y, 0, 0x8C, 0x0F);   // SL 0, RR 15
  reg(y, 0, 0xB0, 0x07);
  reg(y, 0, 0xB4, 0xC0);
}

static void test_sine_frequency(void) {
  Ym2612 y;
  ym2612_reset(&y);
  sine_patch(&y, 0);
  set_freq(&y, 0, 440.0, 4);
  reg(&y, 0, 0x28, 0x80);
  int l, r, prev = 0, rising = 0, peak = 0;
  int n = (int)kYmRate;
  for (int i = 0; i < 200; i++) ym2612_tick(&y, &l, &r);
  for (int i = 0; i < n; i++) {
    ym2612_tick(&y, &l, &r);
    if (prev < 0 && l >= 0) rising++;
    if (abs(l) > peak) peak = abs(l);
    prev = l;
  }
  CHECK(fabs(rising - 440.0) <= 4.4, "sine at 440 Hz gave %d rising crossings in 1 s", rising);
  CHECK(peak > 7000, "full-level sine peak only %d", peak);

  // Key off: release rate 15 should reach silence quickly.
  reg(&y, 0, 0x28, 0x00);
  for (int i = 0; i < 4000; i++) ym2612_tick(&y, &l, &r);
  int loud = 0;
  for (int i = 0; i < 1000; i++) {
    ym2612_tick(&y, &l, &r);
    if (l || r) loud++;
  }
  CHECK(loud == 0, "%d non-silent samples after key-off release", loud);
}

static void test_octave(void) {
  // Same F-number one block higher doubles the frequency; MUL 2 doubles it again.
  Ym2612 y;
  ym2612_reset(&y);
  sine_patch(&y, 0);
  reg(&y, 0, 0x3C, 0x02);
  set_freq(&y, 0, 220.0, 4);  // 220 Hz * MUL 2 = 440 Hz
  reg(&y, 0, 0x28, 0x80);
  int l, r, prev = 0, rising = 0;
  for (int i = 0; i < (int)kYmRate; i++) {
    ym2612_tick(&y, &l, &r);
    if (prev < 0 && l >= 0) rising++;
    prev = l;
  }
  CHECK(fabs(rising - 440.0) <= 4.4, "MUL 2 at 220 Hz gave %d crossings", rising);
}

static void test_tl_silence(void) {
  Ym2612 y;
  ym2612_reset(&y);
  sine_patch(&y, 0x7F);
  set_freq(&y, 0, 440.0, 4);
  reg(&y, 0, 0x28, 0x80);
  int l, r, loud = 0;
  for (int i = 0; i < 5000; i++) {
    ym2612_tick(&y, &l, &r);
    if (l || r) loud++;
  }
  CHECK(loud == 0, "TL 0x7F produced %d non-silent samples", loud);
}

static void test_all_algorithms(void) {
  // Every algorithm with all operators at full level must produce sound and stay in range.
  for (int alg = 0; alg < 8; alg++) {
    Ym2612 y;
    ym2612_reset(&y);
    for (int s = 0; s < 4; s++) {
      reg(&y, 0, (uint8_t)(0x30 + 4 * s), 0x01);
      reg(&y, 0, (uint8_t)(0x40 + 4 * s), 0x00);
      reg(&y, 0, (uint8_t)(0x50 + 4 * s), 0x1F);
      reg(&y, 0, (uint8_t)(0x80 + 4 * s), 0x0F);
    }
    reg(&y, 0, 0xB0, (uint8_t)(0x38 | alg));
    reg(&y, 0, 0xB4, 0xC0);
    set_freq(&y, 0, 330.0, 4);
    reg(&y, 0, 0x28, 0xF0);
    int l, r, peak = 0;
    for (int i = 0; i < 5000; i++) {
      ym2612_tick(&y, &l, &r);
      if (abs(l) > peak) peak = abs(l);
    }
    CHECK(peak > 1000 && peak <= 8192, "algorithm %d peak %d", alg, peak);
  }
}

static void test_timer_a(void) {
  Ym2612 y;
  ym2612_reset(&y);
  int l, r;
  reg(&y, 0, 0x24, 1000 >> 2);
  reg(&y, 0, 0x25, 1000 & 3);
  reg(&y, 0, 0x27, 0x05);  // load + enable A
  for (int i = 0; i < 23; i++) ym2612_tick(&y, &l, &r);
  CHECK((ym2612_read_status(&y) & 1) == 0, "timer A overflowed early");
  ym2612_tick(&y, &l, &r);
  CHECK((ym2612_read_status(&y) & 1) == 1, "timer A did not overflow after 24 samples");
  CHECK((ym2612_read_status(&y) & 2) == 0, "timer B flag set by timer A");
  reg(&y, 0, 0x27, 0x15);  // reset A flag, keep running
  CHECK((ym2612_read_status(&y) & 1) == 0, "timer A flag not cleared by reg 27 bit 4");
  for (int i = 0; i < 23; i++) ym2612_tick(&y, &l, &r);
  CHECK((ym2612_read_status(&y) & 1) == 0, "timer A reload period wrong (early)");
  ym2612_tick(&y, &l, &r);
  CHECK((ym2612_read_status(&y) & 1) == 1, "timer A did not overflow again after reload");
}

static void test_timer_b(void) {
  Ym2612 y;
  ym2612_reset(&y);
  int l, r;
  reg(&y, 0, 0x26, 250);   // 6 steps of 16 samples
  reg(&y, 0, 0x27, 0x0A);  // load + enable B
  int at = -1;
  for (int i = 1; i <= 200 && at < 0; i++) {
    ym2612_tick(&y, &l, &r);
    if (ym2612_read_status(&y) & 2) at = i;
  }
  CHECK(at > 96 - 16 && at <= 96, "timer B overflow after %d samples, expected 81..96", at);
  CHECK((ym2612_read_status(&y) & 1) == 0, "timer A flag set by timer B");
  reg(&y, 0, 0x27, 0x2A);
  CHECK((ym2612_read_status(&y) & 2) == 0, "timer B flag not cleared by reg 27 bit 5");
  int again = -1;
  for (int i = 1; i <= 200 && again < 0; i++) {
    ym2612_tick(&y, &l, &r);
    if (ym2612_read_status(&y) & 2) again = i;
  }
  CHECK(again == 96, "timer B second period %d samples, expected 96", again);
}

static void test_dac(void) {
  Ym2612 y;
  ym2612_reset(&y);
  int l, r;
  reg(&y, 0, 0x2B, 0x80);
  reg(&y, 0, 0x2A, 0xC0);
  ym2612_tick(&y, &l, &r);
  CHECK(l == 4096 && r == 4096, "DAC 0xC0 gave %d/%d", l, r);
  reg(&y, 0, 0x2A, 0x40);
  ym2612_tick(&y, &l, &r);
  CHECK(l == -4096 && r == -4096, "DAC 0x40 gave %d/%d", l, r);
  reg(&y, 1, 0xB6, 0x80);  // channel 6 left only
  ym2612_tick(&y, &l, &r);
  CHECK(l == -4096 && r == 0, "DAC pan left gave %d/%d", l, r);
  reg(&y, 0, 0x2B, 0x00);
  ym2612_tick(&y, &l, &r);
  CHECK(l == 0 && r == 0, "DAC disabled still outputs %d/%d", l, r);
}

static void test_ch3_special(void) {
  // Channel 3 special mode: S4 uses A2/A6, while S1 uses A9/AD.
  Ym2612 y;
  ym2612_reset(&y);
  reg(&y, 0, 0x27, 0x40);
  for (int s = 0; s < 4; s++) reg(&y, 0, (uint8_t)(0x42 + 4 * s), 0x7F);
  reg(&y, 0, 0x32, 0x01);
  reg(&y, 0, 0x42, 0x00);  // S1 audible
  reg(&y, 0, 0x52, 0x1F);
  reg(&y, 0, 0xB2, 0x07);
  reg(&y, 0, 0xB6, 0xC0);
  set_freq(&y, 2, 220.0, 4);
  int f = fnum_for(440.0, 4);
  reg(&y, 0, 0xAD, (uint8_t)((4 << 3) | (f >> 8)));
  reg(&y, 0, 0xA9, (uint8_t)(f & 0xFF));
  reg(&y, 0, 0x28, 0x12);  // S1 on, channel 3
  int l, r, prev = 0, rising = 0;
  for (int i = 0; i < (int)kYmRate; i++) {
    ym2612_tick(&y, &l, &r);
    if (prev < 0 && l >= 0) rising++;
    prev = l;
  }
  CHECK(fabs(rising - 440.0) <= 4.4, "ch3 special S1 gave %d crossings, expected 440", rising);
}

static void test_psg(void) {
  Psg p;
  const double rate = 44100.0;
  psg_reset(&p, PSG_CLOCK_NTSC, rate);
  int period = 254;  // 3579545 / (32 * 254) = 440.4 Hz
  psg_write(&p, (uint8_t)(0x80 | (period & 15)));
  psg_write(&p, (uint8_t)((period >> 4) & 0x3F));
  psg_write(&p, 0x90);
  int prev = 0, rising = 0, peak = 0;
  for (int i = 0; i < (int)rate; i++) {
    int s = psg_sample(&p);
    if (prev < 0 && s >= 0) rising++;
    if (abs(s) > peak) peak = abs(s);
    prev = s;
  }
  double expect = PSG_CLOCK_NTSC / (32.0 * period);
  CHECK(fabs(rising - expect) <= expect * 0.01, "PSG tone gave %d crossings, expected %.1f", rising, expect);
  CHECK(peak > 1500, "PSG tone peak only %d", peak);

  psg_write(&p, 0x9F);  // attenuation 15
  int loud = 0;
  for (int i = 0; i < 4410; i++)
    if (psg_sample(&p) != 0) loud++;
  CHECK(loud == 0, "PSG attenuation 15 left %d non-silent samples", loud);

  psg_write(&p, 0xE4);  // white noise, N/512
  psg_write(&p, 0xF0);
  int changes = 0, last = psg_sample(&p), pos = 0, neg = 0;
  for (int i = 0; i < 4410; i++) {
    int s = psg_sample(&p);
    if (s != last) changes++;
    if (s > 0) pos++;
    if (s < 0) neg++;
    last = s;
  }
  CHECK(changes > 500 && pos > 500 && neg > 500, "noise looks constant (%d changes, %d+/%d-)", changes, pos, neg);

  // Periodic noise driven by tone 3 at period 0x10: a 16-step pattern, so it repeats.
  psg_reset(&p, PSG_CLOCK_NTSC, PSG_CLOCK_NTSC / 16.0);  // one tick per sample
  psg_write(&p, 0xE3);
  psg_write(&p, 0xC0);
  psg_write(&p, 0x01);  // tone 3 period 0x10
  psg_write(&p, 0xF0);
  int seq[4096];
  for (int i = 0; i < 4096; i++) seq[i] = psg_sample(&p);
  int cycle = 16 * 2 * 16;  // 16 shifts, one per two counter flips of 16 ticks
  int same = 1;
  for (int i = 1024; i < 4096 - cycle; i++)
    if (seq[i] != seq[i + cycle]) same = 0;
  CHECK(same, "periodic noise does not repeat every %d ticks", cycle);
}

// ---------------------------------------------------------------------------------
// Demo render

static void put32(FILE* f, uint32_t v) {
  uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
  fwrite(b, 1, 4, f);
}
static void put16(FILE* f, uint16_t v) {
  uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
  fwrite(b, 1, 2, f);
}

static int render_wav(const char* path) {
  FILE* f = fopen(path, "wb");
  if (!f) {
    perror(path);
    return 1;
  }
  uint32_t srate = (uint32_t)lround(kYmRate);
  uint32_t frames = srate * 2;
  fwrite("RIFF", 1, 4, f);
  put32(f, 36 + frames * 4);
  fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);
  put16(f, 2);
  put32(f, srate);
  put32(f, srate * 4);
  put16(f, 4);
  put16(f, 16);
  fwrite("data", 1, 4, f);
  put32(f, frames * 4);

  Ym2612 y;
  ym2612_reset(&y);
  Psg p;
  psg_reset(&p, PSG_CLOCK_NTSC, kYmRate);
  // A bell-ish electric piano on channels 1-2 (algorithm 4: two modulator/carrier pairs),
  // with a little LFO vibrato.
  reg(&y, 0, 0x22, 0x0B);
  for (int ch = 0; ch < 2; ch++) {
    static const uint8_t mul[4] = {0x71, 0x0E, 0x31, 0x01};  // S1, S3, S2, S4 slot order
    static const uint8_t tl[4] = {0x22, 0x28, 0x00, 0x00};
    for (int s = 0; s < 4; s++) {
      reg(&y, 0, (uint8_t)(0x30 + 4 * s + ch), mul[s]);
      reg(&y, 0, (uint8_t)(0x40 + 4 * s + ch), tl[s]);
      reg(&y, 0, (uint8_t)(0x50 + 4 * s + ch), 0x5F);
      reg(&y, 0, (uint8_t)(0x60 + 4 * s + ch), 0x08);
      reg(&y, 0, (uint8_t)(0x70 + 4 * s + ch), 0x02);
      reg(&y, 0, (uint8_t)(0x80 + 4 * s + ch), 0x37);
    }
    reg(&y, 0, (uint8_t)(0xB0 + ch), 0x24);
    reg(&y, 0, (uint8_t)(0xB4 + ch), (uint8_t)(ch ? 0x92 : 0xD2));
  }
  static const double melody[8] = {261.63, 329.63, 392.00, 523.25, 392.00, 329.63, 293.66, 261.63};
  static const double bass[4] = {130.81, 110.00, 87.31, 98.00};
  uint32_t note_len = srate / 4;
  for (uint32_t i = 0; i < frames; i++) {
    if (i % note_len == 0) {
      int n = (int)(i / note_len);
      reg(&y, 0, 0x28, 0x00);
      set_freq(&y, 0, melody[n & 7], 4);
      reg(&y, 0, 0x28, 0xF0);
      if ((n & 1) == 0) {
        reg(&y, 0, 0x28, 0x01);
        set_freq(&y, 1, bass[(n >> 1) & 3], 3);
        reg(&y, 0, 0x28, 0xF1);
        int period = (int)lround(PSG_CLOCK_NTSC / (32.0 * melody[(n + 2) & 7] * 2));
        psg_write(&p, (uint8_t)(0x80 | (period & 15)));
        psg_write(&p, (uint8_t)((period >> 4) & 0x3F));
        psg_write(&p, 0x94);
      }
    }
    if (i % note_len == note_len / 2) psg_write(&p, 0x98);
    int l, r;
    ym2612_tick(&y, &l, &r);
    int ps = psg_sample(&p);
    l = l + ps / 2;
    r = r + ps / 2;
    if (l > 32767) l = 32767;
    if (l < -32768) l = -32768;
    if (r > 32767) r = 32767;
    if (r < -32768) r = -32768;
    put16(f, (uint16_t)(int16_t)l);
    put16(f, (uint16_t)(int16_t)r);
  }
  fclose(f);
  printf("wrote %s (%u Hz stereo, 2 s)\n", path, srate);
  return 0;
}

int main(int argc, char** argv) {
  test_sine_frequency();
  test_octave();
  test_tl_silence();
  test_all_algorithms();
  test_timer_a();
  test_timer_b();
  test_dac();
  test_ch3_special();
  test_psg();
  for (int i = 1; i + 1 < argc; i++) {
    if (strcmp(argv[i], "--wav") == 0 && render_wav(argv[i + 1])) g_failures++;
  }
  if (g_failures) {
    printf("%d check(s) failed\n", g_failures);
    return 1;
  }
  printf("ym2612/psg: all checks passed\n");
  return 0;
}
