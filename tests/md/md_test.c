// Mega Drive machine tests: a tiny 68000 program in a flat image, and the VDP's interrupts.
// Returns nonzero if any check fails.

#include <stdio.h>
#include <string.h>

#include "md/md.h"

static int failures = 0;
static int checks = 0;

#define CHECK_EQ(got, want) do { \
  long g_ = (long) (got), w_ = (long) (want); checks++; \
  if(g_ != w_) { \
    fprintf(stderr, "%s:%d: %s = 0x%lX, expected 0x%lX\n", __FILE__, __LINE__, #got, g_, w_); \
    failures++; \
  } \
} while(0)

#define CHECK_TRUE(cond) do { checks++; if(!(cond)) { \
  fprintf(stderr, "%s:%d: %s is false\n", __FILE__, __LINE__, #cond); failures++; } } while(0)

#define STACK 0xE0FF00   // inside the 64 KB of work RAM

static uint8_t rom[0x10000];
static Md* md;

static void put32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t) (v >> 24); p[1] = (uint8_t) (v >> 16); p[2] = (uint8_t) (v >> 8); p[3] = (uint8_t) v;
}

// A cartridge that does nothing but sit in a loop, with an interrupt handler that returns.
static void buildRom(void) {
  memset(rom, 0, sizeof rom);
  put32(rom + 0, STACK);       // initial stack pointer
  put32(rom + 4, 0x200);       // and where to start
  put32(rom + 0x70, 0x300);    // autovector 28: the horizontal interrupt, level 4
  put32(rom + 0x78, 0x300);    // autovector 30: the vertical one, level 6
  rom[0x200] = 0x46; rom[0x201] = 0xFC;  // move.w #$2000, sr
  rom[0x202] = 0x20; rom[0x203] = 0x00;  //   (supervisor, nothing masked)
  rom[0x204] = 0x60; rom[0x205] = 0xFE;  // bra.s *
  rom[0x300] = 0x4E; rom[0x301] = 0x73;  // rte
}

static void writeReg(int r, uint8_t v) {
  md_write16(md, 0xC00004, (uint16_t) (0x8000 | (r << 8) | v));
}

// Sends a two word VDP command: code bits 1-0 go in the first word, bits 5-2 in the second.
static void vdpCommand(uint16_t adr, uint8_t code) {
  md_write16(md, 0xC00004, (uint16_t) (((code & 3) << 14) | (adr & 0x3FFF)));
  md_write16(md, 0xC00004, (uint16_t) (((code & 0x3C) << 2) | ((adr >> 14) & 3)));
}

// A fresh machine with the VDP registers the test wants. Register 1 keeps the mode 5 bit,
// and the vertical interrupt starts disabled unless the test asks for it.
static void start(uint8_t reg0, bool vintOn, uint8_t reg10) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  writeReg(0, reg0);
  writeReg(1, (uint8_t) (0x44 | (vintOn ? 0x20 : 0)));
  writeReg(10, reg10);
  // One frame first: the vertical blanking reloads the horizontal counter from register 10,
  // which is when the value written above starts to count.
  md_runFrame(md);
  md->hintCount = md->vintCount = 0;
  md->hintPending = md->vintPending = false;
}

static void testHIntEveryLine(void) {
  start(0x10, false, 0);       // IE1 on, H-int on every active line
  md_runFrame(md);
  CHECK_EQ(md->hintCount, 224);
}

static void testHIntCounter(void) {
  start(0x10, false, 3);       // the counter reloads to 3, so one request every four lines
  md_runFrame(md);
  CHECK_EQ(md->hintCount, 224 / 4);

  start(0x10, false, 7);
  md_runFrame(md);
  CHECK_EQ(md->hintCount, 224 / 8);
}

static void testHIntDisabled(void) {
  start(0x00, false, 0);       // IE1 off
  md_runFrame(md);
  CHECK_EQ(md->hintCount, 0);
  CHECK_TRUE(md->hintPending); // the request is waiting, not lost

  // Turning the enable on lets it through straight away.
  writeReg(0, 0x10);
  CHECK_EQ(md->cpu.irqLine, 4);
}

