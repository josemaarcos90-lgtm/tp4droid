// YM2612 (OPN2) FM synthesizer. See ym2612.h.
//
// Signal path per operator, per output sample:
//   phase:   20-bit accumulator; increment = ((fnum << block) >> 1 + detune) * multiple.
//            The top 10 bits plus the modulation input index a sine wave.
//   level:   the sine is looked up in the log domain (-log2 sin, 8 fractional bits) and
//            the total attenuation (envelope + total level + LFO AM, 10 bits of 3/32 dB,
//            i.e. 64 steps per halving) is added there; an exponent table turns the sum
//            back into a linear signed 14-bit value.
//   envelope: attack / decay / sustain / release on a 10-bit attenuation, clocked by a
//            global counter that steps every 3 samples. Each rate selects how often the
//            counter updates the operator (a power of two of counter steps) and by how
//            much (a short repeating pattern). Attack moves along an exponential curve
//            in the attenuation domain; the other stages move linearly.
// Tables are computed in ym2612_reset() from those definitions.

#include "md/ym2612.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum { EG_ATTACK, EG_DECAY, EG_SUSTAIN, EG_RELEASE };

#define LEVEL_MAX 0x3FF
#define SSG_MID 0x200

static uint16_t g_log_sine[256];  // -log2(sin) over a quarter wave, 4.8 fixed point
static uint16_t g_exp[256];       // 2^(-x) mantissa for the fractional part, 11 bits
static uint8_t g_detune[4][32];   // detune offset by DT magnitude and key code
static uint16_t g_lfo_period[8];  // samples per LFO step (128 steps per cycle)
static uint32_t g_pm_scale[8];    // PM depth per FMS, fraction of fnum in 0.20 fixed point
static int g_tables_ready;

static void build_tables(void) {
  if (g_tables_ready) return;
  for (int i = 0; i < 256; i++) {
    double s = sin((i + 0.5) * M_PI / 512.0);
    g_log_sine[i] = (uint16_t)lround(-log2(s) * 256.0);
    g_exp[i] = (uint16_t)lround(2048.0 * pow(2.0, -(i + 1) / 256.0));
  }
  // Detune grows roughly exponentially with the key code (doubling every 4 codes, i.e.
  // once per octave); the documented peaks are 8, 16 and 22 increments at the top key
  // code and 0, 1, 2 at the bottom. This curve follows that shape approximately.
  static const double peak[4] = {0, 8, 16, 22};
  static const int floor_val[4] = {0, 0, 1, 2};
  for (int d = 0; d < 4; d++) {
    for (int kc = 0; kc < 32; kc++) {
      int v = (int)floor(peak[d] * pow(2.0, (kc - 31) / 4.0) + 0.5);
      if (v < floor_val[d]) v = floor_val[d];
      g_detune[d][kc] = (uint8_t)v;
    }
  }
  // LFO frequencies documented for reg 22 rates 0-7 (Hz), at the NTSC sample rate.
  static const double lfo_hz[8] = {3.98, 5.56, 6.02, 6.37, 6.88, 9.63, 48.1, 72.2};
  double rate = (double)YM2612_CLOCK_NTSC / YM2612_CLOCKS_PER_SAMPLE;
  for (int i = 0; i < 8; i++) g_lfo_period[i] = (uint16_t)lround(rate / (lfo_hz[i] * 128.0));
  // Documented PM depths in cents for FMS 0-7.
  static const double cents[8] = {0, 3.4, 6.7, 10, 14, 20, 40, 80};
  for (int i = 0; i < 8; i++) g_pm_scale[i] = (uint32_t)lround((pow(2.0, cents[i] / 1200.0) - 1.0) * 1048576.0);
  g_tables_ready = 1;
}

// Register slot order (offset +0, +4, +8, +C) is S1, S3, S2, S4.
static const uint8_t slot_to_op[4] = {0, 2, 1, 3};

static int keycode_of(unsigned fnum, unsigned block) {
  unsigned f11 = (fnum >> 10) & 1;
  unsigned f10_8 = (fnum >> 7) & 7;
  unsigned n3 = f11 ? (f10_8 != 0) : (f10_8 == 7);
  return (int)((block << 2) | (f11 << 1) | n3);
}

