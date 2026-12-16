// A Mega Drive, as far as the 68000 can tell (see md.h).
//
// The memory map and the I/O ports follow the public documentation of the console: the
// Sega Genesis hardware manual for the map and the control pad ports, and the notes on the
// VDP status register collected at
//   http://gendev.spritesmind.net/forum/viewtopic.php?f=22&t=740
// for its ten bits. Not derived from any emulator source.
//
// What is here now is the map, the VDP's registers, memories and status, the vertical and
// horizontal interrupts and the pad ports. The picture is not composed: md_headless only
// wants to know how far the game's own code gets.

#include "md.h"

#include <stdlib.h>
#include <stddef.h>
#include <string.h>

#define ROM_END 0x400000
#define Z80_SPACE 0xA00000
#define IO_SPACE 0xA10000
#define Z80_BUS 0xA11100
#define Z80_RESET 0xA11200
#define VDP_SPACE 0xC00000
#define PSG_SPACE 0xC00000
#define RAM_START 0xE00000
#define PAD_TIMEOUT_CLOCKS 11500  // about 1.5 ms at 7.67 MHz; the six button state resets

// ---------------------------------------------------------------------------
// The bus

static uint16_t romWord(Md* md, uint32_t a) {
  if(md->romSize < 2) return 0;
  // Cartridges mirror the ROM over the window when its size is a power of two, which is
  // what this one is.
  uint32_t mask = (md->romSize & (md->romSize - 1)) == 0 ? (uint32_t) md->romSize - 1 : 0xFFFFFF;
  uint32_t o = a & mask;
  if(o + 1 >= md->romSize) return 0;
  return (uint16_t) ((md->rom[o] << 8) | md->rom[o + 1]);
}

static uint16_t ramWord(Md* md, uint32_t a) { return (uint16_t) ((md->ram[a] << 8) | md->ram[a + 1]); }

static void ramWrite(Md* md, uint32_t a, uint16_t v) {
  md->ram[a] = (uint8_t) (v >> 8);
  md->ram[a + 1] = (uint8_t) v;
}

// The 24-bit address seen by the 68000 can address the VDP's data or control port, the
// H/V counter, the PSG in bytes, the pads, or the Z80's bus. The PSG sits at the odd bytes
// of $C00010-$C00017, not in the H/V counter's range at $C00008-$C0000F.
static bool vdpDataAdr(uint32_t a) { return a >= VDP_SPACE && a <= VDP_SPACE + 3; }
static bool vdpControlAdr(uint32_t a) { return a >= VDP_SPACE + 4 && a <= VDP_SPACE + 7; }
static bool hvAdr(uint32_t a) { return a >= VDP_SPACE + 8 && a <= VDP_SPACE + 0x0F; }
static bool psgAdr(uint32_t a) {
  return a >= PSG_SPACE + 0x11 && a <= PSG_SPACE + 0x17 && (a & 1) != 0;
}

// ---------------------------------------------------------------------------
// The control pad ports. The six button pad is read through TH; its counter advances on
// every low to high edge and resets after a short pause.

static void padResetIfIdle(Md* md, int i) {
  MdPad* p = &md->pad[i];
  if(md->clocks - p->lastChange > PAD_TIMEOUT_CLOCKS) {
    p->counter = 0;
    p->lastChange = md->clocks;
  }
}

static void padSetTh(Md* md, int i, bool th) {
  MdPad* p = &md->pad[i];
  padResetIfIdle(md, i);
  if(p->th != th) {
    if(th) p->counter = (uint8_t) ((p->counter + 1) & 7);
    p->lastChange = md->clocks;
    p->th = th;
  }
}

// A six button pad, backwards compatible with three button reads. With TH high the lines
// carry C, B, Right, Left, Down and Up; with TH low they carry Start, A, two low presence
// bits and Down and Up. In the third state the low read is the six button signature and
// the high read has Z, Y, X and Mode on the low four lines.
static uint8_t padRead(Md* md, int i) {
  padResetIfIdle(md, i);
  MdPad* p = &md->pad[i];
  uint16_t b = md->padButtons[i];
  uint8_t v;
  if(p->th) {
    if(p->counter == 3) {
      v = 0x7F;                  // TH, C and B as usual; Z, Y, X and Mode on the low four lines
      if(b & MD_C) v &= (uint8_t) ~0x20u;
      if(b & MD_B) v &= (uint8_t) ~0x10u;
      if(b & MD_Z) v &= (uint8_t) ~0x01u;
      if(b & MD_Y) v &= (uint8_t) ~0x02u;
      if(b & MD_X) v &= (uint8_t) ~0x04u;
      if(b & MD_MODE) v &= (uint8_t) ~0x08u;
    } else {
      v = 0x7F;                  // C, B, Right, Left, Down and Up
      if(b & MD_C) v &= (uint8_t) ~0x20u;
      if(b & MD_B) v &= (uint8_t) ~0x10u;
      if(b & MD_RIGHT) v &= (uint8_t) ~0x08u;
      if(b & MD_LEFT) v &= (uint8_t) ~0x04u;
      if(b & MD_DOWN) v &= (uint8_t) ~0x02u;
      if(b & MD_UP) v &= (uint8_t) ~0x01u;
    }
  } else if(p->counter == 2) {
    v = 0x30;                    // the six button signature: the low four lines are low
    if(b & MD_START) v &= (uint8_t) ~0x20u;
    if(b & MD_A) v &= (uint8_t) ~0x10u;
  } else if(p->counter == 3) {
    v = 0x3F;                    // the next low read keeps those four lines high
    if(b & MD_START) v &= (uint8_t) ~0x20u;
    if(b & MD_A) v &= (uint8_t) ~0x10u;
  } else {
    v = 0x33;                    // normal low read: Start, A, two low bits, Down and Up
    if(b & MD_START) v &= (uint8_t) ~0x20u;
    if(b & MD_A) v &= (uint8_t) ~0x10u;
    if(b & MD_DOWN) v &= (uint8_t) ~0x02u;
    if(b & MD_UP) v &= (uint8_t) ~0x01u;
  }
  return v;
}