static void testVIntFlagAndEnable(void) {
  start(0x00, false, 0xFF);    // IE0 off
  md_runFrame(md);
  CHECK_EQ(md->vintCount, 0);
  CHECK_TRUE(md->vintPending);          // the flag went up anyway
  CHECK_TRUE((md_status(md) & MD_ST_VINT) != 0);

  // The game turning the enable on during the vblank gets the interrupt it missed.
  writeReg(1, 0x64);
  CHECK_EQ(md->cpu.irqLine, 6);
  md_runClocks(md, 200);
  CHECK_EQ(md->vintCount, 1);
  CHECK_EQ(md->cpu.pc, 0x204);          // the handler returned to the loop
  CHECK_TRUE(!md->vintPending);         // and the request was acknowledged
}

static void testVIntOncePerFrame(void) {
  start(0x00, true, 0xFF);     // IE0 on, no horizontal interrupts
  md->hintPending = false;
  unsigned long before = md->vintCount;
  for(int i = 0; i < 3; i++) {
    md_runFrame(md);
    md->hintPending = false;
  }
  CHECK_EQ(md->vintCount - before, 3);
}

static void testStatusBits(void) {
  start(0x00, false, 0xFF);
  CHECK_TRUE((md_status(md) & MD_ST_FIFO_EMPTY) != 0);  // nothing waiting to be written
  CHECK_TRUE((md_status(md) & MD_ST_VBLANK) != 0);      // a frame ends inside the blanking
  CHECK_TRUE((md_status(md) & MD_ST_DMA) == 0);         // no transfer running
}

// The pad's six button state resets after about 1.5 ms; one frame is far beyond that.
static void padAdvance(void) {
  md_runClocks(md, MD_CLOCKS_PER_LINE * MD_LINES);
}

// What the port reads from the pad port, and what the game's own routine makes of it: it
// joins the two halves into one byte where every button is 1 when it is held.
static uint8_t padByte(uint16_t buttons) {
  md->padButtons[0] = buttons;
  padAdvance();
  md_write8(md, 0xA10003, 0x00);          // TH low
  uint8_t low = md_read8(md, 0xA10003);
  md_write8(md, 0xA10003, 0x40);          // TH high
  uint8_t high = md_read8(md, 0xA10003);
  return (uint8_t) ~(((low << 2) & 0xC0) | (high & 0x3F));
}

static void testPad(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);

  // At power-on no line is an output: TH is pulled high, and so is every line of the
  // others. Games make TH an output first (control register at $A10009).
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);
  CHECK_EQ(md_read8(md, 0xA10009), 0x00);
  md_write8(md, 0xA10009, 0x40);
  CHECK_EQ(md_read8(md, 0xA10009), 0x40);
  CHECK_EQ(md_read16(md, 0xA10008), 0x4040);  // the register on both halves of a word

  // The lines are active low, and with TH low bits 3 and 2 always read 0.
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x33);
  md_write8(md, 0xA10003, 0x40);
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);

  // Each button clears its own line, and the game's byte has one bit per button.
  CHECK_EQ(padByte(0), 0x00);
  CHECK_EQ(padByte(MD_START), 0x80);
  CHECK_EQ(padByte(MD_A), 0x40);
  CHECK_EQ(padByte(MD_C), 0x20);
  CHECK_EQ(padByte(MD_B), 0x10);
  CHECK_EQ(padByte(MD_RIGHT), 0x08);
  CHECK_EQ(padByte(MD_LEFT), 0x04);
  CHECK_EQ(padByte(MD_DOWN), 0x02);
  CHECK_EQ(padByte(MD_UP), 0x01);
  CHECK_EQ(padByte(MD_UP | MD_START), 0x81);

  // The second port has a pad of its own.
  md->padButtons[0] = MD_A | MD_UP;
  md->padButtons[1] = MD_B | MD_LEFT | MD_START;
  md_write8(md, 0xA1000B, 0x40);
  md_write8(md, 0xA10005, 0x40);
  CHECK_EQ(md_read8(md, 0xA10005), 0x7F & ~0x10 & ~0x04);
  md_write8(md, 0xA10005, 0x00);
  CHECK_EQ(md_read8(md, 0xA10005), 0x33 & ~0x20);
  md->padButtons[0] = md->padButtons[1] = 0;

  // The expansion port answers as if nothing were plugged in: its inputs read high, its
  // outputs (and bit 7) what was written.
  md_write8(md, 0xA10007, 0x00);
  CHECK_EQ(md_read8(md, 0xA10007), 0x7F);
  md_write8(md, 0xA1000D, 0x55);
  md_write8(md, 0xA10007, 0xAA);
  CHECK_EQ(md_read8(md, 0xA10007), 0xAA);
}

