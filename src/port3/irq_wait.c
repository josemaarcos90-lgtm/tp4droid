// Top Gear 3000: the race's line interrupts (bank $03), waiting for the end of their line.
//
// Some of the handlers that change the screen part way down set the H timer to the end of the
// line they were called on and WAI for it, so their DMA or register write lands in horizontal
// blank: the road colours of the top half ($03:8A52) and of the bottom half ($03:8C0F), and
// the screen's brightness ($03:8A9E, $03:8B5D). If the handler starts late in its line, the
// WAI comes after that dot and the interrupt it waits for never comes: the next one is the
// NMI, whose setup leaves the DMA sizes at 0, so on its return the top half's handler sent
// 64 KiB of the road colours' table into the palette. The whole picture went blue until the
// next track (the attract demo for four after a race: the C race loop leaves the main code
// somewhere slower than the original did when the first line's interrupt comes).
//
// Here, in native mode only, a WAI past its interrupt carries on at once, as if that had come
// a few dots late. Otherwise the original's WAI runs.

#include "../port/port.h"

static void wait(uint16_t next) {
  if(!tg_port_line_irq_passed()) {
    tg_port_decline();
    return;
  }
  uint8_t k = tg_port_set_bank(0);
  tg_port_set_bank(k);
  tg_port_leave((uint32_t) k << 16 | next);
}

void Tg3IrqWaitTop(TgRegs* r) { (void) r; wait(0x8A53); }
void Tg3IrqWaitFade(TgRegs* r) { (void) r; wait(0x8A9F); }
void Tg3IrqWaitBlank(TgRegs* r) { (void) r; wait(0x8B5E); }
void Tg3IrqWaitBottom(TgRegs* r) { (void) r; wait(0x8C10); }