// ---------------------------------------------------------------------------
// The VDP

// Now, in master clocks, counting a wait the 68000 has ahead of it.
static uint64_t nowMclk(const Md* md) {
  return (md->clocks + (uint64_t) (md->dmaStall > 0 ? md->dmaStall : 0)) * 7;
}

// How many of the data port's last writes are still in the VDP's queue (vdpDataWrite).
static int fifoPending(const Md* md) {
  uint64_t now = nowMclk(md);
  int n = 0;
  for(int i = 0; i < 4; i++) n += md->fifoDone[i] > now;
  return n;
}

uint16_t md_status(const Md* md) {
  int pending = fifoPending(md);
  uint16_t st = pending == 0 ? MD_ST_FIFO_EMPTY : pending == 4 ? MD_ST_FIFO_FULL : 0;
  if(md->vintPending) st |= MD_ST_VINT;
  if(md->vdp.vblank) st |= MD_ST_VBLANK;
  if(md->dmaBusy) st |= MD_ST_DMA;
  if(md->frame & 1) st |= MD_ST_ODD_FRAME;
  return st;
}

// One word of a DMA, straight into the memory the command named.
static void dmaWrite(Md* md, uint16_t adr, uint16_t v) {
  MdVdp* vdp = &md->vdp;
  switch(vdp->code & 0x0F) {
    case 1:
      vdp->vram[adr] = (uint8_t) (v >> 8);
      vdp->vram[(uint16_t) (adr + 1)] = (uint8_t) v;
      break;
    case 3: {
      uint16_t o = (uint16_t) (adr & 0x7E);
      vdp->cram[o] = (uint8_t) (v >> 8);
      vdp->cram[o + 1] = (uint8_t) v;
      break;
    }
    case 5: {
      uint16_t o = (uint16_t) ((adr % 0x50) & 0x7E);
      vdp->vsram[o] = (uint8_t) (v >> 8);
      vdp->vsram[o + 1] = (uint8_t) v;
      break;
    }
    default: break;
  }
}

// A DMA fill writes one byte per step, at the other lane of the word the address names.
// Only the VRAM case was checked against the documentation; CRAM and VSRAM fills are rare
// and stay as they are, visible through dmaHook if the game ever uses them.
static void dmaFillByte(Md* md, uint16_t adr, uint8_t v) {
  MdVdp* vdp = &md->vdp;
  switch(vdp->code & 0x0F) {
    case 1: vdp->vram[adr ^ 1] = v; break;
    case 3: {
      uint16_t o = (uint16_t) ((adr ^ 1) & 0x7E);
      vdp->cram[o] = v;
      break;
    }
    case 5: {
      uint16_t o = (uint16_t) (((adr ^ 1) % 0x50) & 0x7E);
      vdp->vsram[o] = v;
      break;
    }
    default: break;
  }
}

// The transfer itself. Register 23 bit 7 starts a fill; otherwise the source is a 68000
// address split over registers 21 (bits 1-8), 22 (bits 9-16) and the low seven bits of 23
// (bits 17-23), which is how the game's own routine at $1120 sets it up. The length is in
// registers 19 and 20: words for a transfer from the 68000, bytes for a copy or a fill.
// How long a DMA takes from now: the VDP gets a number of access slots on each line, 16 in
// H32 and 18 in H40 while it draws, 167 and 205 in the blanking or with the display off.
// A word from the 68000's memory takes two slots in VRAM and one in CRAM or VSRAM, a fill
// byte one, a copied byte two. (The figures of the public VDP notes, checked against the
// reference with test ROMs.) In 68000 clocks, counted on master clocks (3420 a line).
static int dmaTime(Md* md, uint32_t slots) {
  bool h40 = (md->vdp.reg[12] & 0x01) != 0;
  bool on = (md->vdp.reg[1] & 0x40) != 0;
  int line = md->vdp.line;
  uint64_t pos = (uint64_t) md->vdp.lineClock * 7, mclk = 0;
  if(pos > 3420) pos = 3420;
  for(int guard = 0; slots > 0 && guard < 100000; guard++) {
    // The last line works as a drawn one: the VDP readies the first line's sprites there.
    bool blank = !on || (line >= MD_VINT_LINE && line < MD_LINES - 1);
    uint32_t rate = blank ? (h40 ? 205 : 167) : (h40 ? 18 : 16);
    uint64_t room = (3420 - pos) * rate / 3420;
    if(slots <= room) { mclk += ((uint64_t) slots * 3420 + rate - 1) / rate; break; }
    slots -= (uint32_t) room;
    mclk += 3420 - pos;
    pos = 0;
    line = (line + 1) % MD_LINES;
  }
  return (int) ((mclk + 6) / 7);
}

