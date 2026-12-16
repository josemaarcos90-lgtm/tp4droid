// Top Gear: the interrupt handlers, and the computer steering's gap table. Native mode only
// (TG_NATIVE): an interrupt handler's work can't be compared call by call, and the gap
// table's original reads junk (below).
//
// The NMI and IRQ vectors point at $00:0000 and $00:0004 in RAM, where the program puts a
// JML to the handler of the moment (GameInit: the menus' NMI at $0F:8000 and an RTI for the
// IRQ; the race: $00:EC1A and $00:EC5B).

#include <stddef.h>

#include "port.h"

void RaceIrqTop(TgRegs* r);

static uint16_t z(uint16_t o) { return ram16(o); }
static void zs(uint16_t o, uint16_t v) { ram16_set(o, v); }

// $00:0000 / $00:0004: a JML to the handler of the moment, or an RTI (the menus' IRQ).
static void trampoline(uint16_t at) {
  if(g_ram[at] == 0x5C) tg_port_leave((uint32_t) g_ram[at + 3] << 16 | ram16((uint16_t) (at + 1)));
  else if(g_ram[at] != 0x40) tg_port_decline();
}
void TrampolineNmi(TgRegs* r) { (void) r; trampoline(0x0000); }
void TrampolineIrq(TgRegs* r) { (void) r; trampoline(0x0004); }

// The held and newly pressed buttons from the joypad registers (read by the machine at
// the start of vertical blank, before the handler's wait for that to finish).
static void read_pad(uint16_t port, uint16_t held, uint16_t pressed) {
  uint16_t now = (uint16_t) (tg_bus_read8(port) | tg_bus_read8((uint16_t) (port + 1)) << 8);
  uint16_t was = z(held);
  zs(held, now);
  zs(pressed, (uint16_t) ((~was | z(pressed)) & now));
}

// $0F:8000: the menus' NMI. The DMA queued for it ($0424), the screen brightness ($42),
// the frame counters and both joypads.
void NmiHandler(TgRegs* r) {
  r->d = 0;
  r->db = 0x0F;
  if(z(0x90) == 0x004C) {
    zs(0x90, 0);
    // $0F:A21A: DMA channel 1 set up for the whole palette from $046C.
    tg_bus_write8(0x420B, 0);
    tg_bus_write8(0x2121, 0);
    tg_bus_write8(0x4314, 0);
    tg_bus_write16(0x4312, 0x046C);
    tg_bus_write16(0x4315, 0x0200);
    tg_bus_write16(0x4310, 0x2202);
    zs(0x0424, 0x0002);
  }
  uint8_t dma = g_ram[0x0424];
  if(dma != 0) {
    tg_bus_write8(0x420B, dma);
    g_ram[0x0424] = 0;
  }
  tg_bus_write8(0x2100, g_ram[0x42]);
  tg_bus_read8(0x4210);
  g_ram[0x08]++;
  zs(0x1FFC, (uint16_t) (z(0x1FFC) + 1));
  read_pad(0x4218, 0x0A, 0x0E);
  read_pad(0x421A, 0x0C, 0x10);
}

// $00:EC1A: the race's NMI: both joypads only.
void RaceNmiHandler(TgRegs* r) {
  (void) r;
  tg_bus_read8(0x4210);
  read_pad(0x4218, 0x10, 0x14);
  read_pad(0x421A, 0x12, 0x16);
}

// $00:EC5B: the race's raster IRQ: acknowledges it and runs the stage at $0A (irq.c).
void RaceIrqHandler(TgRegs* r) {
  tg_bus_read8(0x4211);
  TgRegs s = { .a = 0, .x = 0, .y = r->y, .d = 0, .db = 0x00 };
  uint16_t stage = z(0x000A);
  const TgPortFunc* fn = tg_port_find(stage);
  bool done = false;
  if(fn != NULL && fn->call == TG_CALL_JSR) {
    fn->fn(&s);
    done = !tg_port_take_declined();
  }
  if(!done) tg_call_jsr(&s, stage, 0xEC75, TG_MX_16);
}

// $00:A8E1: the computer steering's gap table at $7E:7000, one word a track segment: the
// lowest and highest side positions ($1EA8, $1EAC, halved) a car can take there, eased
// in from the last segment by at most $0F a step, around a roadside object (the segment's
// $7E:6400 entry) within the road's edges ($013F/$0141 by the segment's road kind, $9B3F).
// Then a pass backwards widens each entry to cover the ones after it, by $012C a step.
//
// The loop runs until X equals $0200, which is the lap length in position units, not in
// table entries: so it goes 16 times too far, on into bank $7F, taking leftover words as
// road kinds. Those reads go through the data bank like the original's (some reach the I/O
// ports) and the entries it writes past the table aren't used.
// An absolute,Y read of the original's: where nothing answers, the bus still holds the
// last byte on it, the instruction's high address byte (then the low byte read).
static uint16_t rd16(uint32_t adr, uint8_t operand_hi) {
  tg_bus_set_open(operand_hi);
  return (uint16_t) (tg_bus_read8(adr & 0xFFFFFF) | tg_bus_read8((adr + 1) & 0xFFFFFF) << 8);
}

// A long,X access to $7E:base+x: past $7E:FFFF it goes on into bank $7F.
static uint16_t wram16(uint32_t base, uint16_t x) {
  uint32_t a = (base + x) & 0x1FFFF;
  return (uint16_t) (g_ram[a] | g_ram[(a + 1) & 0x1FFFF] << 8);
}
static void wram16_set(uint32_t base, uint16_t x, uint16_t v) {
  uint32_t a = (base + x) & 0x1FFFF;
  g_ram[a] = (uint8_t) v;
  g_ram[(a + 1) & 0x1FFFF] = (uint8_t) (v >> 8);
}