static void op_frequency(const YmChannel* c, int chan_index, int op, int ch3_special,
                         unsigned* fnum, unsigned* block) {
  if (ch3_special && chan_index == 2 && op != 3) {
    // S1 <- A9/AD, S2 <- AA/AE, S3 <- A8/AC; S4 keeps the normal A2/A6 frequency.
    static const uint8_t which[3] = {1, 2, 0};
    *fnum = c->ext_fnum[which[op]];
    *block = c->ext_block[which[op]];
  } else {
    *fnum = c->fnum;
    *block = c->block;
  }
}

// ---------------------------------------------------------------------------------
// Envelope generator

static int effective_rate(const YmOperator* o, int rate5) {
  if (rate5 == 0) return 0;
  int r = rate5 * 2 + (o->keycode >> (3 - o->key_scale));
  return r > 63 ? 63 : r;
}

// 1 if step `idx` (0..7) is one of `n` evenly spread steps out of 8.
static int spread(int idx, int n) {
  return ((idx + 1) * n) / 8 > (idx * n) / 8;
}

// Increment applied at the counter step `idx` (0..7 within the rate's 8-step pattern).
static int eg_increment(int rate, int idx) {
  if (rate < 2) return 0;
  if (rate < 48) return spread(idx, 4 + (rate & 3));
  if (rate >= 60) return 8;
  int base = 1 << ((rate >> 2) - 12);
  return base + base * spread(idx, 2 * (rate & 3));
}

static int sus_target(const YmOperator* o) {
  return o->sus_level == 15 ? 0x3E0 : o->sus_level << 5;
}

static void start_attack(YmOperator* o) {
  o->stage = EG_ATTACK;
  if (effective_rate(o, o->attack) >= 62) {
    o->level = 0;
    o->stage = EG_DECAY;
  }
}

static void key_on(YmOperator* o) {
  if (o->key) return;
  o->key = 1;
  o->phase = 0;
  o->ssg_flip = 0;
  o->ssg_hold = 0;
  start_attack(o);
}

static int ssg_inverted(const YmOperator* o) {
  return (o->ssg & 8) && (((o->ssg >> 2) ^ o->ssg_flip) & 1);
}

static void key_off(YmOperator* o) {
  if (!o->key) return;
  o->key = 0;
  if (ssg_inverted(o) && o->stage != EG_RELEASE) {
    // Release continues from the level that was being heard.
    o->level = (int16_t)((SSG_MID - o->level) & LEVEL_MAX);
  }
  o->ssg_flip = 0;
  o->ssg_hold = 0;
  o->stage = EG_RELEASE;
}

// SSG-EG: when the level crosses the midpoint during decay/sustain, the envelope either
// restarts (repeat), flips its output (alternate) or freezes (hold).
static void ssg_update(YmOperator* o) {
  if (!(o->ssg & 8) || !o->key || o->ssg_hold) return;
  if (o->stage != EG_DECAY && o->stage != EG_SUSTAIN) return;
  if (o->level < SSG_MID) return;
  int alternate = (o->ssg >> 1) & 1;
  int hold = o->ssg & 1;
  int attack_bit = (o->ssg >> 2) & 1;
  if (hold) {
    if (alternate) o->ssg_flip ^= 1;
    o->ssg_hold = 1;
    if ((attack_bit ^ o->ssg_flip) & 1) {
      o->level = SSG_MID;  // heard inverted: 0x200 - 0x200 = full volume
    } else {
      o->level = LEVEL_MAX;
    }
    return;
  }
  if (alternate)
    o->ssg_flip ^= 1;
  else
    o->phase = 0;
  start_attack(o);
}

static void eg_advance(YmOperator* o, uint32_t clock) {
  int rate;
  switch (o->stage) {
    case EG_ATTACK: rate = effective_rate(o, o->attack); break;
    case EG_DECAY: rate = effective_rate(o, o->decay); break;
    case EG_SUSTAIN: rate = effective_rate(o, o->sustain); break;
    default: rate = effective_rate(o, o->release * 2 + 1); break;
  }
  int shift = 11 - (rate >> 2);
  if (shift < 0) shift = 0;
  if (clock & ((1u << shift) - 1)) return;
  int inc = eg_increment(rate, (int)((clock >> shift) & 7));

  if (o->stage == EG_ATTACK) {
    if (rate >= 62) {
      o->level = 0;
    } else if (inc) {
      // Exponential approach to 0: the step is proportional to the remaining level.
      o->level = (int16_t)(o->level - (((o->level + 1) * inc + 15) >> 4));
      if (o->level < 0) o->level = 0;
    }
    if (o->level == 0) o->stage = EG_DECAY;
    return;
  }
  if (o->ssg_hold) return;
  if ((o->ssg & 8) && o->level < SSG_MID) inc *= 4;  // SSG-EG runs four times faster
  int lv = o->level + inc;
  if (lv > LEVEL_MAX) lv = LEVEL_MAX;
  if ((o->ssg & 8) && o->stage != EG_RELEASE && lv > SSG_MID) lv = SSG_MID;
  o->level = (int16_t)lv;
  if (o->stage == EG_DECAY && o->level >= sus_target(o)) o->stage = EG_SUSTAIN;
}

