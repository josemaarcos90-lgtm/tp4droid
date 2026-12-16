// Zilog Z80 interpreter.
//
// Written from the Zilog Z80 CPU User Manual and "The Undocumented Z80 Documented"
// (S. Young / J. Kooijman). Opcodes are split into the fields x (bits 7-6), y (5-3) and
// z (2-0); y further splits into p (y >> 1) and q (y & 1). 8-bit register numbers follow
// the encoding B C D E H L (HL) A = 0..7, pair numbers BC DE HL SP = 0..3.
//
// DD/FD prefixes select an "index mode" (1 = IX, 2 = IY) that the main table applies to
// every HL use: HL -> IX, H/L -> IXH/IXL, (HL) -> (IX+d). An instruction that touches
// (IX+d) keeps plain H and L for its other operand. A prefix in front of an instruction
// that has no HL use simply costs 4 T-states, like a NOP.

#include "z80.h"

// Flag bits.
enum {
  FC = 0x01, FN = 0x02, FP = 0x04, F3 = 0x08, FH = 0x10, F5 = 0x20, FZ = 0x40, FS = 0x80
};

// ---------------------------------------------------------------------------
// Bus access

static uint8_t rd8(Z80* z, uint16_t adr) { return z->read(z->ctx, adr); }
static void wr8(Z80* z, uint16_t adr, uint8_t v) { z->write(z->ctx, adr, v); }

static uint16_t rd16(Z80* z, uint16_t adr) {
  uint8_t lo = rd8(z, adr);
  return (uint16_t) (lo | (rd8(z, (uint16_t) (adr + 1)) << 8));
}

static void wr16(Z80* z, uint16_t adr, uint16_t v) {
  wr8(z, adr, (uint8_t) v);
  wr8(z, (uint16_t) (adr + 1), (uint8_t) (v >> 8));
}

static uint8_t imm8(Z80* z) { return rd8(z, z->pc++); }

static uint16_t imm16(Z80* z) {
  uint16_t v = rd16(z, z->pc);
  z->pc += 2;
  return v;
}

// High byte goes to the higher address and is written first, as on the real bus.
static void push16(Z80* z, uint16_t v) {
  wr8(z, --z->sp, (uint8_t) (v >> 8));
  wr8(z, --z->sp, (uint8_t) v);
}

static uint16_t pop16(Z80* z) {
  uint16_t v = rd16(z, z->sp);
  z->sp += 2;
  return v;
}

// Every M1 cycle bumps the low 7 bits of R; bit 7 is left alone.
static void refresh(Z80* z) { z->r = (uint8_t) ((z->r & 0x80) | ((z->r + 1) & 0x7F)); }

static uint8_t fetchOpcode(Z80* z) {
  refresh(z);
  return imm8(z);
}

// ---------------------------------------------------------------------------
// Register access

static uint16_t* indexPair(Z80* z, int mode) {
  return mode == 1 ? &z->ix : mode == 2 ? &z->iy : &z->hl;
}

// BC DE HL(IX/IY) SP
static uint16_t* pairPtr(Z80* z, int p, int mode) {
  switch(p) {
    case 0: return &z->bc;
    case 1: return &z->de;
    case 2: return indexPair(z, mode);
    default: return &z->sp;
  }
}

static uint16_t getAF(Z80* z) { return (uint16_t) ((z->a << 8) | z->f); }
static void setAF(Z80* z, uint16_t v) { z->a = (uint8_t) (v >> 8); z->f = (uint8_t) v; }

static void setHigh(uint16_t* p, uint8_t v) { *p = (uint16_t) ((*p & 0x00FF) | (v << 8)); }
static void setLow(uint16_t* p, uint8_t v) { *p = (uint16_t) ((*p & 0xFF00) | v); }

// 8-bit register by number; 6 ((HL)) is never passed here.
static uint8_t getReg(Z80* z, int r, int mode) {
  switch(r) {
    case 0: return (uint8_t) (z->bc >> 8);
    case 1: return (uint8_t) z->bc;
    case 2: return (uint8_t) (z->de >> 8);
    case 3: return (uint8_t) z->de;
    case 4: return (uint8_t) (*indexPair(z, mode) >> 8);
    case 5: return (uint8_t) *indexPair(z, mode);
    default: return z->a;
  }
}

