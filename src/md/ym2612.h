#ifndef TG_MD_YM2612_H
#define TG_MD_YM2612_H

// Yamaha YM2612 (OPN2) FM synthesizer as wired in the Mega Drive / Genesis.
//
// Written from the documented behaviour of the OPN family (YM2608 manual, the Mega Drive
// software manual and public descriptions of the OPN2 envelope / phase / operator
// pipeline). Not derived from any emulator source.
//
// Master clock 7670453 Hz (NTSC); the chip produces one sample per 144 master clocks
// (~53267 Hz). ym2612_tick() advances exactly one such sample.

#include <stdint.h>

#define YM2612_CLOCK_NTSC 7670453
#define YM2612_CLOCKS_PER_SAMPLE 144

typedef struct YmOperator {
  uint32_t phase;      // 20-bit phase accumulator
  uint32_t step;       // phase increment for the current sample
  int16_t level;       // envelope attenuation, 10 bits (0 = loudest, 0x3FF = silent)
  uint8_t stage;       // envelope stage (see ym2612.c)
  uint8_t key;         // 1 while keyed on
  uint8_t keycode;     // 5-bit key code of the frequency feeding this operator
  uint8_t detune;      // DT1, 3 bits
  uint8_t multiple;    // MUL, 4 bits
  uint8_t total_level; // TL, 7 bits
  uint8_t key_scale;   // RS/KS, 2 bits
  uint8_t attack;      // AR, 5 bits
  uint8_t am_on;       // AM enable
  uint8_t decay;       // D1R, 5 bits
  uint8_t sustain;     // D2R, 5 bits
  uint8_t sus_level;   // D1L, 4 bits
  uint8_t release;     // RR, 4 bits
  uint8_t ssg;         // SSG-EG, 4 bits (bit 3 enable)
  uint8_t ssg_flip;    // SSG-EG current inversion toggle
  uint8_t ssg_hold;    // SSG-EG reached its hold state
  int out;             // last output, signed 14 bits
} YmOperator;

typedef struct YmChannel {
  YmOperator op[4];      // logical order S1, S2, S3, S4
  uint16_t fnum;         // 11-bit F-number
  uint8_t block;         // 3-bit octave
  uint16_t ext_fnum[3];  // channel 3 special mode: A8/AC, A9/AD, AA/AE
  uint8_t ext_block[3];
  uint8_t algorithm;
  uint8_t feedback;
  uint8_t left, right;
  uint8_t ams, fms;
  int fb_prev[2];        // last two outputs of S1 (feedback)
} YmChannel;

typedef struct Ym2612 {
  YmChannel ch[6];
  uint8_t addr[2];       // address latched for part I / part II
  uint8_t fhi_latch;     // A4-A6 high byte, applied on A0-A2 write
  uint8_t ext_fhi_latch; // AC-AE high byte, applied on A8-AA write
  uint8_t lfo_on, lfo_rate, lfo_pos;
  uint16_t lfo_count;
  uint16_t timer_a_value, timer_a_count;
  uint8_t timer_b_value;
  uint16_t timer_b_count;
  uint8_t timer_b_prescale;
  uint8_t reg27;
  uint8_t status;
  uint8_t dac_on, dac_data;
  uint8_t csm_release;
  uint8_t eg_div;        // counts samples 0..2 for the envelope clock
  uint32_t eg_clock;     // global envelope counter
  uint8_t regs[2][256];  // raw register mirror
} Ym2612;

void ym2612_reset(Ym2612* y);
// port 0: address part I, 1: data part I, 2: address part II, 3: data part II
void ym2612_write(Ym2612* y, int port, uint8_t val);
// bit 7 busy (always 0 here), bit 1 timer B overflow, bit 0 timer A overflow
uint8_t ym2612_read_status(const Ym2612* y);
// Advances one output sample (144 master clocks): timers, envelopes, LFO, phases.
// left/right are the sum of the six channels, each channel a signed 14-bit value
// quantised like the chip's 9-bit DAC, so the sum spans about +-49152. Scale on mixing.
void ym2612_tick(Ym2612* y, int* left, int* right);

#endif