static void testMemoryMap(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  // The ROM mirrors over the cartridge window.
  CHECK_EQ(md_read16(md, 0x000000), (rom[0] << 8) | rom[1]);
  CHECK_EQ(md_read16(md, 0x010000), (rom[0] << 8) | rom[1]);
  // Work RAM sits at the top of the map, mirrored over 64 KB.
  md_write16(md, 0xFF0000, 0x1234);
  CHECK_EQ(md_read16(md, 0xE00000), 0x1234);
  CHECK_EQ(md_read16(md, 0xE10000), 0x1234);  // the same byte again, 64 KB higher
  // Writes to the cartridge change nothing.
  md_write16(md, 0x000100, 0xFFFF);
  CHECK_EQ(md_read16(md, 0x000100), (rom[0x100] << 8) | rom[0x101]);
  // The version register says overseas NTSC, no expansion unit.
  CHECK_EQ(md_read8(md, 0xA10001), 0xA0);
}

// The Z80 control ports and the Z80's memory must not be decoded as the VDP data port.
// The sound half as the 68000 sees it: the Z80's RAM through $A00000 (the same byte on both
// halves of a word), the reset and bus lines, the bank register and the YM2612.
static void testZ80Space(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  CHECK_TRUE(md->z80ResetHeld);                 // held in reset from power on
  CHECK_EQ(md_read16(md, 0xA11200) & 0x0100, 0);
  md_write16(md, 0xA11100, 0x0100);             // take the bus
  CHECK_EQ(md_read16(md, 0xA11100) & 0x0100, 0);
  md_write8(md, 0xA00010, 0x5A);
  CHECK_EQ(md->zram[0x10], 0x5A);
  CHECK_EQ(md_read8(md, 0xA00010), 0x5A);
  CHECK_EQ(md_read16(md, 0xA00010), 0x5A5A);
  md_write16(md, 0xA00012, 0xC3FF);             // a word writes its high byte
  CHECK_EQ(md->zram[0x12], 0xC3);
  CHECK_EQ(md_read8(md, 0xA02010), 0x5A);       // mirrored at $2000
  // Nine writes of bit 0 to $6000 name the bank, the first one lowest.
  for(int i = 0; i < 9; i++) md_write8(md, 0xA06000, (uint8_t) ((0x15A >> i) & 1));
  CHECK_EQ(md->zbank, 0x15A);
  // The YM2612 from the 68000's side: timer A loaded and started sets its flag.
  md_write16(md, 0xA11200, 0x0100);             // out of reset
  md_write8(md, 0xA04000, 0x24); md_write8(md, 0xA04001, 0xFF);
  md_write8(md, 0xA04000, 0x25); md_write8(md, 0xA04001, 0x03);
  md_write8(md, 0xA04000, 0x27); md_write8(md, 0xA04001, 0x05);
  md_runFrame(md);
  CHECK_EQ(md_read8(md, 0xA04000) & 0x01, 0x01);
  // A Z80 program: LD A,$77; LD ($1000),A; JR $ (written, then the bus let go).
  const uint8_t prog[] = {0x3E, 0x77, 0x32, 0x00, 0x10, 0x18, 0xFE};
  md_write16(md, 0xA11200, 0x0000);             // hold it while loading
  for(unsigned i = 0; i < sizeof prog; i++) md_write8(md, 0xA00000 + i, prog[i]);
  md_write16(md, 0xA11200, 0x0100);
  md_write16(md, 0xA11100, 0x0100);             // the bus held: the Z80 does not run
  md_runFrame(md);
  CHECK_EQ(md->zram[0x1000], 0x00);
  md_write16(md, 0xA11100, 0x0000);             // let go: it runs from $0000
  int16_t drain[2 * 4096];
  while(md_takeAudio(md, drain, 4096) > 0) {}
  md_runFrame(md);
  CHECK_EQ(md->zram[0x1000], 0x77);
  // A frame makes about 888 samples of sound at the YM2612's rate.
  int16_t buf[2 * 4096];
  int n = md_takeAudio(md, buf, 4096);
  CHECK_TRUE(n >= 880 && n <= 895);
}

