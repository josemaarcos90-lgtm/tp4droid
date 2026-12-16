// SN76489 PSG (Sega variant). See psg.h.
//
// The chip divides its input clock by 16; every such tick each tone counter counts
// down and, on reaching zero, reloads its period and toggles its square output, so a
// tone of period P sounds at clock / (32 * P). The noise channel has its own counter
// whose reload is 16, 32 or 64 ticks (N/512, N/1024, N/2048) or tone 3's period; its
// output flip-flop shifts the 16-bit LFSR on every rising edge.

#include "md/psg.h"

#include <math.h>
#include <string.h>

#define PSG_CHANNEL_PEAK 2047

void psg_reset(Psg* p, double clock, double rate) {
  memset(p, 0, sizeof(*p));
  for (int i = 0; i < 4; i++) {
    p->atten[i] = 15;
    p->count[i] = 1;
  }
  p->lfsr = 0x8000;
  // 2 dB per attenuation step; 15 is off.
  for (int i = 0; i < 15; i++) p->amp[i] = (int)lround(PSG_CHANNEL_PEAK * pow(10.0, -2.0 * i / 20.0));
  p->amp[15] = 0;
  if (rate <= 0) rate = 44100;
  double ticks = clock / 16.0 / rate;
  p->ticks_per_sample = (uint32_t)lround(ticks * 65536.0);
  if (p->ticks_per_sample == 0) p->ticks_per_sample = 1;
}

void psg_write(Psg* p, uint8_t val) {
  if (val & 0x80) {
    p->latch_ch = (val >> 5) & 3;
    p->latch_vol = (val >> 4) & 1;
    if (p->latch_vol) {
      p->atten[p->latch_ch] = val & 15;
    } else if (p->latch_ch == 3) {
      p->noise_ctl = val & 7;
      p->lfsr = 0x8000;  // any write to the noise register restarts the shift register
    } else {
      p->period[p->latch_ch] = (uint16_t)((p->period[p->latch_ch] & 0x3F0) | (val & 15));
    }
    return;
  }
  // Data byte: completes the register named by the last latch.
  if (p->latch_vol) {
    p->atten[p->latch_ch] = val & 15;
  } else if (p->latch_ch == 3) {
    p->noise_ctl = val & 7;
    p->lfsr = 0x8000;
  } else {
    p->period[p->latch_ch] = (uint16_t)((p->period[p->latch_ch] & 15) | ((val & 0x3F) << 4));
  }
}

static void psg_clock(Psg* p) {
  for (int i = 0; i < 3; i++) {
    // Sega variant: a period of 0 behaves like 1, and periods 0/1 leave the output
    // stuck high (the flip rate is far above audibility); games rely on this to play
    // samples by modulating the attenuation. The original TI part treats 0 as 0x400.
    if (p->period[i] <= 1) {
      p->level[i] = 1;
      continue;
    }
    if (--p->count[i] == 0) {
      p->count[i] = p->period[i];
      p->level[i] ^= 1;
    }
  }
  if (--p->count[3] == 0) {
    int rate = p->noise_ctl & 3;
    uint16_t reload = rate == 3 ? p->period[2] : (uint16_t)(16 << rate);
    p->count[3] = reload ? reload : 1;
    p->noise_edge ^= 1;
    if (p->noise_edge) {
      unsigned feed;
      if (p->noise_ctl & 4)
        feed = (p->lfsr ^ (p->lfsr >> 3)) & 1;  // white: taps at bits 0 and 3
      else
        feed = p->lfsr & 1;                     // periodic: plain rotation
      p->lfsr = (uint16_t)((p->lfsr >> 1) | (feed << 15));
    }
    p->level[3] = p->lfsr & 1;
  }
}

static int psg_mix(const Psg* p) {
  int s = 0;
  for (int i = 0; i < 4; i++) {
    int a = p->amp[p->atten[i]];
    s += p->level[i] ? a : -a;
  }
  return s;
}

int psg_sample(Psg* p) {
  // Box-filter the chip's output over the ticks inside this sample. The tick that
  // straddles the sample boundary is weighted by the fraction that lies inside.
  uint32_t total = p->tick_frac + p->ticks_per_sample;
  uint32_t whole = total >> 16;
  uint32_t rest = total & 0xFFFF;
  int64_t acc = 0;
  // Fraction of the current (already started) tick still to be consumed.
  uint32_t head = 0x10000 - p->tick_frac;
  if (whole == 0) {
    p->tick_frac = rest;
    return psg_mix(p);
  }
  acc += (int64_t)psg_mix(p) * head;
  for (uint32_t i = 1; i < whole; i++) {
    psg_clock(p);
    acc += (int64_t)psg_mix(p) * 0x10000;
  }
  psg_clock(p);
  acc += (int64_t)psg_mix(p) * rest;
  p->tick_frac = rest;
  return (int)(acc / (int64_t)p->ticks_per_sample);
}