static void setReg(Z80* z, int r, int mode, uint8_t v) {
  switch(r) {
    case 0: setHigh(&z->bc, v); break;
    case 1: setLow(&z->bc, v); break;
    case 2: setHigh(&z->de, v); break;
    case 3: setLow(&z->de, v); break;
    case 4: setHigh(indexPair(z, mode), v); break;
    case 5: setLow(indexPair(z, mode), v); break;
    default: z->a = v; break;
  }
}

// Address of the memory operand: (HL), or (IX+d)/(IY+d) with d fetched from the stream.
static uint16_t memOperand(Z80* z, int mode) {
  if(mode == 0) return z->hl;
  int8_t d = (int8_t) imm8(z);
  z->wz = (uint16_t) (*indexPair(z, mode) + d);
  return z->wz;
}

// ---------------------------------------------------------------------------
// Flag helpers and ALU

static uint8_t parityFlag(uint8_t v) {
  v ^= v >> 4;
  v ^= v >> 2;
  v ^= v >> 1;
  return (v & 1) ? 0 : FP;   // P/V set on even parity
}

// S, Z and the undocumented bits 3/5 from a result byte.
static uint8_t flagsSZ(uint8_t v) { return (uint8_t) ((v & (FS | F3 | F5)) | (v ? 0 : FZ)); }
static uint8_t flagsSZP(uint8_t v) { return flagsSZ(v) | parityFlag(v); }

// op: 0 ADD, 1 ADC, 2 SUB, 3 SBC, 4 AND, 5 XOR, 6 OR, 7 CP
static void alu8(Z80* z, int op, uint8_t v) {
  unsigned a = z->a, res, carryIn;
  switch(op) {
    case 0: case 1:
      carryIn = (op == 1) ? (z->f & FC) : 0;
      res = a + v + carryIn;
      z->f = flagsSZ((uint8_t) res) | ((a ^ v ^ res) & FH)
           | (((a ^ ~v) & (a ^ res) & 0x80) ? FP : 0) | (res > 0xFF ? FC : 0);
      z->a = (uint8_t) res;
      break;
    case 2: case 3: case 7:
      carryIn = (op == 3) ? (z->f & FC) : 0;
      res = a - v - carryIn;   // wraps: bit 8 is the borrow
      z->f = (uint8_t) ((res & (FS | F3 | F5)) | ((res & 0xFF) ? 0 : FZ) | ((a ^ v ^ res) & FH)
           | (((a ^ v) & (a ^ res) & 0x80) ? FP : 0) | FN | ((res >> 8) & FC));
      if(op == 7) z->f = (uint8_t) ((z->f & ~(F3 | F5)) | (v & (F3 | F5)));   // CP: bits 3/5 from operand
      else z->a = (uint8_t) res;
      break;
    case 4: z->a &= v; z->f = flagsSZP(z->a) | FH; break;
    case 5: z->a ^= v; z->f = flagsSZP(z->a); break;
    default: z->a |= v; z->f = flagsSZP(z->a); break;
  }
}

static uint8_t inc8(Z80* z, uint8_t v) {
  uint8_t r = (uint8_t) (v + 1);
  z->f = (uint8_t) ((z->f & FC) | flagsSZ(r) | ((r & 0x0F) == 0 ? FH : 0) | (r == 0x80 ? FP : 0));
  return r;
}

static uint8_t dec8(Z80* z, uint8_t v) {
  uint8_t r = (uint8_t) (v - 1);
  z->f = (uint8_t) ((z->f & FC) | FN | flagsSZ(r) | ((r & 0x0F) == 0x0F ? FH : 0) | (r == 0x7F ? FP : 0));
  return r;
}

// ADD HL,rr: S Z P/V kept, H from bit 11, C from bit 15, bits 3/5 from the result's high byte.
static uint16_t add16(Z80* z, uint16_t a, uint16_t b) {
  uint32_t res = (uint32_t) a + b;
  z->wz = (uint16_t) (a + 1);
  z->f = (uint8_t) ((z->f & (FS | FZ | FP)) | ((res >> 8) & (F3 | F5))
       | (((a ^ b ^ res) >> 8) & FH) | ((res >> 16) & FC));
  return (uint16_t) res;
}