static void testBusDoesNotAliasVdp(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  memset(md->vdp.vram, 0xAA, 0x20);
  vdpCommand(0x0000, 0x01);       // a VRAM write waiting at address 0
  md_write16(md, 0xA11100, 0x0100);
  md_write16(md, 0xA11200, 0x0100);
  md_write16(md, 0xA00000, 0x1234);
  md_write8(md, 0xA00000, 0x56);
  (void) md_read16(md, 0xA11100);
  CHECK_EQ(md->vdp.vram[0], 0xAA);
  CHECK_EQ(md->vdp.vram[1], 0xAA);
  CHECK_EQ(md->vdp.adr, 0x0000);
  CHECK_TRUE(md->z80BusRequested);
  CHECK_TRUE(!md->z80ResetHeld);
}

static void testVdpByteWrites(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  writeReg(15, 2);
  vdpCommand(0x1000, 0x01);
  md_write8(md, 0xC00000, 0x12);   // a byte in the data port fills both halves
  CHECK_EQ(md->vdp.vram[0x1000], 0x12);
  CHECK_EQ(md->vdp.vram[0x1001], 0x12);
  CHECK_EQ(md->vdp.adr, 0x1002);
  md_write8(md, 0xC00004, 0x85);   // 0x8585: a register write to register 5
  CHECK_EQ(md->vdp.reg[5], 0x85);
  CHECK_EQ(md->vdp.adr, 0x0585);   // the word goes into the address's low 14 bits too
}

// A register write leaves the data port without a destination until the next address.
static void testRegisterWriteEndsAccess(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  md_write16(md, 0xC00004, 0x8F02);
  md_write16(md, 0xC00004, 0xC000);  // CRAM, colour 0
  md_write16(md, 0xC00004, 0x0000);
  md_write16(md, 0xC00000, 0x0EEE);
  md_write16(md, 0xC00004, 0x8164);
  md_write16(md, 0xC00000, 0x0222);  // nowhere
  CHECK_EQ(md->vdp.cram[0] << 8 | md->vdp.cram[1], 0x0EEE);
  CHECK_EQ(md->vdp.cram[2] << 8 | md->vdp.cram[3], 0x0000);
  md_write16(md, 0xC00004, 0xC002);
  md_write16(md, 0xC00004, 0x0000);
  md_write16(md, 0xC00000, 0x0444);
  CHECK_EQ(md->vdp.cram[2] << 8 | md->vdp.cram[3], 0x0444);
}

static void testHvAndPsgMap(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  md_write16(md, 0xC00010, 0x008F);   // its low byte is the PSG's first latch
  CHECK_EQ(md->psg.period[0], 0x0F);
  md_write16(md, 0xC00008, 0x1F1F);   // the H/V counter's range
  md_write8(md, 0xC0000B, 0x1F);
  (void) md_read16(md, 0xC00008);
  CHECK_EQ(md->psg.period[0], 0x0F);
  md_write8(md, 0xC00013, 0x07);      // another odd byte reaches the PSG
  CHECK_EQ(md->psg.period[0], 0x7F);
  md_write8(md, 0xC00012, 0x00);      // the even byte beside it does not
  CHECK_EQ(md->psg.period[0], 0x7F);
}

