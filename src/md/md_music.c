// The Mega Drive Top Gear 2's music on our Z80, YM2612 and PSG (see md_music.h).
//
// What the Mega Drive game does for its music, from its 68000 code:
// - $02:4C76 copies the Z80 driver, $2000 bytes from ROM $02589A, into the Z80's RAM, puts
//   where the music data starts ($0F0000) at Z80 $0087-$008A (low byte first), and lets the
//   Z80 run from 0.
// - $02:4CD4 starts a song: its number at Z80 $0080, 0 at $0081 (the driver answers there).
//   $02:4D04 stops the music ($FF at $0080). $02:4D50 / $02:4D64 pause and carry on (1 / 0
//   at $0084).
// The music data at $0F0000 has six songs. The races play 1, 2, 3 and 6 (by the race in
// the country, $02:522A), the menus the others.
//
// The Z80's side of the Mega Drive: 8 KB of RAM at 0 (mirrored to $3FFF), the YM2612 at
// $4000-$4003 (mirrored to $5FFF), the bank register at $6000 (9 bits, shifted in one bit a
// write, choosing the 32 KB of the 68000's space seen at $8000-$FFFF), the PSG at $7F11.
// Its interrupt comes with the picture's vertical blank, 60 times a second.

#include "md_music.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "psg.h"
#include "ym2612.h"
#include "z80.h"

enum {
  kDriverRom = 0x02589A, kDriverSize = 0x2000, kMusicData = 0x0F0000,
  kSong = 0x80, kAnswer = 0x81, kPause = 0x84, kDataAdr = 0x87,
};
#define Z80_CLOCK 3579545.0
#define YM_RATE ((double) YM2612_CLOCK_NTSC / YM2612_CLOCKS_PER_SAMPLE)
#define FRAME_RATE 59.922743
// The Z80's interrupt line stays asserted for about one line of the picture.
#define INT_CYCLES 228

struct MdMusic {
  uint8_t* rom;
  size_t romSize;
  uint8_t ram[0x2000];
  uint16_t bank;
  Z80 z80;
  Ym2612 ym;
  Psg psg;
  int song;
  bool paused;
  double z80Debt;     // Z80 cycles owed to the time already produced
  double frameLeft;   // Z80 cycles to the next vertical blank
  double intLeft;     // Z80 cycles the interrupt line stays up
  // Resampling from the YM2612's rate: the last two chip samples and where between them.
  int prevL, prevR, curL, curR;
  double pos;
};

static uint8_t bus_read(void* ctx, uint16_t adr) {
  MdMusic* m = ctx;
  if(adr < 0x4000) return m->ram[adr & 0x1FFF];
  if(adr < 0x6000) return ym2612_read_status(&m->ym);
  if(adr < 0x8000) return 0xFF;
  uint32_t a = ((uint32_t) m->bank << 15) | (adr & 0x7FFF);
  return a < m->romSize ? m->rom[a] : 0xFF;
}

static void bus_write(void* ctx, uint16_t adr, uint8_t val) {
  MdMusic* m = ctx;
  if(adr < 0x4000) m->ram[adr & 0x1FFF] = val;
  else if(adr < 0x6000) ym2612_write(&m->ym, adr & 3, val);
  else if(adr < 0x6100) m->bank = (uint16_t) (((m->bank >> 1) | ((val & 1) << 8)) & 0x1FF);
  else if(adr >= 0x7F10 && adr < 0x7F18 && (adr & 1)) psg_write(&m->psg, val);
}

static uint8_t port_in(void* ctx, uint16_t port) { (void) ctx; (void) port; return 0xFF; }
static void port_out(void* ctx, uint16_t port, uint8_t val) { (void) ctx; (void) port; (void) val; }

static bool is_driver(const uint8_t* rom, size_t size) {
  static const char kName[] = "Genesis Music / FX by Sound Images";
  if(size < kMusicData + 0x100 || size < kDriverRom + kDriverSize) return false;
  return memcmp(rom + kDriverRom + 8, kName, sizeof(kName) - 1) == 0 &&
    memcmp(rom + 0x120, "TOP GEAR 2", 10) == 0;
}

MdMusic* md_music_create(const uint8_t* rom, size_t size) {
  if(rom == NULL || !is_driver(rom, size)) return NULL;
  MdMusic* m = calloc(1, sizeof(MdMusic));
  if(m == NULL) return NULL;
  m->rom = malloc(size);
  if(m->rom == NULL) { free(m); return NULL; }
  memcpy(m->rom, rom, size);
  m->romSize = size;
  memcpy(m->ram, rom + kDriverRom, kDriverSize);
  m->ram[kDataAdr] = (uint8_t) kMusicData;
  m->ram[kDataAdr + 1] = (uint8_t) (kMusicData >> 8);
  m->ram[kDataAdr + 2] = (uint8_t) (kMusicData >> 16);
  m->ram[kDataAdr + 3] = 0;
  m->z80.ctx = m;
  m->z80.read = bus_read;
  m->z80.write = bus_write;
  m->z80.in = port_in;
  m->z80.out = port_out;
  z80_reset(&m->z80);
  ym2612_reset(&m->ym);
  psg_reset(&m->psg, PSG_CLOCK_NTSC, YM_RATE);
  m->frameLeft = Z80_CLOCK / FRAME_RATE;
  return m;
}