static void runDma(Md* md, bool fillNow, uint16_t fillValue) {
  MdVdp* vdp = &md->vdp;
  uint32_t len = ((uint32_t) vdp->reg[20] << 8) | vdp->reg[19];
  int inc = vdp->reg[15];   // the same step for every destination; zero holds the address
  if(len == 0) len = 0x10000;
  bool copy = (vdp->reg[23] & 0xC0) == 0xC0;
  bool fill = !copy && (vdp->reg[23] & 0x80) != 0;
  uint32_t src = fill ? 0 : (((uint32_t) (vdp->reg[23] & 0x7F) << 17) |
    ((uint32_t) vdp->reg[22] << 9) | ((uint32_t) vdp->reg[21] << 1));
  if(md->dmaHook) md->dmaHook(md->dmaCtx, md, src, len, vdp->adr, fill);
  if(copy) {
    // A copy uses registers 21 and 22 as the source VRAM address and the command address
    // as the destination; both move one byte per step.
    uint16_t s = (uint16_t) (((uint32_t) vdp->reg[22] << 9) | ((uint32_t) vdp->reg[21] << 1));
    uint16_t d = vdp->adr;
    for(uint32_t i = 0; i < len; i++) {
      vdp->vram[d] = vdp->vram[s];
      s = (uint16_t) (s + inc);
      d = (uint16_t) (d + inc);
    }
    vdp->adr = d;
    md->dmaFillPending = false;
    md->dmaBusyLeft = dmaTime(md, len * 2);
    md->dmaBusy = true;
    return;
  }
  if(fill) {
    if(!fillNow) { md->dmaFillPending = true; return; }
    // The word that triggers the fill is written normally and does not count in the length.
    dmaWrite(md, vdp->adr, fillValue);
    vdp->adr = (uint16_t) (vdp->adr + inc);
    uint16_t a = vdp->adr;
    for(uint32_t i = 0; i < len; i++) {
      dmaFillByte(md, a, (uint8_t) (fillValue >> 8));
      a = (uint16_t) (a + inc);
    }
    vdp->adr = a;
    md->dmaFillPending = false;
    md->dmaBusyLeft = dmaTime(md, len);
    md->dmaBusy = true;
    return;
  }
  // From the 68000's memory: the 68000 waits off the bus until the last word is in.
  md->dmaStall += dmaTime(md, (vdp->code & 0x0F) == 0x01 ? len * 2 : len);
  uint16_t a = vdp->adr;
  for(uint32_t i = 0; i < len; i++) {
    dmaWrite(md, a, md_read16(md, src));
    src += 2;
    a = (uint16_t) (a + inc);
  }
  vdp->adr = a;
  md->dmaFillPending = false;
}

static void vdpAdvance(Md* md) {
  int inc = md->vdp.reg[15];
  if(inc == 0) inc = 0;
  md->vdp.adr = (uint16_t) (md->vdp.adr + inc);
}

// The data port's writes go through a queue of four, which empties at the VDP's access slots
// (dmaTime's rates: a VRAM word two slots, a CRAM or VSRAM word one). A write to a full queue
// holds the 68000 until the oldest is through. Slow only while the display is drawn.
static bool slotBlank(const Md* md) {
  return !(md->vdp.reg[1] & 0x40) || (md->vdp.line >= MD_VINT_LINE && md->vdp.line < MD_LINES - 1);
}

static void fifoPush(Md* md) {
  bool h40 = (md->vdp.reg[12] & 0x01) != 0;
  uint32_t rate = slotBlank(md) ? (h40 ? 205 : 167) : (h40 ? 18 : 16);
  uint32_t slots = (md->vdp.code & 0x0F) == 0x01 ? 2 : 1;
  uint64_t now = nowMclk(md);
  // The oldest entry (the earliest to finish) makes room; the 68000 waits for it if needed.
  int oldest = 0, newest = 0;
  for(int i = 1; i < 4; i++) {
    if(md->fifoDone[i] < md->fifoDone[oldest]) oldest = i;
    if(md->fifoDone[i] > md->fifoDone[newest]) newest = i;
  }
  if(md->fifoDone[oldest] > now) {
    uint64_t wait = md->fifoDone[oldest] - now;
    md->dmaStall += (int) ((wait + 6) / 7);
    now = md->fifoDone[oldest];
  }
  uint64_t start = md->fifoDone[newest] > now ? md->fifoDone[newest] : now;
  md->fifoDone[oldest] = start + (uint64_t) slots * 3420 / rate;
}

static void vdpDataWrite(Md* md, uint16_t v) {
  MdVdp* vdp = &md->vdp;
  if(!slotBlank(md)) fifoPush(md);
  md->dataWrites++;
  md->writesTo[md->vdp.code & 7]++;
  if(md->dmaFillPending) {
    runDma(md, true, v);
    return;
  }
  switch(vdp->code & 0x0F) {
    case 1: // VRAM
      vdp->vram[vdp->adr] = (uint8_t) (v >> 8);
      vdp->vram[(uint16_t) (vdp->adr + 1)] = (uint8_t) v;
      break;
    case 3: { // CRAM: a word per colour, the address counts in bytes
      uint16_t o = (uint16_t) (vdp->adr & 0x7E);
      vdp->cram[o] = (uint8_t) (v >> 8);
      vdp->cram[o + 1] = (uint8_t) v;
      break;
    }
    case 5: { // VSRAM: 80 bytes, and the address wraps at the end
      uint16_t o = (uint16_t) ((vdp->adr % 0x50) & 0x7E);
      vdp->vsram[o] = (uint8_t) (v >> 8);
      vdp->vsram[o + 1] = (uint8_t) v;
      break;
    }
    default: break; // a read command: nothing to write
  }
  vdpAdvance(md);
}

static uint16_t vdpDataRead(Md* md) {
  MdVdp* vdp = &md->vdp;
  uint16_t v = 0;
  switch(vdp->code & 0x0F) {
    case 0: v = (uint16_t) ((vdp->vram[vdp->adr] << 8) | vdp->vram[(uint16_t) (vdp->adr + 1)]); break;
    case 8: { uint16_t o = (uint16_t) (vdp->adr & 0x7E); v = (uint16_t) ((vdp->cram[o] << 8) | vdp->cram[o + 1]); break; }
    case 4: { uint16_t o = (uint16_t) ((vdp->adr % 0x50) & 0x7E); v = (uint16_t) ((vdp->vsram[o] << 8) | vdp->vsram[o + 1]); break; }
    default: break;
  }
  vdpAdvance(md);
  return v;
}

static void updateIrq(Md* md);