static void testDmaIncrement(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  writeReg(1, 0x10);      // M1: enable DMA
  md->ram[0] = 0x12; md->ram[1] = 0x34;
  md->ram[2] = 0x56; md->ram[3] = 0x78;
  md->ram[4] = 0xAB; md->ram[5] = 0xCD;
  writeReg(15, 0);        // the address must not move
  writeReg(19, 2);
  writeReg(20, 0);
  writeReg(21, 0);
  writeReg(22, 0);
  writeReg(23, 0x70);     // source $E00000 in work RAM
  vdpCommand(0x2000, 0x21);
  CHECK_EQ(md->vdp.vram[0x2000], 0x56);
  CHECK_EQ(md->vdp.vram[0x2001], 0x78);
  CHECK_EQ(md->vdp.adr, 0x2000);
  // VSRAM follows the same register 15 step, not a forced 2.
  writeReg(15, 4);
  writeReg(19, 1);
  writeReg(20, 0);
  writeReg(21, 2);
  writeReg(22, 0);
  writeReg(23, 0x70);     // source $E00004
  vdpCommand(0x0000, 0x25);
  CHECK_EQ(md->vdp.vsram[0], 0xAB);
  CHECK_EQ(md->vdp.vsram[1], 0xCD);
  CHECK_EQ(md->vdp.adr, 0x0004);
}

static void testDmaCopy(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  writeReg(1, 0x10);      // M1: enable DMA
  for(int i = 0; i < 4; i++) {
    md->vdp.vram[0x0100 + i] = (uint8_t) (0xA0 + i);
    md->vdp.vram[0x2000 + i] = 0xEE;
  }
  writeReg(15, 1);        // one byte per step
  writeReg(19, 4);        // four bytes
  writeReg(20, 0);
  writeReg(21, 0x80);     // source $0100
  writeReg(22, 0);
  writeReg(23, 0xC0);     // VRAM to VRAM copy
  vdpCommand(0x2000, 0x21);
  for(int i = 0; i < 4; i++) CHECK_EQ(md->vdp.vram[0x2000 + i], 0xA0 + i);
  CHECK_EQ(md->vdp.adr, 0x2004);
}

static void testDmaFill(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  writeReg(1, 0x10);      // M1: enable DMA
  memset(md->vdp.vram + 0x1000, 0xEE, 8);
  writeReg(15, 1);
  writeReg(19, 4);        // four bytes after the triggering word
  writeReg(20, 0);
  writeReg(23, 0x80);     // fill
  vdpCommand(0x1000, 0x21);
  CHECK_TRUE(md->dmaFillPending);
  md_write16(md, 0xC00000, 0xAB00);
  CHECK_EQ(md->vdp.vram[0x1000], 0xAB);
  CHECK_EQ(md->vdp.vram[0x1001], 0x00);
  CHECK_EQ(md->vdp.vram[0x1002], 0xAB);
  CHECK_EQ(md->vdp.vram[0x1003], 0xAB);
  CHECK_EQ(md->vdp.vram[0x1004], 0xEE);
  CHECK_EQ(md->vdp.vram[0x1005], 0xAB);
  CHECK_EQ(md->vdp.adr, 0x1005);
}

static void testDmaEnable(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  md->ram[0] = 0x12; md->ram[1] = 0x34;
  writeReg(15, 2);
  writeReg(19, 1);
  writeReg(20, 0);
  writeReg(21, 0);
  writeReg(22, 0);
  writeReg(23, 0x70);     // source $E00000
  vdpCommand(0x2000, 0x21);   // CD5 set, M1 clear
  CHECK_EQ(md->vdp.vram[0x2000], 0x00);
  CHECK_EQ(md->vdp.adr, 0x2000);
  md_write16(md, 0xC00000, 0xBEEF);  // the data port is still a normal write
  CHECK_EQ(md->vdp.vram[0x2000], 0xBE);
  CHECK_EQ(md->vdp.vram[0x2001], 0xEF);
  // A fill command also waits for M1.
  writeReg(15, 1);
  writeReg(19, 4);
  writeReg(20, 0);
  writeReg(23, 0x80);
  vdpCommand(0x1000, 0x21);
  CHECK_TRUE(!md->dmaFillPending);
  md_write16(md, 0xC00000, 0xAB00);
  CHECK_EQ(md->vdp.vram[0x1000], 0xAB);
  CHECK_EQ(md->vdp.vram[0x1001], 0x00);
  // With M1 set, the transfer runs when the command arrives.
  writeReg(1, 0x10);
  writeReg(15, 2);
  writeReg(19, 1);
  writeReg(20, 0);
  writeReg(21, 0);
  writeReg(22, 0);
  writeReg(23, 0x70);
  vdpCommand(0x3000, 0x21);
  CHECK_EQ(md->vdp.vram[0x3000], 0x12);
  CHECK_EQ(md->vdp.vram[0x3001], 0x34);
}