void RaceBuildGapTable(TgRegs* r) {
  uint32_t db = (uint32_t) r->db << 16;
  // An absolute,Y read: crosses into the next bank as the 65816 does.
  #define ABS_Y(a, y) rd16(db + (a) + (y), (uint8_t) ((a) >> 8))
  uint16_t x = 0;
  uint16_t y = ABS_Y(0x9B3F, wram16(0x5800, 0) & 0x7FFF);
  zs(0x1EAA, ABS_Y(0x0141, y));
  zs(0x1EAC, ABS_Y(0x0141, y));
  zs(0x1EA6, ABS_Y(0x013F, y));
  zs(0x1EA8, ABS_Y(0x013F, y));
  uint16_t a;
  for(;;) {
    y = ABS_Y(0x9B3F, wram16(0x5800, x) & 0x7FFF);
    uint16_t obj = wram16(0x6400, x);
    bool around = false;
    if(obj != 0 && !(obj & 0x8000)) {
      a = (obj & 0x0100) ? (uint16_t) (-(obj & 0x00FF)) : (uint16_t) (obj & 0x00FF);
      if(a & 0x8000) around = !(a < ABS_Y(0x013F, y));
      else around = a < ABS_Y(0x0141, y);
      if(around) {
        uint16_t lo = (uint16_t) (a - 0x0040), hi = (uint16_t) (lo + 0x0080);
        zs(0x1A, lo);
        zs(0x1C, hi);
        zs(0x1EA2, 0);
        zs(0x1EA4, 0);
        a = (uint16_t) (ABS_Y(0x013F, y) - z(0x1EA6));
        if(!(a & 0x8000)) zs(0x1EA2, a);
        a = (uint16_t) (z(0x1EAA) - lo);
        if(!(a & 0x8000) && !(a < z(0x1EA2))) zs(0x1EA2, a);
        a = (uint16_t) (hi - z(0x1EA6));
        if(!(a & 0x8000)) zs(0x1EA4, a);
        a = (uint16_t) (z(0x1EAA) - ABS_Y(0x0141, y));
        if(!(a & 0x8000) && !(a < z(0x1EA4))) zs(0x1EA4, a);
        if(z(0x1EA2) < z(0x1EA4)) {
          zs(0x1EA8, ABS_Y(0x013F, y));
          zs(0x1EAC, lo);
        } else {
          zs(0x1EA8, hi);
          zs(0x1EAC, ABS_Y(0x0141, y));
        }
      }
    }
    if(!around) {
      y = ABS_Y(0x9B3F, wram16(0x5800, x) & 0x7FFF);
      zs(0x1EA8, ABS_Y(0x013F, y));
      zs(0x1EAC, ABS_Y(0x0141, y));
    }
    // The low edge follows at most $0F a step down; the high edge $0F a step up.
    a = z(0x1EA8);
    if((int16_t) (uint16_t) (a - z(0x1EA6)) < 0) {
      uint16_t eased = (uint16_t) (z(0x1EA6) - 0x000F);
      if((int16_t) (uint16_t) (eased - a) >= 0) a = eased;
    }
    zs(0x1EA6, a);
    a = z(0x1EAC);
    if(a != z(0x1EAA)) {
      if((int16_t) (uint16_t) (a - z(0x1EAA)) >= 0) {
        uint16_t eased = (uint16_t) (z(0x1EAA) + 0x000F);
        if((int16_t) (uint16_t) (eased - a) < 0) a = eased;
      }
      zs(0x1EAA, a);
    }
    uint16_t lo = (uint16_t) ((z(0x1EA8) >> 1) & 0x00FF);
    zs(0x1A, lo);
    uint16_t hi = (uint16_t) (((z(0x1EAC) >> 1) << 8) & 0xFF00);
    wram16_set(0x7000, x, (uint16_t) (hi | lo));
    x = (uint16_t) (x + 2);
    if(x == ram16(0x0200)) break;
  }
  // Backwards: each entry's range widened to reach the ones after it.
  zs(0x1EA6, 0x8000);
  zs(0x1EAA, 0x7FFF);
  for(x = ram16(0x0200); x != 0; x = (uint16_t) (x - 2)) {
    uint16_t e = wram16(0x6FFE, x);
    // The low byte, as a signed 8.8 value halved (CMP #$8000 / ROR).
    a = (uint16_t) ((e << 8) & 0xFF00);
    a = (uint16_t) (a >> 1 | (a & 0x8000));
    if(!((int16_t) (uint16_t) (a - z(0x1EA6)) < 0)) zs(0x1EA6, a);
    zs(0x1A, (uint16_t) (((uint16_t) (z(0x1EA6) << 1) & 0xFF00) >> 8));
    zs(0x1EA6, (uint16_t) (z(0x1EA6) - 0x012C));
    a = (uint16_t) (e & 0xFF00);
    a = (uint16_t) (a >> 1 | (a & 0x8000));
    if((int16_t) (uint16_t) (a - z(0x1EAA)) < 0) zs(0x1EAA, a);
    wram16_set(0x6FFE, x, (uint16_t) ((((uint16_t) (z(0x1EAA) << 1)) & 0xFF00) | z(0x1A)));
    zs(0x1EAA, (uint16_t) (z(0x1EAA) + 0x012C));
  }
  #undef ABS_Y
  r->a = z(0x1EAA);
  r->x = 0;
}