static void vdpControlWrite(Md* md, uint16_t v) {
  MdVdp* vdp = &md->vdp;
  if(!vdp->latchFull) {
    // The word goes into the low half of the address and code registers as it comes, a register
    // write too: that leaves a code (binary 10) no data write has, so data sent after one without
    // a new address goes nowhere. (Top Gear 2's menu for two does it after each palette: a
    // scroll value of its line interrupt would become the backdrop's colour.)
    vdp->code = (uint8_t) ((vdp->code & 0x3C) | (v >> 14));
    vdp->adr = (uint16_t) ((vdp->adr & 0xC000) | (v & 0x3FFF));
    if((v & 0xC000) == 0x8000) {
      // A register write: 1000 rrrr dddddddd
      int r = (v >> 8) & 0x1F;
      if(r < 24) vdp->reg[r] = (uint8_t) v;
      if(r == 0 || r == 1) updateIrq(md);
      return;
    }
    vdp->latch = v;
    vdp->latchFull = true;
    return;
  }
  uint8_t code = (uint8_t) (((vdp->latch >> 14) & 3) | ((v >> 2) & 0x3C));
  uint16_t adr = (uint16_t) ((vdp->latch & 0x3FFF) | ((v & 3) << 14));
  vdp->latchFull = false;
  vdp->code = code;
  vdp->adr = adr;
  // A DMA needs the command's CD5 bit and register 1's M1 bit. A fill waits for its data word
  // on the data port; a transfer or a copy runs now.
  if((code & 0x20) && (vdp->reg[1] & 0x10)) {
    md->dmaCommands++;
    runDma(md, false, 0);
  }
}

// ---------------------------------------------------------------------------
// The other ports

// The I/O registers sit on the odd bytes; an even address reads the same register. A data
// port reads its latch on the lines its control register makes outputs (and on bit 7), and
// what comes in on the others: the pads in the first two ports, nothing (lines pulled
// high) in the expansion port. The serial registers are not emulated: they read as at
// power-on.
static uint8_t ioRead(Md* md, uint32_t a) {
  int reg = (int) (a & 0x1E) | 1;
  if(reg >= 0x03 && reg <= 0x07) {
    int i = (reg - 0x03) / 2;
    uint8_t in = 0x7F;
    if(i < 2) md->padReads[i]++;
    if(i < 2) in = padRead(md, i);
    uint8_t ctrl = md->ioCtrl[i];
    return (uint8_t) ((md->ioData[i] & (ctrl | 0x80)) | (in & ~ctrl & 0x7F));
  }
  switch(reg) {
    case 0x01: return 0xA0;                 // version: overseas, NTSC, no expansion unit, version 0
    case 0x09: case 0x0B: case 0x0D: return md->ioCtrl[(reg - 0x09) / 2];
    case 0x0F: case 0x15: return 0xFF;      // serial transmit data
    case 0x1B: return 0xFB;
    default: return 0x00;                   // serial receive data and control
  }
}

// TH, the line a pad's six button counter follows: the latch's bit 6 when the 68000 drives
// it, pulled high when it doesn't.
static void ioUpdateTh(Md* md, int i) {
  bool driven = (md->ioCtrl[i] & 0x40) != 0;
  padSetTh(md, i, !driven || (md->ioData[i] & 0x40) != 0);
}

static void ioWrite(Md* md, uint32_t a, uint8_t v) {
  int reg = (int) (a & 0x1E) | 1;
  if(reg >= 0x03 && reg <= 0x07) md->ioData[(reg - 0x03) / 2] = v;
  else if(reg >= 0x09 && reg <= 0x0D) md->ioCtrl[(reg - 0x09) / 2] = v;
  else return;
  int i = (reg - 0x03) / 2 % 3;
  if(i < 2) ioUpdateTh(md, i);
}

static uint8_t vCounter(int line) {
  // NTSC V28: $00-$EA on the first 235 lines, then back at $E5 for the last 27 lines.
  return (uint8_t) (line <= 0xEA ? line : line - 6);
}

static uint8_t hCounter(const Md* md) {
  // The 68000's line is 488 clocks; the H counter spans 171 values in H32 and 210 in H40.
  // Scaling the clocks already spent on the line is a cheap approximation.
  int total = (md->vdp.reg[12] & 0x01) ? 210 : 171;
  uint32_t h = (uint32_t) (((uint64_t) md->vdp.lineClock * (uint32_t) total) / MD_CLOCKS_PER_LINE);
  return (uint8_t) (h & 0xFF);
}

// ---------------------------------------------------------------------------
// The sound half
//
// The Z80 runs at 7/15 of the 68000's clock and sees its 8 KB at $0000-$3FFF, the YM2612 at
// $4000-$5FFF, the bank register at $6000 (nine writes of bit 0 name a 32 KB step of the
// 68000's space), the PSG at $7F11 and that bank at $8000-$FFFF. The 68000 sees the same
// $0000-$7FFF at $A00000 while it holds the Z80's bus. The YM2612 makes a sample every 144
// 68000 clocks; the Z80's interrupt comes with the vertical blank and lasts about a line.

#define AUDIO_MAX 65536

static void soundOut(Md* md, int l, int r) {
  if(md->audioLen >= md->audioCap) {
    if(md->audioCap < AUDIO_MAX) {
      int cap = md->audioCap ? md->audioCap * 2 : 4096;
      int16_t* a = realloc(md->audio, (size_t) cap * 2 * sizeof(int16_t));
      if(a == NULL) return;
      md->audio = a;
      md->audioCap = cap;
    } else {
      // Nobody is taking the sound: keep the newer half.
      int keep = md->audioLen / 2;
      memmove(md->audio, md->audio + (size_t) (md->audioLen - keep) * 2, (size_t) keep * 2 * sizeof(int16_t));
      md->audioLen = keep;
    }
  }
  l = l < -32768 ? -32768 : l > 32767 ? 32767 : l;
  r = r < -32768 ? -32768 : r > 32767 ? 32767 : r;
  md->audio[md->audioLen * 2] = (int16_t) l;
  md->audio[md->audioLen * 2 + 1] = (int16_t) r;
  md->audioLen++;
}