// ADC HL,rr (sub = false) and SBC HL,rr (sub = true): full flags from the 16-bit result.
static uint16_t adcSbc16(Z80* z, uint16_t a, uint16_t b, bool sub) {
  uint32_t c = z->f & FC;
  uint32_t res = sub ? (uint32_t) a - b - c : (uint32_t) a + b + c;
  uint32_t overflow = sub ? ((a ^ b) & (a ^ res) & 0x8000) : ((a ^ ~b) & (a ^ res) & 0x8000);
  z->wz = (uint16_t) (a + 1);
  z->f = (uint8_t) (((res >> 8) & (FS | F3 | F5)) | ((res & 0xFFFF) ? 0 : FZ)
       | (((a ^ b ^ res) >> 8) & FH) | (overflow ? FP : 0) | (sub ? FN : 0) | ((res >> 16) & FC));
  return (uint16_t) res;
}

// CB rotate/shift group, y: RLC RRC RL RR SLA SRA SLL SRL.
static uint8_t shiftOp(Z80* z, int y, uint8_t v) {
  uint8_t r, out;
  switch(y) {
    case 0: out = v >> 7; r = (uint8_t) ((v << 1) | out); break;
    case 1: out = v & 1; r = (uint8_t) ((v >> 1) | (out << 7)); break;
    case 2: out = v >> 7; r = (uint8_t) ((v << 1) | (z->f & FC)); break;
    case 3: out = v & 1; r = (uint8_t) ((v >> 1) | ((z->f & FC) << 7)); break;
    case 4: out = v >> 7; r = (uint8_t) (v << 1); break;
    case 5: out = v & 1; r = (uint8_t) ((v >> 1) | (v & 0x80)); break;
    case 6: out = v >> 7; r = (uint8_t) ((v << 1) | 1); break;   // undocumented SLL
    default: out = v & 1; r = v >> 1; break;
  }
  z->f = flagsSZP(r) | out;
  return r;
}

// BIT b,v. `xy` supplies bits 3/5 (the register itself, or an internal address byte).
static void bitTest(Z80* z, int b, uint8_t v, uint8_t xy) {
  uint8_t m = (uint8_t) (v & (1 << b));
  z->f = (uint8_t) ((z->f & FC) | FH | (xy & (F3 | F5)) | (m ? (m & FS) : (FZ | FP)));
}

static void daa(Z80* z) {
  uint8_t a = z->a, f = z->f, fix = 0, carry = f & FC, half;
  if((f & FH) || (a & 0x0F) > 9) fix |= 0x06;
  if(carry || a > 0x99) { fix |= 0x60; carry = FC; }
  if(f & FN) {
    half = ((f & FH) && (a & 0x0F) < 6) ? FH : 0;
    z->a = (uint8_t) (a - fix);
  } else {
    half = ((a & 0x0F) > 9) ? FH : 0;
    z->a = (uint8_t) (a + fix);
  }
  z->f = (uint8_t) (flagsSZP(z->a) | (f & FN) | half | carry);
}

// NZ Z NC C PO PE P M
static bool condition(Z80* z, int y) {
  static const uint8_t mask[4] = { FZ, FC, FP, FS };
  bool set = (z->f & mask[y >> 1]) != 0;
  return (y & 1) ? set : !set;
}

// ---------------------------------------------------------------------------
// CB and DDCB/FDCB groups

static int execCB(Z80* z, uint8_t op) {
  int x = op >> 6, y = (op >> 3) & 7, r = op & 7;
  uint8_t v = (r == 6) ? rd8(z, z->hl) : getReg(z, r, 0);
  switch(x) {
    case 0: v = shiftOp(z, y, v); break;
    case 1:
      bitTest(z, y, v, r == 6 ? (uint8_t) (z->wz >> 8) : v);
      return r == 6 ? 12 : 8;
    case 2: v &= (uint8_t) ~(1 << y); break;
    default: v |= (uint8_t) (1 << y); break;
  }
  if(r == 6) {
    wr8(z, z->hl, v);
    return 15;
  }
  setReg(z, r, 0, v);
  return 8;
}

// DD CB d op / FD CB d op. Non-BIT results are also copied to register r unless r is 6.
// Returns T-states without the 4 of the DD/FD prefix.
static int execIndexedCB(Z80* z, int mode, int8_t d, uint8_t op) {
  int x = op >> 6, y = (op >> 3) & 7, r = op & 7;
  uint16_t adr = (uint16_t) (*indexPair(z, mode) + d);
  uint8_t v = rd8(z, adr);
  z->wz = adr;
  switch(x) {
    case 0: v = shiftOp(z, y, v); break;
    case 1: bitTest(z, y, v, (uint8_t) (adr >> 8)); return 16;
    case 2: v &= (uint8_t) ~(1 << y); break;
    default: v |= (uint8_t) (1 << y); break;
  }
  wr8(z, adr, v);
  if(r != 6) setReg(z, r, 0, v);
  return 19;
}