// ---------------------------------------------------------------------------------
// Operators

static int op_render(YmOperator* o, int mod, int am) {
  unsigned p = ((o->phase >> 10) + (unsigned)mod) & 1023;
  int level = o->level;
  if (ssg_inverted(o) && o->stage != EG_RELEASE) level = (SSG_MID - level) & LEVEL_MAX;
  level += o->total_level << 3;
  if (o->am_on) level += am;
  if (level > LEVEL_MAX) level = LEVEL_MAX;
  unsigned q = p & 255;
  if (p & 256) q = 255 - q;
  unsigned att = g_log_sine[q] + ((unsigned)level << 2);
  int v = 0;
  if (att < (13u << 8)) v = ((int)g_exp[att & 255] << 2) >> (att >> 8);
  o->out = (p & 512) ? -v : v;
  return o->out;
}

static uint32_t op_step(const YmOperator* o, unsigned fnum, unsigned block, int pm, int fms) {
  int kc = keycode_of(fnum, block);
  if (fms && pm) {
    int64_t off = ((int64_t)fnum * g_pm_scale[fms] * pm) >> (20 + 5);
    int64_t f = (int64_t)fnum + off;
    if (f < 0) f = 0;
    if (f > 0xFFF) f = 0xFFF;
    fnum = (unsigned)f;
  }
  int32_t base = (int32_t)((fnum << block) >> 1);
  int dt = g_detune[o->detune & 3][kc];
  base += (o->detune & 4) ? -dt : dt;
  uint32_t b = (uint32_t)base & 0x1FFFF;
  return o->multiple ? b * o->multiple : b >> 1;
}

static int clamp14(int v) {
  if (v > 8191) return 8191;
  if (v < -8192) return -8192;
  return v;
}

static int channel_render(YmChannel* c, int am_value) {
  YmOperator* o = c->op;
  int am = c->ams ? am_value >> (c->ams == 1 ? 3 : c->ams == 2 ? 1 : 0) : 0;
  int fb = 0;
  if (c->feedback) fb = (c->fb_prev[0] + c->fb_prev[1]) >> (10 - c->feedback);
  int s1 = op_render(&o[0], fb, am);
  c->fb_prev[1] = c->fb_prev[0];
  c->fb_prev[0] = s1;
  // Modulation enters the 10-bit phase as the modulator's 14-bit output halved.
  int s2, s3, s4, sum;
  switch (c->algorithm) {
    case 0:
      s2 = op_render(&o[1], s1 >> 1, am);
      s3 = op_render(&o[2], s2 >> 1, am);
      sum = op_render(&o[3], s3 >> 1, am);
      break;
    case 1:
      s2 = op_render(&o[1], 0, am);
      s3 = op_render(&o[2], (s1 + s2) >> 1, am);
      sum = op_render(&o[3], s3 >> 1, am);
      break;
    case 2:
      s2 = op_render(&o[1], 0, am);
      s3 = op_render(&o[2], s2 >> 1, am);
      sum = op_render(&o[3], (s1 + s3) >> 1, am);
      break;
    case 3:
      s2 = op_render(&o[1], s1 >> 1, am);
      s3 = op_render(&o[2], 0, am);
      sum = op_render(&o[3], (s2 + s3) >> 1, am);
      break;
    case 4:
      s2 = op_render(&o[1], s1 >> 1, am);
      s3 = op_render(&o[2], 0, am);
      s4 = op_render(&o[3], s3 >> 1, am);
      sum = s2 + s4;
      break;
    case 5:
      s2 = op_render(&o[1], s1 >> 1, am);
      s3 = op_render(&o[2], s1 >> 1, am);
      s4 = op_render(&o[3], s1 >> 1, am);
      sum = s2 + s3 + s4;
      break;
    case 6:
      s2 = op_render(&o[1], s1 >> 1, am);
      s3 = op_render(&o[2], 0, am);
      s4 = op_render(&o[3], 0, am);
      sum = s2 + s3 + s4;
      break;
    default:
      s2 = op_render(&o[1], 0, am);
      s3 = op_render(&o[2], 0, am);
      s4 = op_render(&o[3], 0, am);
      sum = s1 + s2 + s3 + s4;
      break;
  }
  return clamp14(sum);
}