static void testHvCounter(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  md->vdp.line = 0x12;
  md->vdp.lineClock = 0;
  CHECK_EQ(md_read16(md, 0xC00008), (0x12 << 8) | 0x00);
  md->vdp.lineClock = MD_CLOCKS_PER_LINE / 2;
  uint8_t h = md_read8(md, 0xC00009);
  CHECK_TRUE(h > 0);
  md->vdp.lineClock = MD_CLOCKS_PER_LINE;
  CHECK_TRUE(md_read8(md, 0xC00009) > h);
  md->vdp.line = 0xEA;
  CHECK_EQ(md_read8(md, 0xC00008), 0xEA);
  md->vdp.line = 0xEB;    // NTSC: after $EA the counter comes back at $E5
  CHECK_EQ(md_read8(md, 0xC00008), 0xE5);
  md->vdp.line = 261;
  CHECK_EQ(md_read8(md, 0xC00008), 0xFF);
  md_runFrame(md);        // a whole frame ends on line 261
  CHECK_EQ(md_read8(md, 0xC00008), 0xFF);
  CHECK_TRUE(md->vdp.lineClock > 0);  // the line's clocks were counted
}

static void testSixButton(void) {
  md_free(md);
  md = md_create(rom, sizeof rom);
  md->padButtons[0] = 0;
  md_write8(md, 0xA10009, 0x40);   // TH an output, as the games set it
  // The first two TH cycles carry the normal three button data.
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x33);
  md_write8(md, 0xA10003, 0x40);
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x33);
  md_write8(md, 0xA10003, 0x40);
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);
  // Third cycle: the low read is the six button signature.
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x30);
  md_write8(md, 0xA10003, 0x40);
  // The high read now carries Z, Y, X and Mode on bits 0-3.
  md->padButtons[0] = MD_Z;
  CHECK_EQ(md_read8(md, 0xA10003), 0x7E);
  md->padButtons[0] = MD_Y;
  CHECK_EQ(md_read8(md, 0xA10003), 0x7D);
  md->padButtons[0] = MD_X;
  CHECK_EQ(md_read8(md, 0xA10003), 0x7B);
  md->padButtons[0] = MD_MODE;
  CHECK_EQ(md_read8(md, 0xA10003), 0x77);
  // Fourth cycle: the low read has D0-D3 high; the high read is normal again.
  md->padButtons[0] = MD_UP | MD_DOWN | MD_LEFT | MD_RIGHT;
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x3F);
  md->padButtons[0] = MD_START | MD_A | MD_UP | MD_DOWN | MD_LEFT | MD_RIGHT;
  CHECK_EQ(md_read8(md, 0xA10003), 0x0F);
  md->padButtons[0] = 0;
  md_write8(md, 0xA10003, 0x40);
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);
  // A frame without TH changes resets the counter to the start.
  padAdvance();
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x33);
  md_write8(md, 0xA10003, 0x40);
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x33);
  md_write8(md, 0xA10003, 0x40);
  CHECK_EQ(md_read8(md, 0xA10003), 0x7F);
  md_write8(md, 0xA10003, 0x00);
  CHECK_EQ(md_read8(md, 0xA10003), 0x30);
}

// ---------------------------------------------------------------------------
// The VDP's line renderer, with its memories and registers set by hand.