int md_takeAudio(Md* md, int16_t* out, int max) {
  int n = md->audioLen < max ? md->audioLen : max;
  memcpy(out, md->audio, (size_t) n * 2 * sizeof(int16_t));
  memmove(md->audio, md->audio + (size_t) n * 2, (size_t) (md->audioLen - n) * 2 * sizeof(int16_t));
  md->audioLen -= n;
  return n;
}

static bool inZ80Space(uint32_t a) { return a >= Z80_SPACE && a < Z80_SPACE + 0x10000; }

static void bankWrite(Md* md, uint8_t v) {
  md->zbank = (uint16_t) (((md->zbank >> 1) | ((v & 1) << 8)) & 0x1FF);
}

static uint8_t z80Read(void* ctx, uint16_t a) {
  Md* md = ctx;
  if(a < 0x4000) return md->zram[a & 0x1FFF];
  if(a < 0x6000) return ym2612_read_status(&md->ym);
  if(a < 0x8000) return 0xFF;
  uint32_t t = ((uint32_t) md->zbank << 15) | (a & 0x7FFF);
  if(inZ80Space(t)) return 0xFF;  // the Z80 reading its own space through the bank hangs a real one
  return md_read8(md, t);
}

static void z80Write(void* ctx, uint16_t a, uint8_t v) {
  Md* md = ctx;
  if(a < 0x4000) md->zram[a & 0x1FFF] = v;
  else if(a < 0x6000) ym2612_write(&md->ym, a & 3, v);
  else if(a < 0x6100) bankWrite(md, v);
  else if(a >= 0x7F10 && a < 0x7F18 && (a & 1)) psg_write(&md->psg, v);
  else if(a >= 0x8000) {
    uint32_t t = ((uint32_t) md->zbank << 15) | (a & 0x7FFF);
    if(!inZ80Space(t)) md_write8(md, t, v);
  }
}

static uint8_t z80PortIn(void* ctx, uint16_t port) { (void) ctx; (void) port; return 0xFF; }
static void z80PortOut(void* ctx, uint16_t port, uint8_t v) { (void) ctx; (void) port; (void) v; }

// Brings the sound half up to the 68000's clock.
static void soundSync(Md* md) {
  while(md->soundClock < md->clocks) {
    uint64_t left = md->clocks - md->soundClock;
    int n = YM2612_CLOCKS_PER_SAMPLE - md->ymPhase;
    if((uint64_t) n > left) n = (int) left;
    if(md->z80IntLeft > 0) {
      md->z80IntLeft -= n;
      if(md->z80IntLeft <= 0) md->z80.intLine = false;
    }
    if(!md->z80ResetHeld && !md->z80BusRequested) {
      md->z80Owed += n * 7;
      while(md->z80Owed > 0) md->z80Owed -= z80_step(&md->z80) * 15;
    }
    md->soundClock += (uint64_t) n;
    md->ymPhase += n;
    if(md->ymPhase >= YM2612_CLOCKS_PER_SAMPLE) {
      md->ymPhase = 0;
      int l = 0, r = 0;
      if(!md->z80ResetHeld) ym2612_tick(&md->ym, &l, &r);
      int p = psg_sample(&md->psg);
      // The YM2612's six channels sum to about +-49k, the PSG's four to about +-8k: the PSG
      // goes in a little under the FM, as md_music mixes them.
      soundOut(md, l / 3 + p / 2, r / 3 + p / 2);
    }
  }
}

// The 68000's view of the Z80's space ($A00000-$A0FFFF): bytes, the same on both halves of a
// word. Each access holds the 68000 one clock more (measured against the reference).
static uint8_t z80SpaceRead(Md* md, uint32_t a) {
  md->dmaStall += 1;
  soundSync(md);
  md->z80Reads++;
  uint16_t o = (uint16_t) (a & 0x7FFF);
  if(o < 0x4000) return md->zram[o & 0x1FFF];
  if(o < 0x6000) return ym2612_read_status(&md->ym);
  return 0xFF;
}

static void z80SpaceWrite(Md* md, uint32_t a, uint8_t v) {
  md->dmaStall += 1;
  soundSync(md);
  uint16_t o = (uint16_t) (a & 0x7FFF);
  if(o < 0x4000) md->zram[o & 0x1FFF] = v;
  else if(o < 0x6000) ym2612_write(&md->ym, o & 3, v);
  else if(o < 0x6100) bankWrite(md, v);
  else if(o >= 0x7F10 && o < 0x7F18 && (o & 1)) psg_write(&md->psg, v);
}

static void busRequest(Md* md, bool on) {
  soundSync(md);
  md->z80BusRequested = on;
}

// Bit 8 at $A11200: 0 holds the Z80 (and the YM2612) in reset, 1 lets it run from the start.
static void resetLine(Md* md, bool held) {
  soundSync(md);
  if(held && !md->z80ResetHeld) ym2612_reset(&md->ym);
  if(!held && md->z80ResetHeld) {
    z80_reset(&md->z80);
    md->zbank = 0;
    md->z80Owed = 0;
  }
  md->z80ResetHeld = held;
}

static void psgWrite(Md* md, uint8_t v) {
  soundSync(md);
  psg_write(&md->psg, v);
}