// ---------------------------------------------------------------------------
// ED group

// Block transfer/compare/IO: y 4..7 = I, D, IR, DR; kind 0..3 = LD, CP, IN, OUT.
static int blockOp(Z80* z, int y, int kind) {
  bool repeat = y >= 6;
  uint16_t step = (y & 1) ? 0xFFFF : 1;
  switch(kind) {
    case 0: {   // LDI LDD LDIR LDDR
      uint8_t v = rd8(z, z->hl);
      wr8(z, z->de, v);
      z->hl += step;
      z->de += step;
      z->bc--;
      uint8_t n = (uint8_t) (v + z->a);
      z->f = (uint8_t) ((z->f & (FS | FZ | FC)) | (z->bc ? FP : 0) | (n & F3) | ((n << 4) & F5));
      if(repeat && z->bc) { z->pc -= 2; return 21; }
      return 16;
    }
    case 1: {   // CPI CPD CPIR CPDR
      uint8_t v = rd8(z, z->hl);
      uint8_t res = (uint8_t) (z->a - v);
      uint8_t half = (z->a ^ v ^ res) & FH;
      z->hl += step;
      z->bc--;
      uint8_t n = (uint8_t) (res - (half ? 1 : 0));
      z->f = (uint8_t) ((z->f & FC) | FN | (res & FS) | (res ? 0 : FZ) | half | (z->bc ? FP : 0)
           | (n & F3) | ((n << 4) & F5));
      if(repeat && z->bc && res) { z->pc -= 2; return 21; }
      return 16;
    }
    default: {  // INI IND INIR INDR / OUTI OUTD OTIR OTDR
      uint8_t v, b;
      unsigned k;
      if(kind == 2) {
        v = z->in(z->ctx, z->bc);
        wr8(z, z->hl, v);
        z->hl += step;
        z->bc -= 0x100;
        k = v + (uint8_t) (z->bc + step);   // C after the +-1
      } else {
        v = rd8(z, z->hl);
        z->bc -= 0x100;                     // B is decremented before it goes on the bus
        z->out(z->ctx, z->bc, v);
        z->hl += step;
        k = v + (uint8_t) z->hl;            // L after the +-1
      }
      b = (uint8_t) (z->bc >> 8);
      z->f = (uint8_t) (flagsSZ(b) | ((v & 0x80) ? FN : 0) | (k > 0xFF ? (FH | FC) : 0)
           | parityFlag((uint8_t) ((k & 7) ^ b)));
      if(repeat && b) { z->pc -= 2; return 21; }
      return 16;
    }
  }
}