#define BACKDROP 0x000000
#define RED 0xFF0000
#define GREEN 0x00FF00
#define BLUE 0x0000FF

static MdVdp vdp;
static uint32_t lineOut[320];

static void setCram(int index, uint32_t rgb) {
  int r = (int) ((rgb >> 16) & 0xFF) * 7 / 255, g = (int) ((rgb >> 8) & 0xFF) * 7 / 255,
      b = (int) ((rgb) & 0xFF) * 7 / 255;
  uint16_t c = (uint16_t) ((b << 9) | (g << 5) | (r << 1));
  vdp.cram[index * 2] = (uint8_t) (c >> 8);
  vdp.cram[index * 2 + 1] = (uint8_t) c;
}

static void fillTile(int tile, int colour) {
  for(int i = 0; i < 32; i++) vdp.vram[tile * 32 + i] = (uint8_t) ((colour << 4) | colour);
}

static void setCell(int base, int cellsW, int cx, int cy, int tile) {
  uint32_t o = (uint32_t) base + (uint32_t) ((cy * cellsW + cx) * 2);
  vdp.vram[o] = (uint8_t) (tile >> 8);
  vdp.vram[o + 1] = (uint8_t) tile;
}

static void setHScroll(int entry, int plane, int value) {
  uint32_t o = ((vdp.reg[13] & 0x3F) << 10) + (uint32_t) entry * 4 + (uint32_t) plane * 2;
  vdp.vram[o] = (uint8_t) (value >> 8);
  vdp.vram[o + 1] = (uint8_t) value;
}

static void setVScroll(int column, int plane, int value) {
  unsigned o = (unsigned) (column * 4 + plane * 2);
  vdp.vsram[o] = (uint8_t) (value >> 8);
  vdp.vsram[o + 1] = (uint8_t) value;
}

// A small VDP: H32, 32x32 planes with A at $C000, B at $E000, the H scroll table at $F800
// and the window table at $F000, display on, backdrop colour 0.
static void vdpSetup(void) {
  memset(&vdp, 0, sizeof vdp);
  vdp.reg[1] = 0x40;
  vdp.reg[2] = 0x30;   // plane A at $C000
  vdp.reg[3] = 0x3C;   // window at $F000
  vdp.reg[4] = 0x07;   // plane B at $E000
  vdp.reg[5] = 0x40;   // sprites at $8000
  vdp.reg[12] = 0x00;  // H32, 256 wide
  vdp.reg[13] = 0x3E;  // H scroll table at $F800
  vdp.reg[15] = 2;
  vdp.reg[16] = 0x00;  // 32x32 planes
  setCram(1, RED);
  setCram(2, GREEN);
  setCram(3, BLUE);
  fillTile(1, 1);
  fillTile(2, 2);
  fillTile(3, 3);
}

static uint32_t renderAt(int line) {
  md_renderLine(&vdp, line, lineOut, 256);
  return lineOut[0];
}

static void testVsramInterleaved(void) {
  vdpSetup();
  setCell(0xE000, 32, 0, 0, 2);            // plane B: green at the top left
  CHECK_EQ(renderAt(0), GREEN);
  setVScroll(0, 1, 8);                     // plane B scrolls down by 8: the cell leaves
  CHECK_EQ(renderAt(0), BACKDROP);
  setVScroll(0, 1, 0);
  setVScroll(0, 0, 8);                     // plane A's word must not move plane B
  CHECK_EQ(renderAt(0), GREEN);
}