uint16_t md_read16(Md* md, uint32_t adr) {
  uint32_t a = adr & 0xFFFFFF;
  if(a < ROM_END) return romWord(md, a);
  if(a >= RAM_START) return ramWord(md, a & 0xFFFF);
  if(vdpDataAdr(a)) return vdpDataRead(md);
  if(vdpControlAdr(a)) return md_status(md);
  if(hvAdr(a)) return (uint16_t) ((vCounter(md->vdp.line) << 8) | hCounter(md));
  if(psgAdr(a) || psgAdr(a + 1)) return 0xFFFF; // the PSG is write only
  if(a >= IO_SPACE && a < IO_SPACE + 0x20) { uint8_t v = ioRead(md, a); return (uint16_t) (v << 8 | v); }
  // Bit 8 of $A11100 reads 0 while the 68000 holds the Z80's bus.
  if(a >= Z80_BUS && a < Z80_BUS + 2) return md->z80BusRequested ? 0x0000 : 0x0100;
  if(a >= Z80_RESET && a < Z80_RESET + 2) return md->z80ResetHeld ? 0x0000 : 0x0100;
  if(inZ80Space(a)) { uint8_t b = z80SpaceRead(md, a); return (uint16_t) (b << 8 | b); }
  return 0;
}

void md_write16(Md* md, uint32_t adr, uint16_t val) {
  uint32_t a = adr & 0xFFFFFF;
  if(a >= RAM_START) { ramWrite(md, a & 0xFFFF, val); return; }
  if(a < ROM_END) return; // writes to the cartridge go nowhere on a plain one
  if(vdpDataAdr(a)) { vdpDataWrite(md, val); return; }
  if(vdpControlAdr(a)) { vdpControlWrite(md, val); return; }
  if(psgAdr(a)) { psgWrite(md, (uint8_t) (val >> 8)); return; }
  if(!(a & 1) && psgAdr(a + 1)) { psgWrite(md, (uint8_t) val); return; }
  if(a >= IO_SPACE && a < IO_SPACE + 0x20) { ioWrite(md, a, (uint8_t) val); return; }
  if(a >= Z80_BUS && a < Z80_BUS + 2) { busRequest(md, (val & 0x0100) != 0); return; }
  if(a >= Z80_RESET && a < Z80_RESET + 2) { resetLine(md, (val & 0x0100) == 0); return; }
  if(inZ80Space(a)) { z80SpaceWrite(md, a, (uint8_t) (val >> 8)); return; }  // the high byte
}

uint8_t md_read8(Md* md, uint32_t adr) {
  uint32_t a = adr & 0xFFFFFF;
  if(a < ROM_END) {
    uint16_t w = romWord(md, a & ~1u);
    return (a & 1) ? (uint8_t) w : (uint8_t) (w >> 8);
  }
  if(a >= RAM_START) return md->ram[a & 0xFFFF];
  if(a >= IO_SPACE && a < IO_SPACE + 0x20) return ioRead(md, a);
  // The Z80's space is bytes: an odd address is its own byte, not the low half of the even
  // one's word (the music driver answers which song it plays at $A00081, next to the
  // request at $A00080).
  if(inZ80Space(a)) return z80SpaceRead(md, a);
  {
    uint16_t w = md_read16(md, a & ~1u);
    return (a & 1) ? (uint8_t) w : (uint8_t) (w >> 8);
  }
}

void md_write8(Md* md, uint32_t adr, uint8_t val) {
  uint32_t a = adr & 0xFFFFFF;
  if(a >= RAM_START) { md->ram[a & 0xFFFF] = val; return; }
  if(a < ROM_END) return;
  if(a >= IO_SPACE && a < IO_SPACE + 0x20) { ioWrite(md, a, val); return; }
  // A byte written to either VDP port reaches both halves of its word; going through the
  // word path instead would read the VRAM and move the address before writing.
  if(vdpDataAdr(a)) { vdpDataWrite(md, (uint16_t) ((val << 8) | val)); return; }
  if(vdpControlAdr(a)) { vdpControlWrite(md, (uint16_t) ((val << 8) | val)); return; }
  if(hvAdr(a)) return;   // the counter is read only
  if(a >= PSG_SPACE + 0x10 && a <= PSG_SPACE + 0x17) {
    if(psgAdr(a)) psgWrite(md, val);
    return;
  }
  if(inZ80Space(a)) { z80SpaceWrite(md, a, val); return; }
  // The bus and reset bits are bit 8, the even byte's bit 0.
  if(a == Z80_BUS) { busRequest(md, (val & 1) != 0); return; }
  if(a == Z80_RESET) { resetLine(md, (val & 1) == 0); return; }
  if(a == Z80_BUS + 1 || a == Z80_RESET + 1) return;
  {
    uint16_t w = md_read16(md, a & ~1u);
    if(a & 1) w = (uint16_t) ((w & 0xFF00) | val);
    else w = (uint16_t) ((w & 0x00FF) | ((uint16_t) val << 8));
    md_write16(md, a & ~1u, w);
  }
}

// ---------------------------------------------------------------------------
// Interrupts

// Register 1 bit 5 enables the vertical interrupt, register 0 bit 4 the horizontal one. A
// request waiting when the enable goes on is taken straight away, which is why every write to
// those registers comes through here.
static void updateIrq(Md* md) {
  bool vintOn = (md->vdp.reg[1] & 0x20) != 0;
  bool hintOn = (md->vdp.reg[0] & 0x10) != 0;
  uint8_t before = md->cpu.irqLine;
  uint8_t level = 0;
  if(md->vintPending && vintOn) level = 6;
  else if(md->hintPending && hintOn) level = 4;
  md->cpu.irqLine = level;
  (void) before;
}

// The 68000 acknowledging an interrupt is what clears the VDP's request, as it does on the
// real part in mode 5.
static int mdIack(void* ctx, int level) {
  Md* md = ctx;
  // This is where a request stops being pending, so it is where it is counted as delivered.
  if(level == 6) { md->vintPending = false; md->vintCount++; }
  if(level == 4) { md->hintPending = false; md->hintCount++; }
  updateIrq(md);
  return 0; // autovector
}