static int execED(Z80* z, uint8_t op) {
  int x = op >> 6, y = (op >> 3) & 7, r = op & 7, p = y >> 1, q = y & 1;
  if(x == 2 && r <= 3 && y >= 4) return blockOp(z, y, r);
  if(x != 1) return 8;   // undefined: two-byte NOP

  switch(r) {
    case 0: {   // IN r,(C); y = 6 only sets flags
      uint8_t v = z->in(z->ctx, z->bc);
      if(y != 6) setReg(z, y, 0, v);
      z->f = (uint8_t) ((z->f & FC) | flagsSZP(v));
      z->wz = (uint16_t) (z->bc + 1);
      return 12;
    }
    case 1:     // OUT (C),r; y = 6 sends 0 (NMOS part)
      z->out(z->ctx, z->bc, y == 6 ? 0 : getReg(z, y, 0));
      z->wz = (uint16_t) (z->bc + 1);
      return 12;
    case 2:     // SBC HL,rr / ADC HL,rr
      z->hl = adcSbc16(z, z->hl, *pairPtr(z, p, 0), q == 0);
      return 15;
    case 3: {   // LD (nn),rr / LD rr,(nn)
      uint16_t adr = imm16(z);
      if(q) *pairPtr(z, p, 0) = rd16(z, adr);
      else wr16(z, adr, *pairPtr(z, p, 0));
      z->wz = (uint16_t) (adr + 1);
      return 20;
    }
    case 4: {   // NEG (all eight encodings)
      uint8_t v = z->a;
      z->a = 0;
      alu8(z, 2, v);
      return 8;
    }
    case 5:     // RETN / RETI (all encodings restore IFF1 from IFF2)
      z->iff1 = z->iff2;
      z->pc = pop16(z);
      z->wz = z->pc;
      return 14;
    case 6: {
      static const uint8_t modes[4] = { 0, 0, 1, 2 };   // the "IM 0/1" encodings act as IM 0
      z->im = modes[y & 3];
      return 8;
    }
    default:
      switch(y) {
        case 0: z->i = z->a; return 9;
        case 1: z->r = z->a; return 9;
        case 2: case 3:   // LD A,I / LD A,R: P/V reflects IFF2
          z->a = (y == 2) ? z->i : z->r;
          z->f = (uint8_t) ((z->f & FC) | flagsSZ(z->a) | (z->iff2 ? FP : 0));
          return 9;
        case 4: case 5: { // RRD / RLD: nibble rotate between A and (HL)
          uint8_t m = rd8(z, z->hl), lowA = z->a & 0x0F;
          if(y == 4) {
            z->a = (uint8_t) ((z->a & 0xF0) | (m & 0x0F));
            m = (uint8_t) ((lowA << 4) | (m >> 4));
          } else {
            z->a = (uint8_t) ((z->a & 0xF0) | (m >> 4));
            m = (uint8_t) ((m << 4) | lowA);
          }
          wr8(z, z->hl, m);
          z->wz = (uint16_t) (z->hl + 1);
          z->f = (uint8_t) ((z->f & FC) | flagsSZP(z->a));
          return 18;
        }
        default: return 8;
      }
  }
}

// ---------------------------------------------------------------------------
// Unprefixed group (with the DD/FD index mode applied)

