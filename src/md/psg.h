#ifndef TG_MD_PSG_H
#define TG_MD_PSG_H

// Texas Instruments SN76489 PSG, Sega variant (as integrated in the Mega Drive VDP).
// Written from the chip's documented behaviour; not derived from any emulator source.
// Clocked at 3579545 Hz on the Mega Drive; the host asks for samples at its own rate.

#include <stdint.h>

#define PSG_CLOCK_NTSC 3579545.0

typedef struct Psg {
  uint16_t period[3];   // tone periods, 10 bits
  uint8_t atten[4];     // 4-bit attenuation per channel (15 = off)
  uint8_t noise_ctl;    // bit 2 white, bits 0-1 shift rate
  uint16_t count[4];    // down counters (clock/16 ticks)
  uint8_t level[4];     // current square / noise output bit
  uint8_t noise_edge;   // noise counter flip-flop; the LFSR shifts on its rising edge
  uint16_t lfsr;        // 16-bit shift register
  uint8_t latch_ch;     // channel of the last latch byte
  uint8_t latch_vol;    // 1 if the last latch addressed attenuation
  uint32_t ticks_per_sample; // clock/16 ticks per output sample, 16.16 fixed point
  uint32_t tick_frac;
  int amp[16];          // output amplitude per attenuation value
} Psg;

void psg_reset(Psg* p, double clock, double rate);
void psg_write(Psg* p, uint8_t val);  // the data port (latch/data bytes)
// Next output sample at `rate`, mono, about +-8188 (four channels of +-2047),
// averaged over the chip ticks that fall inside the sample.
int psg_sample(Psg* p);

#endif