// ---------------------------------------------------------------------------
// Running

Md* md_create(const uint8_t* rom, size_t size) {
  Md* md = calloc(1, sizeof(Md));
  if(md == NULL) return NULL;
  md->pixels = malloc(320 * 224 * sizeof(uint32_t));
  if(md->pixels == NULL) { free(md); return NULL; }
  md->rom = rom;
  md->romSize = size;
  md->cpu.ctx = md;
  md->cpu.read16 = (uint16_t (*)(void*, uint32_t)) md_read16;
  md->cpu.write16 = (void (*)(void*, uint32_t, uint16_t)) md_write16;
  md->cpu.read8 = (uint8_t (*)(void*, uint32_t)) md_read8;
  md->cpu.write8 = (void (*)(void*, uint32_t, uint8_t)) md_write8;
  md->cpu.iack = mdIack;
  md->z80.ctx = md;
  md->z80.read = z80Read;
  md->z80.write = z80Write;
  md->z80.in = z80PortIn;
  md->z80.out = z80PortOut;
  md_reset(md);
  return md;
}

void md_free(Md* md) {
  if(md == NULL) return;
  free(md->pixels);
  free(md->audio);
  free(md);
}

#define REFRESH_PERIOD_Q 537   // quarter clocks between the memory's refreshes (see refresh())
#define REFRESH_COST 2

void md_reset(Md* md) {
  memset(&md->vdp, 0, sizeof md->vdp);
  memset(md->ram, 0, sizeof md->ram);
  md->vdp.reg[15] = 2;      // the address auto-increment the game usually sets
  md->vdp.reg[10] = 0xFF;   // no horizontal interrupt until the game names a line
  md->vintPending = md->hintPending = md->dmaBusy = false;
  md->dmaStall = md->dmaBusyLeft = 0;
  memset(md->fifoDone, 0, sizeof md->fifoDone);
  md->dmaFillPending = false;
  md->vdp.hintCounter = md->vdp.reg[10];
  // The Z80 starts held in reset, its bus free; the 68000 loads its program and lets it go.
  md->z80BusRequested = false;
  md->z80ResetHeld = true;
  memset(md->zram, 0, sizeof md->zram);
  md->zbank = 0;
  z80_reset(&md->z80);
  md->z80.intLine = false;
  ym2612_reset(&md->ym);
  psg_reset(&md->psg, PSG_CLOCK_NTSC, MD_AUDIO_RATE);
  md->soundClock = 0;
  md->ymPhase = 0;
  md->z80Owed = 0;
  md->z80IntLeft = 0;
  md->audioLen = 0;
  md->frame = 0;
  md->vintCount = md->hintCount = 0;
  md->vintRequests = md->hintRequests = 0;
  md->vintLost = md->hintLost = 0;
  md->dataWrites = md->dmaCommands = 0;
  memset(md->pad, 0, sizeof md->pad);
  memset(md->ioData, 0, sizeof md->ioData);
  memset(md->ioCtrl, 0, sizeof md->ioCtrl);
  md->pad[0].th = md->pad[1].th = true;   // TH not driven yet: pulled high
  md->padButtons[0] = md->padButtons[1] = 0;
  md->clocks = 0;
  md->overshoot = 0;
  md->lineFrac = 0;
  md->refreshLeft = REFRESH_PERIOD_Q;
  md->cpu.irqLine = 0;
  m68k_reset(&md->cpu);
}

// Runs whole instructions for `clocks`; the last one usually ends past the slice, and that is
// taken off the next slice, so the lines keep their length on average.
// The memory's refresh takes the 68000's bus now and then. Measured against the reference
// (tools outside the repository: test ROMs timing loops of each kind of instruction): about
// every 134 1/4 clocks, and it costs the 68000 2 clocks when it falls within an instruction,
// but for the inner work of a few (MOVEM's registers, a shift by a register past 2 places, a
// division, most of a multiplication: m68k_refresh_window), where it goes by unseen.

static int refresh(Md* md, int used) {
  int window = m68k_refresh_window(used);
  if(window == 12 && used > 12) window = 9;  // a shift by a register, counted past 2
  int extra = 0;
  md->refreshLeft -= used * 4;
  while(md->refreshLeft <= 0) {
    if(-md->refreshLeft < window * 4) {
      extra += REFRESH_COST;
      md->refreshLeft -= REFRESH_COST * 4;
    }
    md->refreshLeft += REFRESH_PERIOD_Q;
  }
  return extra;
}

static void dmaBusyTick(Md* md, int clocks) {
  if(md->dmaBusyLeft <= 0) return;
  md->dmaBusyLeft -= clocks;
  if(md->dmaBusyLeft <= 0) { md->dmaBusyLeft = 0; md->dmaBusy = false; }
}

static void runClocks(Md* md, int clocks) {
  // Overclocked, the 68000 gets `overclock` times the clocks; time goes on at the real pace.
  int oc = md->overclock > 1 ? md->overclock : 1;
  int left = clocks * oc - md->overshoot;
  for(int guard = 0; left > 0 && guard < 100000 * oc; guard++) {
    int used;
    bool stepped = md->dmaStall <= 0;
    if(!stepped) {
      // Off the bus for a DMA or the VDP's queue: time goes by without the 68000.
      // Overclocked (the app's smooth motion), these waits shrink with the 68000's clocks.
      used = md->dmaStall < left ? md->dmaStall : left;
      md->dmaStall -= used;
    } else {
      used = m68k_step(&md->cpu);
      used += refresh(md, used);
    }
    left -= used;
    md->ocCarry += used;
    int real = md->ocCarry / oc;
    md->ocCarry -= real * oc;
    md->clocks += (uint64_t) real;
    md->vdp.lineClock += (uint32_t) real;
    dmaBusyTick(md, real);
    if(md->stepHook && stepped) md->stepHook(md->stepCtx, md);
  }
  md->overshoot = left < 0 ? -left : 0;
  soundSync(md);
}