void md_music_free(MdMusic* m) {
  if(m == NULL) return;
  free(m->rom);
  free(m);
}

void md_music_play(MdMusic* m, int song) {
  if(m == NULL || song == m->song) return;
  m->song = song;
  m->ram[kSong] = song > 0 ? (uint8_t) song : 0xFF;
  m->ram[kAnswer] = 0;
}

int md_music_song(const MdMusic* m) { return m ? m->song : 0; }

void md_music_pause(MdMusic* m, bool paused) {
  if(m == NULL || paused == m->paused) return;
  m->paused = paused;
  m->ram[kPause] = paused ? 1 : 0;
}

// One YM2612 sample's worth of the sound half: the Z80 up to it, then the chips.
static void step(MdMusic* m, int* l, int* r) {
  m->z80Debt += Z80_CLOCK / YM_RATE;
  while(m->z80Debt > 0) {
    int c = z80_step(&m->z80);
    m->z80Debt -= c;
    m->frameLeft -= c;
    if(m->intLeft > 0) {
      m->intLeft -= c;
      if(m->intLeft <= 0) m->z80.intLine = false;
    }
    if(m->frameLeft <= 0) {
      m->frameLeft += Z80_CLOCK / FRAME_RATE;
      m->z80.intLine = true;
      m->intLeft = INT_CYCLES;
    }
  }
  ym2612_tick(&m->ym, l, r);
  int p = psg_sample(&m->psg);
  // The YM2612's six channels sum to about +-49k, the PSG's four to about +-8k: the Mega
  // Drive mixes the PSG a little under the FM.
  *l = *l / 3 + p / 2;
  *r = *r / 3 + p / 2;
}

static int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

// Mixed with the other game's sound and made loud, the peaks would clip: above a knee they're
// bent smoothly towards full scale instead.
static int limit16(double v) {
  const double knee = 20000.0, room = 32767.0 - knee;
  double a = fabs(v);
  if(a <= knee) return (int) v;
  a = knee + room * tanh((a - knee) / room);
  return clamp16((int) (v < 0 ? -a : a));
}

static void produce(MdMusic* m, int16_t* stereo, int frames, int rate, float gain, bool add, float under) {
  double advance = YM_RATE / rate;
  for(int i = 0; i < frames; i++) {
    m->pos += advance;
    while(m->pos >= 1.0) {
      m->pos -= 1.0;
      m->prevL = m->curL;
      m->prevR = m->curR;
      step(m, &m->curL, &m->curR);
    }
    double t = m->pos;
    double l = (m->prevL + (m->curL - m->prevL) * t) * gain;
    double r = (m->prevR + (m->curR - m->prevR) * t) * gain;
    if(add) {
      l += stereo[2 * i] * under;
      r += stereo[2 * i + 1] * under;
    }
    stereo[2 * i] = (int16_t) limit16(l);
    stereo[2 * i + 1] = (int16_t) limit16(r);
  }
}

void md_music_mix(MdMusic* m, int16_t* stereo, int frames, int rate, float gain, float under) {
  if(m == NULL || frames <= 0 || rate <= 0) return;
  produce(m, stereo, frames, rate, gain, true, under);
}

void md_music_render(MdMusic* m, int16_t* stereo, int frames, int rate) {
  if(m == NULL || frames <= 0 || rate <= 0) return;
  produce(m, stereo, frames, rate, 1.0f, false, 0.0f);
}

// Saving: the whole state but the ROM copy and the Z80's links back here.
#if UINTPTR_MAX == UINT64_MAX
_Static_assert(sizeof(MdMusic) == 9944, "the saved championships have it (md_tg2_save_state)");
#endif
int md_music_save(const MdMusic* m, uint8_t* data) {
  if(data) memcpy(data, m, sizeof *m);
  return (int) sizeof *m;
}

bool md_music_load(MdMusic* m, const uint8_t* data, int size) {
  if(size != (int) sizeof *m) return false;
  uint8_t* rom = m->rom;
  size_t romSize = m->romSize;
  memcpy(m, data, sizeof *m);
  m->rom = rom;
  m->romSize = romSize;
  m->z80.ctx = m;
  m->z80.read = bus_read;
  m->z80.write = bus_write;
  m->z80.in = port_in;
  m->z80.out = port_out;
  return true;
}