static void testHScrollModes(void) {
  vdpSetup();
  setCell(0xC000, 32, 1, 1, 1);            // red at cells (1,1), i.e. x 8-15, y 8-15
  setHScroll(0, 0, 0);
  setHScroll(8, 0, 8);

  vdp.reg[11] = 0;                         // whole screen: entry 0
  md_renderLine(&vdp, 8, lineOut, 256);
  CHECK_EQ(lineOut[8], RED);

  vdp.reg[11] = 1;                         // the first eight lines: line 8 uses entry 0
  md_renderLine(&vdp, 8, lineOut, 256);
  CHECK_EQ(lineOut[8], RED);

  vdp.reg[11] = 2;                         // each cell of eight lines: line 8 uses entry 8
  md_renderLine(&vdp, 8, lineOut, 256);
  CHECK_EQ(lineOut[16], RED);              // a positive scroll moves the plane right
  CHECK_EQ(lineOut[8], BACKDROP);

  vdp.reg[11] = 3;                         // every line
  md_renderLine(&vdp, 8, lineOut, 256);
  CHECK_EQ(lineOut[16], RED);
}

static void testColumnScroll(void) {
  vdpSetup();
  setCell(0xC000, 32, 2, 1, 1);            // red only at column 2, row 1 (x 16-23, y 8-15)
  setVScroll(0, 0, 0);
  setVScroll(1, 0, 8);                     // the second column of two cells moves down by 8

  vdp.reg[11] = 0x00;                      // one scroll for the whole screen
  md_renderLine(&vdp, 0, lineOut, 256);
  CHECK_EQ(lineOut[0], BACKDROP);

  vdp.reg[11] = 0x04;                      // register 11 bit 2: a scroll per column
  md_renderLine(&vdp, 0, lineOut, 256);
  CHECK_EQ(lineOut[0], BACKDROP);          // column 0 still at the top
  CHECK_EQ(lineOut[16], RED);              // column 1 moved down to the red row
}

static void testWindowSides(void) {
  vdpSetup();
  setCell(0xF000, 32, 0, 0, 3);            // the window: blue at the top left

  vdp.reg[17] = 0x00; vdp.reg[18] = 0x00;  // both sides empty
  CHECK_EQ(renderAt(0), BACKDROP);

  vdp.reg[17] = 0x80; vdp.reg[18] = 0x00;  // the whole width
  CHECK_EQ(renderAt(0), BLUE);

  vdp.reg[17] = 0x00; vdp.reg[18] = 0x80;  // the whole height
  CHECK_EQ(renderAt(0), BLUE);

  vdp.reg[17] = 0x00; vdp.reg[18] = 0x01;  // down to line 8 only
  CHECK_EQ(renderAt(0), BLUE);
  CHECK_EQ(renderAt(8), BACKDROP);
}

static void testWindowReplacesPlaneA(void) {
  vdpSetup();
  setCell(0xC000, 32, 0, 0, 1);            // plane A: red at the top left
  setCell(0xF000, 32, 0, 0, 3);            // the window: blue at the same place
  vdp.reg[17] = 0x00; vdp.reg[18] = 0x01;  // the window covers the first eight lines
  CHECK_EQ(renderAt(0), BLUE);             // the window wins, plane A is not drawn
  vdp.reg[18] = 0x00;                      // and with the window off, plane A shows again
  CHECK_EQ(renderAt(0), RED);
}

static void testDisplayOff(void) {
  vdpSetup();
  setCell(0xC000, 32, 0, 0, 1);
  vdp.reg[1] = 0x00;                       // register 1 bit 6 clear: the display is off
  CHECK_EQ(renderAt(0), BACKDROP);
  vdp.reg[1] = 0x40;
  CHECK_EQ(renderAt(0), RED);
}

int main(void) {
  buildRom();
  testMemoryMap();
  testBusDoesNotAliasVdp();
  testZ80Space();
  testVdpByteWrites();
  testRegisterWriteEndsAccess();
  testHvAndPsgMap();
  testHvCounter();
  testDmaIncrement();
  testDmaCopy();
  testDmaFill();
  testDmaEnable();
  testPad();
  testSixButton();
  testHIntEveryLine();
  testHIntCounter();
  testHIntDisabled();
  testVIntFlagAndEnable();
  testVIntOncePerFrame();
  testStatusBits();
  testVsramInterleaved();
  testHScrollModes();
  testColumnScroll();
  testWindowSides();
  testWindowReplacesPlaneA();
  testDisplayOff();
  printf("mega drive: %d checks, %d failures\n", checks, failures);
  md_free(md);
  return failures != 0;
}