// ---------------------------------------------------------------------------------
// Registers

static void write_global(Ym2612* y, uint8_t a, uint8_t v) {
  switch (a) {
    case 0x22:
      y->lfo_on = (v >> 3) & 1;
      y->lfo_rate = v & 7;
      if (!y->lfo_on) {
        y->lfo_pos = 0;
        y->lfo_count = 0;
      }
      break;
    case 0x24: y->timer_a_value = (uint16_t)((y->timer_a_value & 3) | (v << 2)); break;
    case 0x25: y->timer_a_value = (uint16_t)((y->timer_a_value & 0x3FC) | (v & 3)); break;
    case 0x26: y->timer_b_value = v; break;
    case 0x27:
      if ((v & 1) && !(y->reg27 & 1)) y->timer_a_count = y->timer_a_value;
      if ((v & 2) && !(y->reg27 & 2)) y->timer_b_count = y->timer_b_value;
      if (v & 0x10) y->status &= (uint8_t)~1;
      if (v & 0x20) y->status &= (uint8_t)~2;
      y->reg27 = v;
      break;
    case 0x28: {
      int c = v & 3;
      if (c == 3) break;
      if (v & 4) c += 3;
      YmChannel* ch = &y->ch[c];
      for (int i = 0; i < 4; i++) {  // bits 4-7: S1, S2, S3, S4
        if (v & (0x10 << i))
          key_on(&ch->op[i]);
        else
          key_off(&ch->op[i]);
      }
      break;
    }
    case 0x2A: y->dac_data = v; break;
    case 0x2B: y->dac_on = (v >> 7) & 1; break;
    default: break;
  }
}

static void write_channel(Ym2612* y, int part, uint8_t a, uint8_t v) {
  int idx = a & 3;
  if (idx == 3) return;
  YmChannel* c = &y->ch[idx + 3 * part];
  if (a < 0xA0) {
    YmOperator* o = &c->op[slot_to_op[(a >> 2) & 3]];
    switch (a & 0xF0) {
      case 0x30: o->detune = (v >> 4) & 7; o->multiple = v & 15; break;
      case 0x40: o->total_level = v & 0x7F; break;
      case 0x50: o->key_scale = v >> 6; o->attack = v & 31; break;
      case 0x60: o->am_on = v >> 7; o->decay = v & 31; break;
      case 0x70: o->sustain = v & 31; break;
      case 0x80: o->sus_level = v >> 4; o->release = v & 15; break;
      case 0x90: o->ssg = v & 15; break;
    }
    return;
  }
  switch (a & 0xFC) {
    case 0xA0:
      c->fnum = (uint16_t)(((y->fhi_latch & 7) << 8) | v);
      c->block = (y->fhi_latch >> 3) & 7;
      break;
    case 0xA4: y->fhi_latch = v & 0x3F; break;
    case 0xA8:
      if (part == 0) {
        YmChannel* c3 = &y->ch[2];
        c3->ext_fnum[idx] = (uint16_t)(((y->ext_fhi_latch & 7) << 8) | v);
        c3->ext_block[idx] = (y->ext_fhi_latch >> 3) & 7;
      }
      break;
    case 0xAC:
      if (part == 0) y->ext_fhi_latch = v & 0x3F;
      break;
    case 0xB0: c->feedback = (v >> 3) & 7; c->algorithm = v & 7; break;
    case 0xB4:
      c->left = v >> 7;
      c->right = (v >> 6) & 1;
      c->ams = (v >> 4) & 3;
      c->fms = v & 7;
      break;
  }
}

