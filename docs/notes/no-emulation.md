# Top Gear 1 without emulation: state and next steps

Goal: Top Gear 1 runs on our own C code only, with LakeSnes kept just for the verify tests.

## Done

- Almost all of the game's 65816 code is translated (src/port). Native mode still emulates
  841 bytes of code (race_1p, attract and chris_session_01 recordings, `--coverage`).
- Interrupt handlers in C (src/port/vectors.c), native mode only (TG_NATIVE):
  - the RAM trampolines at $00:0000 / $00:0004 (JML to the handler of the moment, or RTI);
  - the menus' NMI $0F:8000 (with its palette DMA setup $0F:A21A);
  - the race NMI $00:EC1A and the race IRQ $00:EC5B (dispatch to the C stage at $0A).
  - lockstep.c: TG_CALL_RTI pulls P, PC and K and leaves the interrupted code's registers
    as they were; a handler can also jump on with tg_port_leave.
- RaceBuildGapTable $00:A8E1 in C:
  - It loops until X equals $0200, the lap length in position units, so it runs about 16
    times past the table and on into bank $7F. Long,X addressing must carry into bank $7F
    (wram16/wram16_set).
  - Its junk reads go through the bus with the open-bus byte set (tg_bus_set_open).
  - The entries the race uses ($7E:7000 + (pos >> 4 & ~1)) match the original exactly.
    Past them, values read from I/O ports depend on timing and can differ; nothing reads
    them.
  - It takes no CPU time, so races load about 95 frames sooner (the demo about 184).
    The race_loop_c test (shift_compare.py) allows for that and passes.
- TG_PORT_SKIP now takes several ranges: `TG_PORT_SKIP=0-4,ec1a-ec5b`.

## Still emulated (native mode)

| Address | What | Why it's still emulated |
| --- | --- | --- |
| $00:8000-8126 | Reset: boot, decompression to $7E:2000, warm-boot and name checks, JSL GameInit | Talks to the APU (IPL) |
| $00:8191-81AF | Delay loops in start_race_music | Their time is what matters (the APU handshake) |
| $00:EBB6-EC0D | SPC IPL upload | APU protocol |
| $07:8000-8161 | UploadSoundDriver | APU protocol |
| $00:BE78-BEF9 | RaceIrqMidScreenDma | Waits for hblank, screen off for palette and OAM DMA between the two views: needs line timing |

## Next steps

1. Own PPU renderer for Top Gear 1. It needs the Mode 7 road, sprites with OBJ sizes,
   windows, the per-line HDMA tables (colour gradient, window tables), the force-blank
   split between the two views, and colour math. Then RaceIrqMidScreenDma becomes a
   "between these lines" event of the renderer, and the C IRQ stages run by line number
   instead of by H/V timer.
2. Own sound. Either an SPC700 and S-DSP of our own, or a native player for the game's
   sound driver (sequence format, BRR samples, the commands on $2140-$2143). Then the
   IPL and UploadSoundDriver go away and the driver is loaded straight into our player.
3. Reset in C: the decompression already exists (DecompressToVram); the rest is setup.
4. A machine object without LakeSnes for Top Gear 1: RAM, our PPU, our APU, DMA/HDMA,
   joypads, the multiply/divide registers. Keep LakeSnes behind TG_PORT_VERIFY for the tests.
5. Tests: the frame hashes of the native run against the verify run with shift_compare.