static int execMain(Z80* z, uint8_t op, int mode) {
  int x = op >> 6, y = (op >> 3) & 7, r = op & 7, p = y >> 1, q = y & 1;
  int idxExtra = mode ? 8 : 0;   // extra T-states for fetching d and adding it
  uint16_t* hl = indexPair(z, mode);
  uint16_t adr;
  uint8_t v;

  switch(x) {
  case 0:
    switch(r) {
    case 0:
      if(y == 0) return 4;                          // NOP
      if(y == 1) {                                  // EX AF,AF'
        uint16_t t = getAF(z);
        setAF(z, z->af2);
        z->af2 = t;
        return 4;
      }
      {
        int8_t d = (int8_t) imm8(z);
        bool jump;
        int taken = 12, skipped = 7;
        if(y == 2) {                                // DJNZ
          z->bc -= 0x100;
          jump = (z->bc >> 8) != 0;
          taken = 13; skipped = 8;
        } else {
          jump = (y == 3) || condition(z, y - 4);   // JR / JR cc
        }
        if(!jump) return skipped;
        z->pc = (uint16_t) (z->pc + d);
        z->wz = z->pc;
        return taken;
      }
    case 1:
      if(q == 0) { *pairPtr(z, p, mode) = imm16(z); return 10; }   // LD rr,nn
      *hl = add16(z, *hl, *pairPtr(z, p, mode));                    // ADD HL,rr
      return 11;
    case 2:
      switch(y) {   // q = 0 stores, q = 1 loads; p = (BC) (DE) (nn)HL (nn)A
        case 0: wr8(z, z->bc, z->a); z->wz = (uint16_t) ((z->a << 8) | ((z->bc + 1) & 0xFF)); return 7;
        case 1: z->a = rd8(z, z->bc); z->wz = (uint16_t) (z->bc + 1); return 7;
        case 2: wr8(z, z->de, z->a); z->wz = (uint16_t) ((z->a << 8) | ((z->de + 1) & 0xFF)); return 7;
        case 3: z->a = rd8(z, z->de); z->wz = (uint16_t) (z->de + 1); return 7;
        case 4: adr = imm16(z); wr16(z, adr, *hl); z->wz = (uint16_t) (adr + 1); return 16;
        case 5: adr = imm16(z); *hl = rd16(z, adr); z->wz = (uint16_t) (adr + 1); return 16;
        case 6: adr = imm16(z); wr8(z, adr, z->a); z->wz = (uint16_t) ((z->a << 8) | ((adr + 1) & 0xFF)); return 13;
        default: adr = imm16(z); z->a = rd8(z, adr); z->wz = (uint16_t) (adr + 1); return 13;
      }
    case 3:                                         // INC rr / DEC rr (no flags)
      if(q == 0) (*pairPtr(z, p, mode))++;
      else (*pairPtr(z, p, mode))--;
      return 6;
    case 4: case 5:                                 // INC r / DEC r
      if(y == 6) {
        adr = memOperand(z, mode);
        v = rd8(z, adr);
        wr8(z, adr, r == 4 ? inc8(z, v) : dec8(z, v));
        return 11 + idxExtra;
      }
      v = getReg(z, y, mode);
      setReg(z, y, mode, r == 4 ? inc8(z, v) : dec8(z, v));
      return 4;
    case 6:                                         // LD r,n
      if(y == 6) {
        adr = memOperand(z, mode);
        wr8(z, adr, imm8(z));
        return mode ? 15 : 10;                      // d and n fetches overlap the add
      }
      setReg(z, y, mode, imm8(z));
      return 7;
    default:
      switch(y) {
        case 0: case 1: case 2: case 3: {           // RLCA RRCA RLA RRA: S Z P/V kept
          uint8_t keep = z->f & (FS | FZ | FP);
          z->a = shiftOp(z, y, z->a);
          z->f = (uint8_t) (keep | (z->a & (F3 | F5)) | (z->f & FC));
          break;
        }
        case 4: daa(z); break;
        case 5:                                     // CPL
          z->a = (uint8_t) ~z->a;
          z->f = (uint8_t) ((z->f & (FS | FZ | FP | FC)) | FH | FN | (z->a & (F3 | F5)));
          break;
        case 6:                                     // SCF
          z->f = (uint8_t) ((z->f & (FS | FZ | FP)) | (z->a & (F3 | F5)) | FC);
          break;
        default:                                    // CCF: old carry goes to H
          z->f = (uint8_t) ((z->f & (FS | FZ | FP)) | (z->a & (F3 | F5))
               | ((z->f & FC) ? FH : FC));
          break;
      }
      return 4;
    }

  case 1:
    if(op == 0x76) { z->halted = true; return 4; }   // HALT
    if(r == 6) {                                      // LD r,(HL)
      adr = memOperand(z, mode);
      setReg(z, y, 0, rd8(z, adr));
      return 7 + idxExtra;
    }
    if(y == 6) {                                      // LD (HL),r
      adr = memOperand(z, mode);
      wr8(z, adr, getReg(z, r, 0));
      return 7 + idxExtra;
    }
    setReg(z, y, mode, getReg(z, r, mode));
    return 4;

  case 2:                                             // ALU A,r
    if(r == 6) {
      adr = memOperand(z, mode);
      alu8(z, y, rd8(z, adr));
      return 7 + idxExtra;
    }
    alu8(z, y, getReg(z, r, mode));
    return 4;

  default:
    switch(r) {
    case 0:                                           // RET cc
      if(!condition(z, y)) return 5;
      z->pc = pop16(z);
      z->wz = z->pc;
      return 11;
    case 1:
      if(q == 0) {                                    // POP rr (AF for p = 3)
        uint16_t w = pop16(z);
        if(p == 3) setAF(z, w);
        else *pairPtr(z, p, mode) = w;
        return 10;
      }
      switch(p) {
        case 0: z->pc = pop16(z); z->wz = z->pc; return 10;   // RET
        case 1: {                                              // EXX
          uint16_t t;
          t = z->bc; z->bc = z->bc2; z->bc2 = t;
          t = z->de; z->de = z->de2; z->de2 = t;
          t = z->hl; z->hl = z->hl2; z->hl2 = t;
          return 4;
        }
        case 2: z->pc = *hl; return 4;                         // JP (HL)
        default: z->sp = *hl; return 6;                        // LD SP,HL
      }
    case 2:                                           // JP cc,nn
      adr = imm16(z);
      z->wz = adr;
      if(condition(z, y)) z->pc = adr;
      return 10;
    case 3:
      switch(y) {
        case 0: z->pc = imm16(z); z->wz = z->pc; return 10;  // JP nn
        case 2:                                               // OUT (n),A
          v = imm8(z);
          z->out(z->ctx, (uint16_t) ((z->a << 8) | v), z->a);
          return 11;
        case 3:                                               // IN A,(n): no flags
          v = imm8(z);
          z->a = z->in(z->ctx, (uint16_t) ((z->a << 8) | v));
          return 11;
        case 4: {                                             // EX (SP),HL
          uint16_t t = rd16(z, z->sp);
          wr16(z, z->sp, *hl);
          *hl = t;
          z->wz = t;
          return 19;
        }
        case 5: {                                             // EX DE,HL (never IX/IY)
          uint16_t t = z->de;
          z->de = z->hl;
          z->hl = t;
          return 4;
        }
        case 6: z->iff1 = z->iff2 = false; return 4;          // DI
        case 7:                                               // EI
          z->iff1 = z->iff2 = true;
          z->eiDelay = true;
          return 4;
        default: return 4;   // CB is decoded before we get here
      }
    case 4:                                           // CALL cc,nn
      adr = imm16(z);
      z->wz = adr;
      if(!condition(z, y)) return 10;
      push16(z, z->pc);
      z->pc = adr;
      return 17;
    case 5:
      if(q == 0) {                                    // PUSH rr (AF for p = 3)
        push16(z, p == 3 ? getAF(z) : *pairPtr(z, p, mode));
        return 11;
      }
      // p = 0: CALL nn (DD, ED and FD are decoded before we get here)
      adr = imm16(z);
      z->wz = adr;
      push16(z, z->pc);
      z->pc = adr;
      return 17;
    case 6:                                           // ALU A,n
      alu8(z, y, imm8(z));
      return 7;
    default:                                          // RST y*8
      push16(z, z->pc);
      z->pc = (uint16_t) (y << 3);
      z->wz = z->pc;
      return 11;
    }
  }
}