void ym2612_write(Ym2612* y, int port, uint8_t val) {
  int part = (port >> 1) & 1;
  if (!(port & 1)) {
    y->addr[part] = val;
    return;
  }
  uint8_t a = y->addr[part];
  y->regs[part][a] = val;
  if (a < 0x30) {
    if (part == 0) write_global(y, a, val);
  } else if (a < 0xB8) {
    write_channel(y, part, a, val);
  }
}

uint8_t ym2612_read_status(const Ym2612* y) {
  return y->status & 3;
}

void ym2612_reset(Ym2612* y) {
  build_tables();
  memset(y, 0, sizeof(*y));
  for (int c = 0; c < 6; c++) {
    y->ch[c].left = y->ch[c].right = 1;
    for (int i = 0; i < 4; i++) {
      y->ch[c].op[i].level = LEVEL_MAX;
      y->ch[c].op[i].stage = EG_RELEASE;
    }
  }
}

// ---------------------------------------------------------------------------------
// Per-sample clock

static void run_timers(Ym2612* y) {
  if (y->reg27 & 1) {
    if (++y->timer_a_count >= 1024) {
      y->timer_a_count = y->timer_a_value;
      if (y->reg27 & 4) y->status |= 1;
      if ((y->reg27 >> 6) == 2) {
        // CSM: a timer A overflow keys channel 3's operators on for one sample.
        for (int i = 0; i < 4; i++) {
          if (!y->ch[2].op[i].key) {
            key_on(&y->ch[2].op[i]);
            y->csm_release |= (uint8_t)(1 << i);
          }
        }
      }
    }
  }
  y->timer_b_prescale = (y->timer_b_prescale + 1) & 15;
  if (y->timer_b_prescale == 0 && (y->reg27 & 2)) {
    if (++y->timer_b_count >= 256) {
      y->timer_b_count = y->timer_b_value;
      if (y->reg27 & 8) y->status |= 2;
    }
  }
}

void ym2612_tick(Ym2612* y, int* left, int* right) {
  run_timers(y);

  // LFO: a 7-bit step counter; AM is a 0..126 triangle in attenuation units (126 * 3/32 dB
  // = 11.8 dB at AMS 3), PM a -32..32 triangle scaled by the channel's FMS depth.
  int am_value = 0, pm_value = 0;
  if (y->lfo_on) {
    if (++y->lfo_count >= g_lfo_period[y->lfo_rate]) {
      y->lfo_count = 0;
      y->lfo_pos = (y->lfo_pos + 1) & 127;
    }
    int p = y->lfo_pos;
    am_value = p < 64 ? (63 - p) * 2 : (p - 64) * 2;
    pm_value = p < 32 ? p : p < 96 ? 64 - p : p - 128;
  }

  int ch3_special = (y->reg27 >> 6) != 0;
  for (int c = 0; c < 6; c++) {
    YmChannel* ch = &y->ch[c];
    for (int i = 0; i < 4; i++) {
      unsigned fnum, block;
      op_frequency(ch, c, i, ch3_special, &fnum, &block);
      ch->op[i].keycode = (uint8_t)keycode_of(fnum, block);
      ch->op[i].step = op_step(&ch->op[i], fnum, block, pm_value, ch->fms);
    }
  }

  // Envelope clock: every third sample.
  if (++y->eg_div >= 3) {
    y->eg_div = 0;
    y->eg_clock++;
    for (int c = 0; c < 6; c++) {
      for (int i = 0; i < 4; i++) {
        YmOperator* o = &y->ch[c].op[i];
        ssg_update(o);
        eg_advance(o, y->eg_clock);
      }
    }
  }

  int l = 0, r = 0;
  for (int c = 0; c < 6; c++) {
    YmChannel* ch = &y->ch[c];
    int out = channel_render(ch, am_value);
    if (c == 5 && y->dac_on) out = ((int)y->dac_data - 128) << 6;
    // The output DAC keeps 9 bits of the 14-bit channel value.
    out = (out >> 5) * 32;
    if (ch->left) l += out;
    if (ch->right) r += out;
    for (int i = 0; i < 4; i++) ch->op[i].phase = (ch->op[i].phase + ch->op[i].step) & 0xFFFFF;
  }

  if (y->csm_release) {
    for (int i = 0; i < 4; i++)
      if (y->csm_release & (1 << i)) key_off(&y->ch[2].op[i]);
    y->csm_release = 0;
  }

  *left = l;
  *right = r;
}