// This line's 68000 clocks: 488, or 489 on four lines in seven (3420 master clocks a line).
static int lineClocks(Md* md) {
  int mclk = 3420 + md->lineFrac;
  md->lineFrac = mclk % 7;
  return mclk / 7;
}

static void runLine(Md* md, int line) {
  md->vdp.line = line;
  md->vdp.lineClock = 0;
  md->vdp.vblank = line >= MD_VINT_LINE;

  // The vertical interrupt flag goes up at the start of the vertical blanking and stays up
  // until the 68000 acknowledges it, even while the enable is off.
  if(line == MD_VINT_LINE) {
    soundSync(md);
    md->z80.intLine = true;
    md->z80IntLeft = MD_CLOCKS_PER_LINE;
    if(md->vintPending) md->vintLost++;
    else { md->vintPending = true; md->vintRequests++; }
    updateIrq(md);
  }

  if(line >= MD_VINT_LINE) {
    // Vertical blanking reloads the counter every line, so no request comes from here.
    md->vdp.hintCounter = md->vdp.reg[10];
    runClocks(md, lineClocks(md));
    soundSync(md);
    return;
  }

  // The visible part of the line, then the picture, then the horizontal interrupt, which
  // arrives near the blanking. Drawing before the request is what lets a handler change the
  // next line and nothing else.
  runClocks(md, MD_VISIBLE_CLOCKS);
  if(md->lineHook) md->lineHook(md->lineCtx, md, line);
  if(md->pixels) {
    // H40 is 320 pixels across, H32 is 256 (register 12 bit 0).
    int width = (md->vdp.reg[12] & 0x01) ? 320 : 256;
    md_renderLine(&md->vdp, line, md->pixels + (size_t) line * 320, width);
  }
  if(md->widePixels && md->wide.width > 0)
    md_renderWide(&md->vdp, line, md->widePixels, &md->wide);

  md->vdp.hintCounter--;
  if(md->vdp.hintCounter < 0) {
    md->vdp.hintCounter = md->vdp.reg[10];
    if(md->hintPending) md->hintLost++;
    else { md->hintPending = true; md->hintRequests++; }
    updateIrq(md);
  }

  runClocks(md, lineClocks(md) - MD_VISIBLE_CLOCKS);
  soundSync(md);
}

void md_runFrame(Md* md) {
  for(int line = 0; line < MD_LINES; line++) runLine(md, line);
  md->frame++;
}

void md_runClocks(Md* md, int clocks) {
  while(clocks > 0) {
    int c;
    bool stepped = md->dmaStall <= 0;
    if(!stepped) {
      c = md->dmaStall < clocks ? md->dmaStall : clocks;
      md->dmaStall -= c;
    } else {
      c = m68k_step(&md->cpu);
      c += refresh(md, c);
    }
    dmaBusyTick(md, c);
    clocks -= c;
    md->clocks += (uint64_t) c;
    md->vdp.lineClock += (uint32_t) c;
    if(md->stepHook && stepped) md->stepHook(md->stepCtx, md);
  }
  soundSync(md);
}

// ---------------------------------------------------------------------------
// Save states: the whole machine but the links (ROM, picture, sound buffer, callbacks), which
// stay as they are. Sound made and not taken yet is dropped.

int md_save_state(const Md* md, uint8_t* data) {
  if(data) memcpy(data, md, sizeof *md);
  return (int) sizeof *md;
}

bool md_load_state(Md* md, const uint8_t* data, int size) {
  // A state from before the overclock (the fields after it are the machine's settings), or
  // from before the line's fraction and the refresh.
  bool old = size == (int) offsetof(Md, overclock);
  bool noRefresh = old || size == (int) offsetof(Md, lineFrac);
  if(size != (int) sizeof *md && !noRefresh) return false;
  Md keep = *md;
  memcpy(md, data, (size_t) size);
  if(old) md->ocCarry = 0;
  if(noRefresh) {
    md->lineFrac = 0;
    md->refreshLeft = REFRESH_PERIOD_Q;
    md->dmaStall = md->dmaBusyLeft = 0;
    md->dmaBusy = false;
    memset(md->fifoDone, 0, sizeof md->fifoDone);
    // The ports as the games set them: TH driven by the 68000, at the level the pad has.
    for(int i = 0; i < 3; i++) {
      md->ioCtrl[i] = i < 2 ? 0x40 : 0x00;
      md->ioData[i] = i < 2 && md->pad[i].th ? 0x40 : 0x00;
    }
  }
  md->overclock = keep.overclock;
  md->rom = keep.rom;
  md->romSize = keep.romSize;
  md->pixels = keep.pixels;
  md->widePixels = keep.widePixels;
  md->audio = keep.audio;
  md->audioCap = keep.audioCap;
  md->audioLen = 0;
  md->stepHook = keep.stepHook;
  md->stepCtx = keep.stepCtx;
  md->dmaHook = keep.dmaHook;
  md->dmaCtx = keep.dmaCtx;
  md->lineHook = keep.lineHook;
  md->lineCtx = keep.lineCtx;
  md->cpu.ctx = keep.cpu.ctx;
  md->cpu.read16 = keep.cpu.read16;
  md->cpu.write16 = keep.cpu.write16;
  md->cpu.read8 = keep.cpu.read8;
  md->cpu.write8 = keep.cpu.write8;
  md->cpu.iack = keep.cpu.iack;
  md->z80.ctx = keep.z80.ctx;
  md->z80.read = keep.z80.read;
  md->z80.write = keep.z80.write;
  md->z80.in = keep.z80.in;
  md->z80.out = keep.z80.out;
  return true;
}
