#!/usr/bin/env python3
"""Disassembles a NEC uPD77C25 firmware dump (DSP-1 to DSP-4: 2048 program words of 3 bytes,
then 1024 data words of 2 bytes, little-endian), for studying what the chip does.

    tools/necdsp_disasm.py dsp4.bin > dsp4.lst

The dump is your own and stays local; nothing from it is kept in this repository.
Notation: A, B accumulators; TR, TRB temporaries; DP data RAM pointer; RP data ROM pointer;
K*L multiplier inputs, M:N product (M = high word, N = low word, already shifted left 1);
RAM[DP] data RAM; ROM[RP] data ROM; DR data register (the SNES side), SR status.
"""
import sys

SRC = ["TRB", "A", "B", "TR", "DP", "RP", "ROM[RP]", "SGN", "DR", "DRNF", "SR", "SIM", "SIL", "K", "L", "RAM[DP]"]
DST = ["-", "A", "B", "TR", "DP", "RP", "DR", "SR", "SOL", "SOM", "K", "K,L=ROM", "L,K=RAM[DP|40]", "L", "TRB", "RAM[DP]"]
PSEL = ["RAM[DP]", "IDB", "M", "N"]
ALU = [None, "OR", "AND", "XOR", "SUB", "ADD", "SBB", "ADC", "DEC", "INC", "NOT", "SHR1", "SHL1", "SHL2", "SHL4", "XCHG"]
COND = {
    0x080: "!CA", 0x082: "CA", 0x084: "!CB", 0x086: "CB", 0x088: "!ZA", 0x08a: "ZA", 0x08c: "!ZB", 0x08e: "ZB",
    0x090: "!OV0A", 0x092: "OV0A", 0x094: "!OV0B", 0x096: "OV0B", 0x098: "!OV1A", 0x09a: "OV1A", 0x09c: "!OV1B",
    0x09e: "OV1B", 0x0a0: "!S0A", 0x0a2: "S0A", 0x0a4: "!S0B", 0x0a6: "S0B", 0x0a8: "!S1A", 0x0aa: "S1A",
    0x0ac: "!S1B", 0x0ae: "S1B", 0x0b0: "DPL==0", 0x0b1: "DPL!=0", 0x0b2: "DPL==F", 0x0b3: "DPL!=F",
    0x0bc: "!RQM", 0x0be: "RQM", 0x100: "always", 0x140: "call",
}


def op_text(w):
    psel, alu, asl = (w >> 20) & 3, (w >> 16) & 15, (w >> 15) & 1
    dpl, dphm, rpdcr = (w >> 13) & 3, (w >> 9) & 15, (w >> 8) & 1
    src, dst = (w >> 4) & 15, w & 15
    parts = []
    if alu:
        acc = "B" if asl else "A"
        if alu in (8, 9, 10, 11, 12, 13, 14, 15):
            parts.append(f"{acc}={ALU[alu]}({acc})")
        else:
            # P is the bus value (the source, read before the ALU changes anything) when
            # pselect is IDB.
            parts.append(f"{acc}={acc} {ALU[alu]} {SRC[src] if psel == 1 else PSEL[psel]}")
    if dst:
        # Moves take the source as it was before this word's ALU operation.
        old = "'" if alu and ((src == 1 and not asl) or (src == 2 and asl)) else ""
        parts.append(f"{DST[dst]}<-{SRC[src]}{old}")
    elif src and not alu:
        parts.append(f"(read {SRC[src]})")
    if dpl == 1: parts.append("DPL++")
    elif dpl == 2: parts.append("DPL--")
    elif dpl == 3: parts.append("DPL=0")
    if dphm: parts.append(f"DPH^={dphm:x}")
    if rpdcr: parts.append("RP--")
    return "; ".join(parts) if parts else "nop"


def main():
    d = open(sys.argv[1], "rb").read()
    prog = [d[i * 3] | d[i * 3 + 1] << 8 | d[i * 3 + 2] << 16 for i in range(2048)]
    targets = set()
    for w in prog:
        if w >> 22 == 2:
            targets.add((w >> 2) & 0x7ff)
    last = max(i for i, w in enumerate(prog) if w not in (0, 0xFFFFFF))
    for pc in range(last + 1):
        w = prog[pc]
        kind = w >> 22
        if kind in (0, 1):
            t = op_text(w) + ("; RET" if kind == 1 else "")
        elif kind == 2:
            brch, na = (w >> 13) & 0x1FF, (w >> 2) & 0x7FF
            c = COND.get(brch, f"?{brch:03x}")
            t = f"CALL {na:03x}" if c == "call" else f"JMP {na:03x}" if c == "always" else f"JMP {na:03x} if {c}"
        else:
            t = f"{DST[w & 15]}<-#{(w >> 6) & 0xFFFF:04x}"
        label = "L" if pc in targets else " "
        print(f"{label}{pc:03x}: {w:06x}  {t}")


if __name__ == "__main__":
    main()