// One instruction including its prefixes.
static int execute(Z80* z) {
  int cycles = 0, mode = 0;
  uint8_t op = fetchOpcode(z);
  while(op == 0xDD || op == 0xFD) {   // the last of a run of prefixes wins
    mode = (op == 0xDD) ? 1 : 2;
    cycles += 4;
    op = fetchOpcode(z);
  }
  if(op == 0xED) return cycles + execED(z, fetchOpcode(z));   // ED cancels DD/FD
  if(op == 0xCB) {
    if(mode) {
      int8_t d = (int8_t) imm8(z);
      uint8_t sub = imm8(z);   // not an M1 cycle: R is not bumped
      return cycles + execIndexedCB(z, mode, d, sub);
    }
    return cycles + execCB(z, fetchOpcode(z));
  }
  return cycles + execMain(z, op, mode);
}

// ---------------------------------------------------------------------------
// Public API

void z80_reset(Z80* z) {
  z->a = 0xFF;
  z->f = 0xFF;
  z->bc = z->de = z->hl = 0xFFFF;
  z->af2 = z->bc2 = z->de2 = z->hl2 = 0xFFFF;
  z->ix = z->iy = 0xFFFF;
  z->sp = 0xFFFF;
  z->pc = 0;
  z->i = 0;
  z->r = 0;
  z->iff1 = z->iff2 = false;
  z->im = 0;
  z->halted = false;
  z->eiDelay = false;
  z->nmiPending = false;
  z->wz = 0;
}

void z80_nmi(Z80* z) { z->nmiPending = true; }

int z80_step(Z80* z) {
  if(z->nmiPending) {                       // NMI: RST 66h, IFF2 keeps the old IFF1
    z->nmiPending = false;
    z->halted = false;
    z->eiDelay = false;
    z->iff1 = false;
    refresh(z);
    push16(z, z->pc);
    z->pc = 0x0066;
    z->wz = z->pc;
    return 11;
  }
  if(z->intLine && z->iff1 && !z->eiDelay) {
    z->halted = false;
    z->iff1 = z->iff2 = false;
    refresh(z);
    push16(z, z->pc);
    if(z->im == 2) {                        // vector table at I:bus byte (bus floats to FFh)
      z->pc = rd16(z, (uint16_t) ((z->i << 8) | 0xFF));
      z->wz = z->pc;
      return 19;
    }
    z->pc = 0x0038;                         // IM 1, and IM 0 reading FFh = RST 38h
    z->wz = z->pc;
    return 13;
  }
  z->eiDelay = false;
  if(z->halted) {                           // HALT keeps running NOP cycles
    refresh(z);
    return 4;
  }
  return execute(z);
}

int z80_run(Z80* z, int cycles) {
  int done = 0;
  while(done < cycles) done += z80_step(z);
  return done;
}
