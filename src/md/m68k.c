// Motorola 68000 interpreter and disassembler (see m68k.h).
//
// Written from the public documentation of the part: the M68000 Programmer's Reference
// Manual for the encodings, the effective addresses and the exception frames, and the
// M68000 User's Manual's instruction timing tables for the clocks. Not derived from any
// emulator source.
//
// One decoder fills an Insn out of the instruction's words; m68k_step executes it and
// m68k_disassemble prints it, so the two always agree on what a word means.

#include "m68k.h"

#include <stdio.h>
#include <string.h>

enum { SZ_B = 0, SZ_W = 1, SZ_L = 2 };

// Effective address: the six register modes, the four memory modes, the immediate.
enum { EA_DN = 0, EA_AN, EA_IND, EA_POST, EA_PRE, EA_D16, EA_IDX, EA_ABSW, EA_ABSL, EA_PCD16, EA_PCIDX, EA_IMM, EA_NONE };

// One operand as the decoder found it. Nothing is read from memory at this point: the
// register changes and the bus cycles of (An)+ and -(An) happen when the instruction runs.
typedef struct {
  uint8_t mode, reg;
  uint8_t xreg, xsize; // index register of the d8 forms: 0 = .W (sign extended), 1 = .L
  int32_t disp;        // d16 or d8
  uint32_t abs;        // absolute address
  uint32_t imm;        // immediate, zero extended
  uint32_t pcBase;     // address the PC-relative forms are relative to
} Operand;

typedef enum {
  OP_NONE = 0,
  OP_ORI, OP_ANDI, OP_SUBI, OP_ADDI, OP_EORI, OP_CMPI,
  OP_ORI_CCR, OP_ORI_SR, OP_ANDI_CCR, OP_ANDI_SR, OP_EORI_CCR, OP_EORI_SR,
  OP_BIT,       // type: 0 BTST, 1 BCHG, 2 BCLR, 3 BSET; dir: 1 = the bit number is in a Dn
  OP_MOVE, OP_MOVEA, OP_MOVEQ, OP_MOVEM, OP_MOVEP,
  OP_MOVE_SR, OP_MOVE_TO_SR, OP_MOVE_CCR, OP_MOVE_USP,
  OP_NEGX, OP_CLR, OP_NEG, OP_NOT, OP_TST,
  OP_ABCD, OP_SBCD, OP_NBCD,
  OP_ADDX, OP_SUBX, OP_CMPM,
  OP_PEA, OP_SWAP, OP_EXT, OP_EXG, OP_TAS,
  OP_LINK, OP_UNLK, OP_TRAP, OP_TRAPV, OP_RTE, OP_RTS, OP_RESET, OP_NOP, OP_STOP, OP_RTR,
  OP_JSR, OP_JMP, OP_CHK, OP_LEA,
  OP_ARITH,     // opmode: 0 OR, 1 AND, 2 SUB, 3 ADD, 5 EOR, 6 CMP; dir: 1 = Dn to <ea>
  OP_ADDA, OP_SUBA, OP_CMPA,
  OP_ADDQ, OP_SUBQ,
  OP_DIVU, OP_DIVS, OP_MULU, OP_MULS,
  OP_SHIFT,     // type: 0 AS, 1 LS, 2 ROX, 3 RO; dir: 1 = left; reg: 1 = count in a Dn
  OP_BCC, OP_DBCC, OP_SCC,
  OP_ILLEGAL, OP_LINEA, OP_LINEF
} OpId;

typedef struct {
  uint8_t id;
  uint8_t size;    // SZ_*
  uint8_t opmode;
  uint8_t dir;
  uint8_t type;
  uint8_t cond;
  uint8_t vec;
  uint8_t reg;     // primary register, as the instruction names it
  uint8_t count;   // shift count, quick constant, data register of a bit operation
  uint16_t mask;   // MOVEM register list
  uint32_t imm;    // STOP / LINK immediate
  Operand ea[2];
} Insn;

// Reads the instruction's words, either from the bus (execution) or from a flat image
// (disassembly). The decoder only asks for the words it needs.
typedef struct {
  const uint8_t* img; // NULL when running
  size_t size;
  M68k* m;
  uint32_t adr;       // address of the next word
  uint16_t word[8];
  int count;
  bool fault;         // a word came from an odd address
} Reader;

static const uint32_t kMask[3] = {0xFFu, 0xFFFFu, 0xFFFFFFFFu};
static const uint32_t kSign[3] = {0x80u, 0x8000u, 0x80000000u};

// ---------------------------------------------------------------------------
// Bus

static uint16_t read16(M68k* m, uint32_t adr) { return m->read16(m->ctx, adr); }
static void write16(M68k* m, uint32_t adr, uint16_t val) { m->write16(m->ctx, adr, val); }
static uint8_t read8(M68k* m, uint32_t adr) { return m->read8(m->ctx, adr); }
static void write8(M68k* m, uint32_t adr, uint8_t val) { m->write8(m->ctx, adr, val); }

static uint32_t read32(M68k* m, uint32_t adr) {
  return ((uint32_t) read16(m, adr) << 16) | read16(m, adr + 2);
}

static void write32(M68k* m, uint32_t adr, uint32_t val) {
  write16(m, adr, (uint16_t) (val >> 16));
  write16(m, adr + 2, (uint16_t) val);
}

static void addressError(M68k* m, uint32_t adr, uint16_t ir);

// A word or a long has to start on an even address; the part raises the address error
// instead of splitting the access. The instruction does not restart afterwards, as the
// real one would: a game that gets here is already broken.
static bool misaligned(M68k* m, uint32_t adr, int size) {
  if(size == SZ_B || (adr & 1) == 0) return false;
  addressError(m, adr, 0);
  return true;
}

static uint32_t readSized(M68k* m, uint32_t adr, int size) {
  if(misaligned(m, adr, size)) return 0;
  if(size == SZ_B) return read8(m, adr);
  if(size == SZ_W) return read16(m, adr);
  return read32(m, adr);
}

static void writeSized(M68k* m, uint32_t adr, int size, uint32_t val) {
  if(misaligned(m, adr, size)) return;
  if(size == SZ_B) write8(m, adr, (uint8_t) val);
  else if(size == SZ_W) write16(m, adr, (uint16_t) val);
  else write32(m, adr, val);
}

// ---------------------------------------------------------------------------
// Status register

static bool flag(const M68k* m, uint16_t f) { return (m->sr & f) != 0; }

static void setFlag(M68k* m, uint16_t f, bool on) {
  if(on) m->sr |= f;
  else m->sr &= (uint16_t) ~f;
}

static int intMask(const M68k* m) { return (m->sr & M68K_I) >> 8; }

// Supervisor state, and with it which stack pointer is a[7].
static void setSupervisor(M68k* m, bool on) {
  if(on == flag(m, M68K_S)) return;
  if(on) {
    m->usp = m->a[7];
    m->a[7] = m->ssp;
    m->sr |= M68K_S;
  } else {
    m->ssp = m->a[7];
    m->a[7] = m->usp;
    m->sr &= (uint16_t) ~M68K_S;
  }
}

static void push16(M68k* m, uint16_t v) {
  m->a[7] -= 2;
  write16(m, m->a[7], v);
}

static void push32(M68k* m, uint32_t v) {
  m->a[7] -= 4;
  write32(m, m->a[7], v);
}

static uint16_t pop16(M68k* m) {
  uint16_t v = read16(m, m->a[7]);
  m->a[7] += 2;
  return v;
}

static uint32_t pop32(M68k* m) {
  uint32_t v = read32(m, m->a[7]);
  m->a[7] += 4;
  return v;
}

static bool condition(const M68k* m, int cond) {
  bool n = flag(m, M68K_N), z = flag(m, M68K_Z), v = flag(m, M68K_V), c = flag(m, M68K_C);
  switch(cond) {
    case 0x0: return true;          // T
    case 0x1: return false;         // F
    case 0x2: return !c && !z;      // HI
    case 0x3: return c || z;        // LS
    case 0x4: return !c;            // CC
    case 0x5: return c;             // CS
    case 0x6: return !z;            // NE
    case 0x7: return z;             // EQ
    case 0x8: return !v;            // VC
    case 0x9: return v;             // VS
    case 0xA: return !n;            // PL
    case 0xB: return n;             // MI
    case 0xC: return n == v;        // GE
    case 0xD: return n != v;        // LT
    case 0xE: return !z && (n == v); // GT
    default: return z || (n != v);  // LE
  }
}

// ---------------------------------------------------------------------------
// Flags of the arithmetic and logic instructions

static void setNZ(M68k* m, uint32_t v, int size) {
  v &= kMask[size];
  setFlag(m, M68K_N, (v & kSign[size]) != 0);
  setFlag(m, M68K_Z, v == 0);
}

// a + b + X. Sets N Z V C X.
static uint32_t addFlags(M68k* m, uint32_t a, uint32_t b, int size, bool withX) {
  uint32_t mask = kMask[size], sign = kSign[size];
  uint64_t x = withX && flag(m, M68K_X) ? 1 : 0;
  uint64_t r = (uint64_t) (a & mask) + (b & mask) + x;
  uint32_t res = (uint32_t) r & mask;
  bool c = size == SZ_L ? (r >> 32) != 0 : (r & ((uint64_t) sign << 1)) != 0;
  bool v = ((~(a ^ b) & (a ^ res)) & sign) != 0;
  setFlag(m, M68K_C, c);
  setFlag(m, M68K_X, c);
  setFlag(m, M68K_V, v);
  setNZ(m, res, size);
  return res;
}

// a - b - X. Sets N Z V C X.
static uint32_t subFlags(M68k* m, uint32_t a, uint32_t b, int size, bool withX) {
  uint32_t mask = kMask[size], sign = kSign[size];
  int64_t x = withX && flag(m, M68K_X) ? 1 : 0;
  int64_t r = (int64_t) (a & mask) - (int64_t) (b & mask) - x;
  uint32_t res = (uint32_t) r & mask;
  bool c = r < 0;
  bool v = (((a ^ b) & (a ^ res)) & sign) != 0;
  setFlag(m, M68K_C, c);
  setFlag(m, M68K_X, c);
  setFlag(m, M68K_V, v);
  setNZ(m, res, size);
  return res;
}

// CMP / CMPA / CMPI / CMPM: the flags of a - b, except X, which compares leave alone.
static void cmpFlags(M68k* m, uint32_t a, uint32_t b, int size) {
  bool x = flag(m, M68K_X);
  subFlags(m, a, b, size, false);
  setFlag(m, M68K_X, x);
}

// ---------------------------------------------------------------------------
// Reader

static uint16_t fetchWord(Reader* r) {
  uint16_t w;
  if(r->count >= (int) (sizeof(r->word) / sizeof(r->word[0]))) return 0;
  if(r->m != NULL) {
    if(r->adr & 1) {
      r->fault = true;
      w = 0;
    } else {
      w = read16(r->m, r->adr);
    }
  } else {
    w = (size_t) r->adr + 1 < r->size ? (uint16_t) ((r->img[r->adr] << 8) | r->img[r->adr + 1]) : 0;
  }
  r->word[r->count++] = w;
  r->adr += 2;
  return w;
}

// ---------------------------------------------------------------------------
// Effective addresses

static Operand decodeEa(Reader* r, int field, int size) {
  Operand o;
  memset(&o, 0, sizeof o);
  int mode = (field >> 3) & 7, reg = field & 7;
  o.reg = (uint8_t) reg;
  switch(mode) {
    case 0: o.mode = EA_DN; break;
    case 1: o.mode = EA_AN; break;
    case 2: o.mode = EA_IND; break;
    case 3: o.mode = EA_POST; break;
    case 4: o.mode = EA_PRE; break;
    case 5: o.mode = EA_D16; o.disp = (int16_t) fetchWord(r); break;
    case 6: {
      o.mode = EA_IDX;
      uint16_t e = fetchWord(r);
      o.disp = (int8_t) (e & 0xFF);
      o.xreg = (uint8_t) ((e >> 12) & 0x0F);
      o.xsize = (uint8_t) ((e >> 11) & 1);
      break;
    }
    default:
      switch(reg) {
        case 0: o.mode = EA_ABSW; o.abs = (uint32_t) (int32_t) (int16_t) fetchWord(r); break;
        case 1: o.mode = EA_ABSL; o.abs = ((uint32_t) fetchWord(r) << 16) | fetchWord(r); break;
        case 2: o.mode = EA_PCD16; o.pcBase = r->adr; o.disp = (int16_t) fetchWord(r); break;
        case 3: {
          o.mode = EA_PCIDX;
          o.pcBase = r->adr;
          uint16_t e = fetchWord(r);
          o.disp = (int8_t) (e & 0xFF);
          o.xreg = (uint8_t) ((e >> 12) & 0x0F);
          o.xsize = (uint8_t) ((e >> 11) & 1);
          break;
        }
        case 4:
          o.mode = EA_IMM;
          if(size == SZ_L) o.imm = ((uint32_t) fetchWord(r) << 16) | fetchWord(r);
          else if(size == SZ_B) o.imm = fetchWord(r) & 0xFF;
          else o.imm = fetchWord(r);
          break;
        default: o.mode = EA_NONE; break;
      }
      break;
  }
  return o;
}

static uint32_t fetchImm(Reader* r, int size) {
  if(size == SZ_L) return ((uint32_t) fetchWord(r) << 16) | fetchWord(r);
  if(size == SZ_B) return fetchWord(r) & 0xFF;
  return fetchWord(r);
}

// Source operands take the data addressing modes: no address register, but PC relative
// and immediate, which a destination may not be.
static bool isMemoryAlterable(const Operand* o) { return o->mode >= EA_IND && o->mode <= EA_ABSL; }

static bool isSource(const Operand* o) { return o->mode == EA_DN || (o->mode >= EA_IND && o->mode <= EA_IMM); }

// ADD, SUB and CMP take an address register as a source in the word and long sizes; there
// is no byte encoding for it. ADDA, SUBA and CMPA take every mode.
static bool isAluSource(const Operand* o, int size) {
  return isSource(o) || (o->mode == EA_AN && size != SZ_B);
}

// Data addressing without the immediate: what BTST may name.
static bool isDataAddressing(const Operand* o) { return o->mode == EA_DN || (o->mode >= EA_IND && o->mode <= EA_PCIDX); }

static bool isDataAlterable(const Operand* o) {
  return o->mode == EA_DN || (o->mode >= EA_IND && o->mode <= EA_ABSL);
}


static bool isControl(const Operand* o) {
  return o->mode == EA_IND || o->mode == EA_D16 || o->mode == EA_IDX || o->mode == EA_ABSW ||
    o->mode == EA_ABSL || o->mode == EA_PCD16 || o->mode == EA_PCIDX;
}

static bool isAlterable(const Operand* o) { return o->mode >= EA_DN && o->mode <= EA_ABSL; }

// ---------------------------------------------------------------------------
// The instruction decoder

// Group 4 with the size bits at 11: the moves to and from the status register, which the
// 68010 later split to add MOVE from CCR. On the 68000 0100 0010 11 eeeeee stays illegal.
static bool decodeMoveSpecial(Reader* r, Insn* in, int hi, int field) {
  if(hi == 0x0) {
    in->id = OP_MOVE_SR;
    in->size = SZ_W;
    in->ea[0] = decodeEa(r, field, SZ_W);
    return isDataAlterable(&in->ea[0]);
  }
  if(hi == 0x4) {
    in->id = OP_MOVE_CCR;
    in->size = SZ_W;
    in->ea[0] = decodeEa(r, field, SZ_W);
    return isSource(&in->ea[0]);
  }
  if(hi == 0x6) {
    in->id = OP_MOVE_TO_SR;
    in->size = SZ_W;
    in->ea[0] = decodeEa(r, field, SZ_W);
    return isSource(&in->ea[0]);
  }
  return false;
}

static bool decode(Reader* r, Insn* in) {
  uint16_t op = fetchWord(r);
  memset(in, 0, sizeof *in);
  in->size = SZ_W;

  switch(op >> 12) {
    case 0x0: {
      int hi = (op >> 8) & 0x0F;
      // The bit operations: immediate (0000 1000 xx eeeeee) and by register
      // (0000 rrr 1 xx eeeeee). MOVEP sits in the register form's address-register
      // pattern, which a bit operation can never use.
      if(hi == 0x8) {
        int opType = (op >> 6) & 3;
        int field = op & 0x3F;
        in->type = (uint8_t) opType;
        in->ea[1].mode = EA_IMM;
        in->ea[1].imm = fetchWord(r) & 0xFF;
        in->id = OP_BIT;
        in->dir = 0;
        in->ea[0] = decodeEa(r, field, SZ_B);
        if(!(opType == 0 ? isDataAddressing(&in->ea[0]) : isDataAlterable(&in->ea[0]))) return false;
        in->size = in->ea[0].mode == EA_DN ? SZ_L : SZ_B;
        return true;
      }
      if((hi & 1) != 0) {
        int field = op & 0x3F;
        if((field & 0x38) == 0x08) {
          // MOVEP
          in->id = OP_MOVEP;
          in->reg = (uint8_t) ((op >> 9) & 7);
          in->ea[0].mode = EA_D16;
          in->ea[0].reg = (uint8_t) (op & 7);
          in->type = (uint8_t) ((op >> 6) & 3);
          in->size = (in->type & 1) ? SZ_L : SZ_W;
          in->ea[0].disp = (int16_t) fetchWord(r);
          return true;
        }
        in->id = OP_BIT;
        in->dir = 1;
        in->count = (uint8_t) ((op >> 9) & 7);
        in->type = (uint8_t) ((op >> 6) & 3);
        in->ea[0] = decodeEa(r, field, SZ_B);
        if(!(in->type == 0 ? isDataAddressing(&in->ea[0]) : isDataAlterable(&in->ea[0]))) return false;
        in->size = in->ea[0].mode == EA_DN ? SZ_L : SZ_B;
        return true;
      }
      {
        static const struct { uint8_t id, idCCR, idSR; } kTable[6] = {
          {OP_ORI, OP_ORI_CCR, OP_ORI_SR}, {OP_ANDI, OP_ANDI_CCR, OP_ANDI_SR},
          {OP_SUBI, OP_NONE, OP_NONE}, {OP_ADDI, OP_NONE, OP_NONE},
          {OP_EORI, OP_EORI_CCR, OP_EORI_SR}, {OP_CMPI, OP_NONE, OP_NONE},
        };
        int which = hi == 0x0 ? 0 : hi == 0x2 ? 1 : hi == 0x4 ? 2 : hi == 0x6 ? 3 : hi == 0xA ? 4 : hi == 0xC ? 5 : -1;
        if(which < 0) return false;
        int size = (op >> 6) & 3, field = op & 0x3F;
        if(field == 0x3C) {
          // #<data> to CCR (byte) or to SR (word).
          if(size == SZ_B && kTable[which].idCCR != OP_NONE) {
            in->id = kTable[which].idCCR;
            in->size = SZ_B;
            in->imm = fetchWord(r) & 0xFF;
            return true;
          }
          if(size == SZ_W && kTable[which].idSR != OP_NONE) {
            in->id = kTable[which].idSR;
            in->size = SZ_W;
            in->imm = fetchWord(r);
            return true;
          }
          return false;
        }
        if(size == 3) return false;
        in->id = kTable[which].id;
        in->size = (uint8_t) size;
        in->imm = fetchImm(r, size);
        in->ea[0] = decodeEa(r, field, size);
        return isDataAlterable(&in->ea[0]) && in->ea[0].mode != EA_IMM;
      }
    }

    case 0x1: case 0x2: case 0x3: {
      in->id = OP_MOVE;
      in->size = (uint8_t) ((op >> 12) == 0x1 ? SZ_B : (op >> 12) == 0x3 ? SZ_W : SZ_L);
      // The destination field puts the register above the mode, the other way round
      // from the source field.
      int dstField = (((op >> 6) & 7) << 3) | ((op >> 9) & 7);
      in->ea[0] = decodeEa(r, op & 0x3F, in->size);
      if(!isSource(&in->ea[0]) && (in->ea[0].mode != EA_AN || in->size == SZ_B)) return false;
      in->ea[1] = decodeEa(r, dstField, in->size);
      if(!isAlterable(&in->ea[1])) return false;
      if(in->ea[1].mode == EA_AN) {
        if(in->size == SZ_B) return false;
        in->id = OP_MOVEA;
      }
      return true;
    }

    case 0x4: {
      int field = op & 0x3F, mode = (field >> 3) & 7;
      int size = (op >> 6) & 3;
      int hi = (op >> 8) & 0x0F;
      // LEA and CHK keep their register in bits 11-9, so the top nibble moves with it.
      if((op & 0xF1C0) == 0x41C0) {
        in->id = OP_LEA;
        in->size = SZ_L;
        in->reg = (uint8_t) ((op >> 9) & 7);
        in->ea[0] = decodeEa(r, field, SZ_L);
        return isControl(&in->ea[0]);
      }
      if((op & 0xF1C0) == 0x4180) {
        in->id = OP_CHK;
        in->size = SZ_W;
        in->reg = (uint8_t) ((op >> 9) & 7);
        in->ea[0] = decodeEa(r, field, SZ_W);
        return isSource(&in->ea[0]);
      }
      switch(hi) {
        case 0x0: // NEGX
        case 0x2: // CLR
        case 0x4: // NEG
        case 0x6: // NOT
        case 0xA: // TST
        {
          // The size 11 patterns of this block are TAS and the moves to and from SR / CCR.
          if(size == 3) {
            if(op == 0x4AFC) {
              in->id = OP_ILLEGAL;
              return true;
            }
            if(hi == 0xA) {
              in->id = OP_TAS;
              in->size = SZ_B;
              in->ea[0] = decodeEa(r, field, SZ_B);
              return isDataAlterable(&in->ea[0]);
            }
            return decodeMoveSpecial(r, in, hi, field);
          }
          in->size = (uint8_t) size;
          in->ea[0] = decodeEa(r, field, size);
          if(!isDataAlterable(&in->ea[0])) return false;
          in->id = (uint8_t) (hi == 0x0 ? OP_NEGX : hi == 0x2 ? OP_CLR : hi == 0x4 ? OP_NEG : hi == 0x6 ? OP_NOT : OP_TST);
          return true;
        }
        case 0x8: {
          if(size == 0) {
            in->id = OP_NBCD;
            in->size = SZ_B;
            in->ea[0] = decodeEa(r, field, SZ_B);
            return isDataAlterable(&in->ea[0]);
          }
          if(size == 1) {
            in->ea[0] = decodeEa(r, field, SZ_W);
            if(mode == 0) {
              in->id = OP_SWAP;
              in->reg = (uint8_t) (field & 7);
              return true;
            }
            in->id = OP_PEA;
            in->size = SZ_L;
            return isControl(&in->ea[0]);
          }
          // EXT and MOVEM to memory share the pattern; the register mode tells them apart.
          // MOVEM puts its register list right after the opcode, before the address words.
          in->size = (op & 0x40) ? SZ_L : SZ_W;
          if(mode == 0) {
            in->id = OP_EXT;
            in->reg = (uint8_t) (field & 7);
            return true;
          }
          in->mask = fetchWord(r);
          in->ea[0] = decodeEa(r, field, in->size);
          in->id = OP_MOVEM;
          in->dir = 0;
          return isMemoryAlterable(&in->ea[0]);
        }
        case 0xC: {
          in->id = OP_MOVEM;
          in->dir = 1;
          in->size = (op & 0x40) ? SZ_L : SZ_W;
          in->mask = fetchWord(r);
          in->ea[0] = decodeEa(r, field, in->size);
          return isControl(&in->ea[0]) || in->ea[0].mode == EA_POST;
        }
        case 0xE: {
          if((op & 0xFFF0) == 0x4E40) {
            in->id = OP_TRAP;
            in->vec = (uint8_t) (op & 0x0F);
            return true;
          }
          if((op & 0xFFF8) == 0x4E50) {
            in->id = OP_LINK;
            in->reg = (uint8_t) (op & 7);
            in->imm = (uint32_t) (int32_t) (int16_t) fetchWord(r);
            return true;
          }
          if((op & 0xFFF8) == 0x4E58) {
            in->id = OP_UNLK;
            in->reg = (uint8_t) (op & 7);
            return true;
          }
          if((op & 0xFFF0) == 0x4E60) {
            in->id = OP_MOVE_USP;
            in->reg = (uint8_t) (op & 7);
            in->dir = (uint8_t) ((op >> 3) & 1);
            return true;
          }
          if((op & 0xFFC0) == 0x4E80) {
            in->id = OP_JSR;
            in->size = SZ_L;
            in->ea[0] = decodeEa(r, field, SZ_L);
            return isControl(&in->ea[0]);
          }
          if((op & 0xFFC0) == 0x4EC0) {
            in->id = OP_JMP;
            in->size = SZ_L;
            in->ea[0] = decodeEa(r, field, SZ_L);
            return isControl(&in->ea[0]);
          }
          switch(op) {
            case 0x4E58: case 0x4E59: case 0x4E5A: case 0x4E5B:
            case 0x4E5C: case 0x4E5D: case 0x4E5E: case 0x4E5F:
              in->id = OP_UNLK;
              in->reg = (uint8_t) (op & 7);
              return true;
            case 0x4E70: in->id = OP_RESET; return true;
            case 0x4E71: in->id = OP_NOP; return true;
            case 0x4E72: in->id = OP_STOP; in->imm = fetchWord(r); return true;
            case 0x4E73: in->id = OP_RTE; return true;
            case 0x4E75: in->id = OP_RTS; return true;
            case 0x4E76: in->id = OP_TRAPV; return true;
            case 0x4E77: in->id = OP_RTR; return true;
            case 0x4AFC: in->id = OP_ILLEGAL; return true;
            default: return false;
          }
        }
        default: return false;
      }
    }

    case 0x5: {
      int field = op & 0x3F;
      if((op & 0x00C0) == 0x00C0) {
        in->cond = (uint8_t) ((op >> 8) & 0x0F);
        if((field >> 3) == 1) {
          in->id = OP_DBCC;
          in->ea[0].mode = EA_DN;
          in->ea[0].reg = (uint8_t) (field & 7);
          in->ea[1].mode = EA_PCD16;
          in->ea[1].pcBase = r->adr;
          in->ea[1].disp = (int16_t) fetchWord(r);
          return true;
        }
        in->id = OP_SCC;
        in->size = SZ_B;
        in->ea[0] = decodeEa(r, field, SZ_B);
        return isDataAlterable(&in->ea[0]);
      }
      in->size = (uint8_t) ((op >> 6) & 3);
      in->id = (uint8_t) ((op & 0x0100) ? OP_SUBQ : OP_ADDQ);
      in->count = (uint8_t) ((op >> 9) & 7);
      in->ea[0] = decodeEa(r, field, in->size);
      // To an address register only the word and long sizes exist, and no flags change.
      if(in->ea[0].mode == EA_AN) return in->size != SZ_B;
      return isDataAlterable(&in->ea[0]);
    }

    case 0x6: {
      in->cond = (uint8_t) ((op >> 8) & 0x0F);
      in->id = OP_BCC;
      in->ea[0].mode = EA_PCD16;
      in->ea[0].pcBase = r->adr; // the word after the opcode is the displacement's origin
      int16_t d = (int8_t) (op & 0xFF);
      in->type = 0; // byte displacement
      if(d == 0) {
        in->type = 1; // word displacement
        in->ea[0].disp = (int16_t) fetchWord(r);
      } else {
        in->ea[0].disp = d;
      }
      return true;
    }

    case 0x7: {
      if(op & 0x0100) return false;
      in->id = OP_MOVEQ;
      in->size = SZ_L;
      in->reg = (uint8_t) ((op >> 9) & 7);
      in->imm = (uint32_t) (int32_t) (int8_t) (op & 0xFF);
      return true;
    }

    case 0x8: case 0x9: case 0xB: case 0xC: case 0xD: {
      int group = op >> 12;
      int opmode = (op >> 6) & 7;
      int reg = (op >> 9) & 7;
      int field = op & 0x3F;
      int mode = (field >> 3) & 7;
      int aluOp = group == 0x8 ? 0 : group == 0x9 ? 2 : group == 0xB ? 6 : group == 0xC ? 1 : 3;
      int size = opmode & 3;

      // The fixed encodings of each block, before the general two-operand patterns.
      if(group == 0x8) {
        if(opmode == 3) {
          in->id = OP_DIVU; in->size = SZ_W; in->reg = (uint8_t) reg;
          in->ea[0] = decodeEa(r, field, SZ_W);
          return isSource(&in->ea[0]);
        }
        if(opmode == 7) {
          in->id = OP_DIVS; in->size = SZ_W; in->reg = (uint8_t) reg;
          in->ea[0] = decodeEa(r, field, SZ_W);
          return isSource(&in->ea[0]);
        }
        if(opmode == 4 && mode <= 1) {
          in->id = OP_SBCD;
          in->size = SZ_B;
          in->reg = (uint8_t) reg;
          in->type = (uint8_t) mode;
          in->ea[0].mode = mode ? EA_PRE : EA_DN;
          in->ea[0].reg = (uint8_t) (op & 7);
          in->ea[1].mode = mode ? EA_PRE : EA_DN;
          in->ea[1].reg = (uint8_t) reg;
          return true;
        }
      }
      if(group == 0xC) {
        if(opmode == 3) {
          in->id = OP_MULU; in->size = SZ_W; in->reg = (uint8_t) reg;
          in->ea[0] = decodeEa(r, field, SZ_W);
          return isSource(&in->ea[0]);
        }
        if(opmode == 7) {
          in->id = OP_MULS; in->size = SZ_W; in->reg = (uint8_t) reg;
          in->ea[0] = decodeEa(r, field, SZ_W);
          return isSource(&in->ea[0]);
        }
        if(opmode == 4 && mode <= 1) {
          in->id = OP_ABCD;
          in->size = SZ_B;
          in->reg = (uint8_t) reg;
          in->type = (uint8_t) mode;
          in->ea[0].mode = mode ? EA_PRE : EA_DN;
          in->ea[0].reg = (uint8_t) (op & 7);
          in->ea[1].mode = mode ? EA_PRE : EA_DN;
          in->ea[1].reg = (uint8_t) reg;
          return true;
        }
        if(opmode == 5 && mode <= 1) {
          // EXG: the register-to-register form of bit 3 = 0, the address one of bit 3 = 1.
          in->id = OP_EXG;
          in->size = SZ_L;
          in->type = (uint8_t) mode;
          in->reg = (uint8_t) ((op >> 9) & 7);
          in->ea[0].mode = mode ? EA_AN : EA_DN;
          in->ea[0].reg = (uint8_t) (op & 7);
          return true;
        }
        if(opmode == 6 && mode == 1) {
          in->id = OP_EXG;
          in->size = SZ_L;
          in->type = 2; // Dn with An
          in->reg = (uint8_t) ((op >> 9) & 7);
          in->ea[0].mode = EA_AN;
          in->ea[0].reg = (uint8_t) (op & 7);
          return true;
        }
      }
      if((group == 0x9 || group == 0xB || group == 0xD) && (opmode == 3 || opmode == 7)) {
        in->id = (uint8_t) (group == 0x9 ? OP_SUBA : group == 0xB ? OP_CMPA : OP_ADDA);
        in->size = opmode == 7 ? SZ_L : SZ_W;
        in->reg = (uint8_t) reg;
        in->ea[0] = decodeEa(r, field, in->size);
        return in->ea[0].mode != EA_NONE;
      }
      if(group == 0xB && (opmode == 4 || opmode == 5 || opmode == 6)) {
        if(mode == 1) {
          // CMPM (Ay)+,(Ax)+
          in->id = OP_CMPM;
          in->size = (uint8_t) size;
          in->ea[0].mode = EA_POST;
          in->ea[0].reg = (uint8_t) (op & 7);
          in->ea[1].mode = EA_POST;
          in->ea[1].reg = (uint8_t) reg;
          return true;
        }
        in->id = OP_ARITH;
        in->opmode = 5; // EOR
        in->size = (uint8_t) size;
        in->dir = 1;
        in->reg = (uint8_t) reg;
        in->ea[0] = decodeEa(r, field, in->size);
        return isDataAlterable(&in->ea[0]);
      }
      if((group == 0x9 || group == 0xD) && (opmode == 4 || opmode == 5 || opmode == 6) && mode <= 1) {
        in->id = (uint8_t) (group == 0x9 ? OP_SUBX : OP_ADDX);
        in->size = (uint8_t) size;
        in->reg = (uint8_t) reg;
        in->type = (uint8_t) mode;
        in->ea[0].mode = mode ? EA_PRE : EA_DN;
        in->ea[0].reg = (uint8_t) (op & 7);
        in->ea[1].mode = mode ? EA_PRE : EA_DN;
        in->ea[1].reg = (uint8_t) reg;
        return true;
      }

      // The general two-operand forms.
      in->id = OP_ARITH;
      in->opmode = (uint8_t) aluOp;
      in->size = (uint8_t) size;
      if(size == 3) {
        in->id = OP_ILLEGAL;
        return false;
      }
      in->dir = (uint8_t) (opmode >> 2);
      in->reg = (uint8_t) reg;
      in->ea[1].mode = EA_DN;
      in->ea[1].reg = (uint8_t) reg;
      in->ea[0] = decodeEa(r, field, in->size);
      if(in->dir) return isMemoryAlterable(&in->ea[0]);
      // ADD, SUB and CMP also take an address register; AND and OR do not.
      bool takesAn = aluOp == 2 || aluOp == 3 || aluOp == 6;
      return takesAn ? isAluSource(&in->ea[0], in->size) : isSource(&in->ea[0]);
    }

    case 0xA: in->id = OP_LINEA; return false;
    case 0xF: in->id = OP_LINEF; return false;

    default: { // 0xE, the shifts and rotates
      int field = op & 0x3F, sizeOrMem = (op >> 6) & 3;
      in->id = OP_SHIFT;
      in->type = (uint8_t) ((op >> 3) & 3);
      in->dir = (uint8_t) ((op >> 8) & 1);
      if(sizeOrMem == 3) {
        // Memory form: one bit, a word, at a memory address. Its operation is in bits
        // 10-9 and its direction in bit 8, where the register form keeps the count.
        if((op & 0x0800) != 0) return false;
        in->type = (uint8_t) ((op >> 9) & 3);
        in->dir = (uint8_t) ((op >> 8) & 1);
        in->size = SZ_W;
        in->count = 1;
        in->reg = 0;
        in->ea[0] = decodeEa(r, field, SZ_W);
        return isMemoryAlterable(&in->ea[0]);
      }
      in->size = (uint8_t) sizeOrMem;
      in->reg = (uint8_t) ((op >> 5) & 1);
      in->count = (uint8_t) ((op >> 9) & 7);
      in->ea[0].mode = EA_DN;
      in->ea[0].reg = (uint8_t) (op & 7);
      return true;
    }
  }
}
// Motorola 68000 interpreter and disassembler (see m68k.h), part 2: execution, the
// exceptions, and the text the disassembler prints.

// ---------------------------------------------------------------------------
// Effective addresses at run time

typedef struct {
  const Operand* o;
  uint32_t adr;
  bool mem;
} Ea;

static uint32_t indexValue(const M68k* m, const Operand* o) {
  uint32_t v = (o->xreg & 8) ? m->a[o->xreg & 7] : m->d[o->xreg & 7];
  if(o->xsize == 0) v = (uint32_t) (int32_t) (int16_t) v; // .W index, sign extended
  return v;
}

static uint32_t eaAddress(const M68k* m, const Operand* o) {
  switch(o->mode) {
    case EA_IND: case EA_POST: return m->a[o->reg];
    case EA_PRE: return m->a[o->reg];
    case EA_D16: return m->a[o->reg] + (uint32_t) o->disp;
    case EA_IDX: return m->a[o->reg] + (uint32_t) o->disp + indexValue(m, o);
    case EA_ABSW: case EA_ABSL: return o->abs;
    case EA_PCD16: return o->pcBase + (uint32_t) o->disp;
    case EA_PCIDX: return o->pcBase + (uint32_t) o->disp + indexValue(m, o);
    default: return 0;
  }
}

// Works out where the operand is and applies the register change of (An)+ and -(An).
// Reading the value and writing it back both use the address this returns, so an
// instruction that alters memory touches every register only once.
static Ea eaBegin(M68k* m, const Operand* o, int size) {
  Ea e;
  e.o = o;
  e.adr = 0;
  e.mem = o->mode >= EA_IND && o->mode <= EA_PCIDX;
  if(!e.mem) return e;
  if(o->mode == EA_POST) {
    e.adr = m->a[o->reg];
    m->a[o->reg] = e.adr + ((size == SZ_B && o->reg != 7) ? 1 : size == SZ_L ? 4 : 2);
  } else if(o->mode == EA_PRE) {
    // A byte operates on one byte, except on the stack pointer, which stays on a word
    // boundary and therefore moves by two.
    m->a[o->reg] -= (size == SZ_B && o->reg != 7) ? 1 : size == SZ_L ? 4 : 2;
    e.adr = m->a[o->reg];
  } else {
    e.adr = eaAddress(m, o);
  }
  return e;
}

static uint32_t eaLoad(const M68k* m, const Ea* e, int size) {
  const Operand* o = e->o;
  switch(o->mode) {
    case EA_DN: return m->d[o->reg] & kMask[size];
    case EA_AN: return m->a[o->reg] & kMask[size];
    case EA_IMM: return o->imm & kMask[size];
    default: return readSized((M68k*) m, e->adr, size);
  }
}

static void eaStore(M68k* m, const Ea* e, int size, uint32_t v) {
  const Operand* o = e->o;
  if(o->mode == EA_DN) {
    m->d[o->reg] = (m->d[o->reg] & ~kMask[size]) | (v & kMask[size]);
  } else if(o->mode == EA_AN) {
    m->a[o->reg] = v;
  } else {
    writeSized(m, e->adr, size, v);
  }
}

static uint32_t eaRead(M68k* m, const Operand* o, int size) {
  Ea e = eaBegin(m, o, size);
  return eaLoad(m, &e, size);
}

static void eaWrite(M68k* m, const Operand* o, int size, uint32_t v) {
  Ea e = eaBegin(m, o, size);
  eaStore(m, &e, size, v);
}

// Clocks of a jump or a LEA, which read no data: the manual lists them apart from the
// reads and writes above.
static int jumpClocks(const Operand* o) {
  switch(o->mode) {
    case EA_IND: return 8;
    case EA_D16: return 10;
    case EA_IDX: return 14;
    case EA_ABSW: return 10;
    case EA_ABSL: return 12;
    case EA_PCD16: return 10;
    default: return 14;
  }
}

static int leaClocks(const Operand* o) {
  switch(o->mode) {
    case EA_IND: return 4;
    case EA_D16: return 8;
    case EA_IDX: return 12;
    case EA_ABSW: return 8;
    case EA_ABSL: return 12;
    case EA_PCD16: return 8;
    default: return 12;
  }
}

// Clocks of one access through an effective address, from the 68000's timing tables.
static int eaClocks(const Operand* o, int size) {
  bool l = size == SZ_L;
  switch(o->mode) {
    case EA_DN: case EA_AN: return 0;
    case EA_IND: case EA_POST: return l ? 8 : 4;
    case EA_PRE: return l ? 10 : 6;
    case EA_D16: return l ? 12 : 8;
    case EA_IDX: return l ? 14 : 10;
    case EA_ABSW: return l ? 12 : 8;
    case EA_ABSL: return l ? 16 : 12;
    case EA_PCD16: return l ? 12 : 8;
    case EA_PCIDX: return l ? 14 : 10;
    default: return l ? 8 : 4;
  }
}

// The extra clocks of a MOVE's destination (the manual's table 8-2 / 8-3): -(An) costs what
// (An) does, unlike a source.
static int moveDestClocks(const Operand* o, int size) {
  return o->mode == EA_PRE ? eaClocks(o, size) - 2 : eaClocks(o, size);
}

// The addressing part of MOVEM (table 8-10): the base and the registers come on top.
static int movemClocks(const Operand* o) {
  switch(o->mode) {
    case EA_D16: case EA_ABSW: case EA_PCD16: return 4;
    case EA_IDX: case EA_PCIDX: return 6;
    case EA_ABSL: return 8;
    default: return 0;
  }
}

static bool isMemory(const Operand* o) { return o->mode != EA_DN && o->mode != EA_AN; }

// DIVU and DIVS take as long as their steps do, by the dividend and the divisor: the
// counts of the 68000's division algorithm as Jorge Cwik worked them out ("68000 division
// timing", 2006). Without the effective address.
static int divuClocks(uint32_t dividend, uint16_t divisor) {
  if((dividend >> 16) >= divisor) return 10;  // overflow, found at once
  int mcycles = 38;
  uint32_t hdivisor = (uint32_t) divisor << 16;
  for(int i = 0; i < 15; i++) {
    uint32_t temp = dividend;
    dividend <<= 1;
    if((int32_t) temp < 0) {
      dividend -= hdivisor;
    } else {
      mcycles += 2;
      if(dividend >= hdivisor) { dividend -= hdivisor; mcycles--; }
    }
  }
  return mcycles * 2;
}

static int divsClocks(int32_t dividend, int16_t divisor) {
  int mcycles = 6;
  if(dividend < 0) mcycles++;
  uint32_t adividend = dividend < 0 ? (uint32_t) -(int64_t) dividend : (uint32_t) dividend;
  uint32_t adivisor = divisor < 0 ? (uint32_t) -(int32_t) divisor : (uint32_t) divisor;
  if((adividend >> 16) >= adivisor) return (mcycles + 2) * 2;  // overflow
  mcycles += 55;
  if(divisor >= 0) {
    if(dividend >= 0) mcycles--;
    else mcycles++;
  }
  uint32_t aquot = adividend / adivisor;
  for(int i = 0; i < 15; i++) {
    if((int16_t) aquot >= 0) mcycles++;
    aquot <<= 1;
  }
  return mcycles * 2;
}

// ---------------------------------------------------------------------------
// Exceptions

static void setSR(M68k* m, uint16_t v) {
  bool sup = (v & M68K_S) != 0;
  m->sr = v;
  setSupervisor(m, sup);
}

static void exception(M68k* m, int vec) {
  uint16_t sr = m->sr;
  m->sr &= (uint16_t) ~M68K_T;
  setSupervisor(m, true);
  push32(m, m->pc);
  push16(m, sr);
  m->pc = read32(m, (uint32_t) vec * 4);
}

// Bus or address error: the seven words of the format $8 frame. From the stack pointer up
// they are SR, PC (long), the address of the access, the instruction register and the status
// word, which is a word of the part's own state. RTE pops the two it knows and leaves the
// rest for the handler, as the 68000 does.
static void addressError(M68k* m, uint32_t adr, uint16_t ir) {
  uint16_t sr = m->sr;
  m->sr &= (uint16_t) ~M68K_T;
  setSupervisor(m, true);
  push16(m, 0);              // status word: read or write, code or data
  push16(m, ir);
  push32(m, adr);
  push32(m, m->pc);
  push16(m, sr);
  m->pc = read32(m, 3 * 4);
}

// ---------------------------------------------------------------------------
// Binary coded decimal

static uint8_t bcdAdd(uint8_t a, uint8_t b, bool x, bool* carry) {
  int lo = (a & 0xF) + (b & 0xF) + (x ? 1 : 0);
  int hi = (a >> 4) + (b >> 4);
  if(lo > 9) { lo -= 10; hi++; }
  *carry = hi > 9;
  if(hi > 9) hi -= 10;
  return (uint8_t) ((hi << 4) | lo);
}

static uint8_t bcdSub(uint8_t a, uint8_t b, bool x, bool* borrow) {
  int lo = (a & 0xF) - (b & 0xF) - (x ? 1 : 0);
  int hi = (a >> 4) - (b >> 4);
  if(lo < 0) { lo += 10; hi--; }
  *borrow = hi < 0;
  if(hi < 0) hi += 10;
  return (uint8_t) ((hi << 4) | lo);
}

// ---------------------------------------------------------------------------
// Shifts and rotates

// `n` bits of `v`, to the left or the right. type: 0 arithmetic, 1 logical, 2 through X,
// 3 rotate. X comes out as the last bit shifted out, and stays put for a plain rotate.
static uint32_t shiftValue(M68k* m, uint32_t v, int size, int type, bool left, int n) {
  uint32_t mask = kMask[size], sign = kSign[size];
  bool x = flag(m, M68K_X), c = false, overflow = false;
  v &= mask;
  if(n == 0) {
    setFlag(m, M68K_C, false);
    setFlag(m, M68K_V, false);
    return v;
  }
  for(int i = 0; i < n; i++) {
    bool was = (v & sign) != 0;
    if(left) {
      bool out = was;
      v = (v << 1) & mask;
      c = out;
      if(type == 2) { if(x) v |= 1; x = out; }
      else if(type == 3) { if(out) v |= 1; }
      else if(type == 0 && ((v & sign) != 0) != was) overflow = true;
    } else {
      bool out = (v & 1) != 0;
      v >>= 1;
      c = out;
      if(type == 0) { if(was) v |= sign; }
      else if(type == 2) { if(x) v |= sign; x = out; }
      else if(type == 3) { if(out) v |= sign; }
    }
  }
  if(type != 3) setFlag(m, M68K_X, c);
  setFlag(m, M68K_C, c);
  setFlag(m, M68K_V, overflow);
  setNZ(m, v, size);
  return v;
}

// ---------------------------------------------------------------------------
// Execution

static uint32_t getRegister(const M68k* m, int i) { return i < 8 ? m->d[i] : m->a[i - 8]; }

static void setRegister(M68k* m, int i, uint32_t v) {
  if(i < 8) m->d[i] = v;
  else m->a[i - 8] = v;
}

// Moves the registers a MOVEM lists, in the order the part does it.
static void moveMultiple(M68k* m, Insn* in, int size) {
  int step = size == SZ_L ? 4 : 2;
  const Operand* o = &in->ea[0];
  if(in->dir) {
    uint32_t adr = o->mode == EA_PRE ? m->a[o->reg] : eaAddress(m, o);
    for(int i = 0; i < 16; i++) {
      if(!(in->mask & (1 << i))) continue;
      uint32_t v = readSized(m, adr, size);
      if(size == SZ_W) v = (uint32_t) (int32_t) (int16_t) v;
      setRegister(m, i, v);
      adr += step;
    }
    if(o->mode == EA_POST) m->a[o->reg] = adr;
  } else if(o->mode == EA_PRE) {
    // The list runs from A7 down to D0, so bit 0 of the mask is A7.
    uint32_t adr = m->a[o->reg];
    for(int i = 0; i < 16; i++) {
      if(!(in->mask & (1 << i))) continue;
      adr -= step;
      writeSized(m, adr, size, getRegister(m, 15 - i));
    }
    m->a[o->reg] = adr;
  } else {
    uint32_t adr = eaAddress(m, o);
    for(int i = 0; i < 16; i++) {
      if(!(in->mask & (1 << i))) continue;
      writeSized(m, adr, size, getRegister(m, i));
      adr += step;
    }
  }
}

// How much of the last instruction's end a refresh of the console's memory can be seen in
// (m68k_refresh_window): all of it, but for the inner work of MOVEM's registers, a shift by a
// register, a division and most of a multiplication. Kept outside the struct (only read right
// after the step).
static int lastWindow = -1;

int m68k_refresh_window(int clocks) {
  int w = lastWindow;
  lastWindow = -1;
  if(w < 0 || w > clocks) return clocks;
  return w;
}

static int execute(M68k* m, Insn* in) {
  int size = in->size;
  int clocks = 4;

  switch(in->id) {
    case OP_ORI: case OP_ANDI: case OP_SUBI: case OP_ADDI: case OP_EORI: case OP_CMPI: {
      Ea d = eaBegin(m, &in->ea[0], size);
      uint32_t v = eaLoad(m, &d, size);
      uint32_t r = 0;
      // Table 8-5: to a register 8 (long 16, CMPI 14); to memory 12 + <ea> (long 20; CMPI 8
      // and 12: it doesn't write).
      if(!isMemory(&in->ea[0])) clocks = size == SZ_L ? (in->id == OP_CMPI ? 14 : 16) : 8;
      else if(in->id == OP_CMPI) clocks = (size == SZ_L ? 12 : 8) + eaClocks(&in->ea[0], size);
      else clocks = (size == SZ_L ? 20 : 12) + eaClocks(&in->ea[0], size);
      switch(in->id) {
        case OP_ORI: r = v | in->imm; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
        case OP_ANDI: r = v & in->imm; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
        case OP_EORI: r = v ^ in->imm; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
        case OP_ADDI: r = addFlags(m, v, in->imm, size, false); break;
        case OP_SUBI: r = subFlags(m, v, in->imm, size, false); break;
        default: cmpFlags(m, v, in->imm, size); return clocks;
      }
      eaStore(m, &d, size, r);
      return clocks;
    }

    case OP_ORI_CCR: m->sr |= (uint16_t) (in->imm & 0xFF); return 20;
    case OP_ANDI_CCR: m->sr &= (uint16_t) (0xFF00 | (in->imm & 0xFF)); return 20;
    case OP_EORI_CCR: m->sr ^= (uint16_t) (in->imm & 0xFF); return 20;
    case OP_ORI_SR:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      setSR(m, (uint16_t) (m->sr | in->imm));
      return 20;
    case OP_ANDI_SR:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      setSR(m, (uint16_t) (m->sr & in->imm));
      return 20;
    case OP_EORI_SR:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      setSR(m, (uint16_t) (m->sr ^ in->imm));
      return 20;

    case OP_BIT: {
      int bitSize = in->size;
      uint32_t n = in->dir ? m->d[in->count] : in->ea[1].imm;
      n %= bitSize == SZ_L ? 32 : 8;
      Ea e = eaBegin(m, &in->ea[0], bitSize);
      uint32_t v = eaLoad(m, &e, bitSize);
      bool was = ((v >> n) & 1) != 0;
      setFlag(m, M68K_Z, !was);
      // Table 8-8. In a register: BTST 6, BCHG / BSET 6 (8 for bits 16-31), BCLR 8 (10); in
      // memory: BTST 4, the others 8, plus <ea>. A static bit number adds 4.
      if(bitSize == SZ_L) clocks = in->type == 0 ? 6 : (in->type == 2 ? 8 : 6) + (n >= 16 ? 2 : 0);
      else clocks = (in->type == 0 ? 4 : 8) + eaClocks(&in->ea[0], bitSize);
      if(!in->dir) clocks += 4;
      switch(in->type) {
        case 1: v ^= 1u << n; eaStore(m, &e, bitSize, v); break;
        case 2: v &= ~(1u << n); eaStore(m, &e, bitSize, v); break;
        case 3: v |= 1u << n; eaStore(m, &e, bitSize, v); break;
        default: break;
      }
      return clocks;
    }

    case OP_MOVE: {
      uint32_t v = eaRead(m, &in->ea[0], size);
      eaWrite(m, &in->ea[1], size, v);
      setNZ(m, v, size);
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      return 4 + eaClocks(&in->ea[0], size) + moveDestClocks(&in->ea[1], size);
    }

    case OP_MOVEA: {
      uint32_t v = eaRead(m, &in->ea[0], size);
      if(size == SZ_W) v = (uint32_t) (int32_t) (int16_t) v;
      m->a[in->ea[1].reg] = v;
      return 4 + eaClocks(&in->ea[0], size);
    }

    case OP_MOVEQ:
      m->d[in->reg] = in->imm;
      setNZ(m, in->imm, SZ_L);
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      return 4;

    case OP_MOVEM:
      {
        // Table 8-10: 8 to memory, 12 from it, plus the addressing, plus 4 a word or 8 a long
        // for each register.
        int regs = 0;
        for(int i = 0; i < 16; i++) regs += (in->mask >> i) & 1;
        moveMultiple(m, in, size);
        lastWindow = 9;
        return (in->dir ? 12 : 8) + movemClocks(&in->ea[0]) + regs * (size == SZ_L ? 8 : 4);
      }

    case OP_MOVEP: {
      uint32_t adr = m->a[in->ea[0].reg] + (uint32_t) in->ea[0].disp;
      int bytes = in->type & 1 ? 4 : 2;
      if(in->type < 2) {
        uint32_t v = 0;
        for(int i = 0; i < bytes; i++) v = (v << 8) | read8(m, adr + (uint32_t) i * 2);
        if(bytes == 2) m->d[in->reg] = (m->d[in->reg] & 0xFFFF0000u) | v;
        else m->d[in->reg] = v;
      } else {
        for(int i = 0; i < bytes; i++) write8(m, adr + (uint32_t) i * 2, (uint8_t) (m->d[in->reg] >> (8 * (bytes - 1 - i))));
      }
      setNZ(m, m->d[in->reg], in->size);
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      return bytes == 4 ? 24 : 16;
    }

    case OP_MOVE_SR:
      eaWrite(m, &in->ea[0], SZ_W, m->sr);
      return isMemory(&in->ea[0]) ? 8 + eaClocks(&in->ea[0], SZ_W) : 6;
    case OP_MOVE_TO_SR:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      setSR(m, (uint16_t) eaRead(m, &in->ea[0], SZ_W));
      return 12 + eaClocks(&in->ea[0], SZ_W);
    case OP_MOVE_CCR:  // MOVE <ea>,CCR: the low byte of the word, the flags' five bits
      m->sr = (uint16_t) ((m->sr & 0xFF00) | (eaRead(m, &in->ea[0], SZ_W) & 0x1F));
      return 12 + eaClocks(&in->ea[0], SZ_W);
    case OP_MOVE_USP:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      if(in->dir) m->a[in->reg] = m->usp;   // move usp, An
      else m->usp = m->a[in->reg];          // move An, usp
      return 4;

    case OP_NEGX: case OP_NEG: case OP_CLR: case OP_NOT: case OP_TST: {
      Ea e = eaBegin(m, &in->ea[0], size);
      uint32_t v = eaLoad(m, &e, size);
      uint32_t r;
      // Table 8-6: TST 4 + <ea>; the others 4 in a register (long 6), 8 + <ea> in memory (long 12).
      if(in->id == OP_TST) clocks = 4 + eaClocks(&in->ea[0], size);
      else if(!isMemory(&in->ea[0])) clocks = size == SZ_L ? 6 : 4;
      else clocks = (size == SZ_L ? 12 : 8) + eaClocks(&in->ea[0], size);
      switch(in->id) {
        case OP_CLR:
          r = 0;
          setFlag(m, M68K_N, false); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false);
          setFlag(m, M68K_Z, true);
          break;
        case OP_TST:
          setNZ(m, v, size);
          setFlag(m, M68K_V, false); setFlag(m, M68K_C, false);
          return clocks;
        case OP_NOT:
          r = ~v & kMask[size];
          setNZ(m, r, size);
          setFlag(m, M68K_V, false); setFlag(m, M68K_C, false);
          break;
        case OP_NEGX: r = subFlags(m, 0, v, size, true); break;
        default: r = subFlags(m, 0, v, size, false); break;
      }
      eaStore(m, &e, size, r);
      return clocks;
    }

    case OP_ABCD: case OP_SBCD: {
      Ea a = eaBegin(m, &in->ea[0], SZ_B);
      Ea d = eaBegin(m, &in->ea[1], SZ_B);
      uint8_t src = (uint8_t) eaLoad(m, &a, SZ_B), dst = (uint8_t) eaLoad(m, &d, SZ_B);
      bool carry;
      uint8_t r = in->id == OP_ABCD ? bcdAdd(dst, src, flag(m, M68K_X), &carry)
                                    : bcdSub(dst, src, flag(m, M68K_X), &carry);
      eaStore(m, &d, SZ_B, r);
      setFlag(m, M68K_C, carry);
      setFlag(m, M68K_X, carry);
      if(r != 0) setFlag(m, M68K_Z, false);
      return in->type ? 18 : 6;
    }

    case OP_NBCD: {
      Ea e = eaBegin(m, &in->ea[0], SZ_B);
      uint8_t v = (uint8_t) eaLoad(m, &e, SZ_B);
      bool borrow;
      uint8_t r = bcdSub(0, v, flag(m, M68K_X), &borrow);
      eaStore(m, &e, SZ_B, r);
      setFlag(m, M68K_C, borrow);
      setFlag(m, M68K_X, borrow);
      if(r != 0) setFlag(m, M68K_Z, false);
      return isMemory(&in->ea[0]) ? 8 + eaClocks(&in->ea[0], SZ_B) : 6;
    }

    case OP_ADDX: case OP_SUBX: {
      Ea a = eaBegin(m, &in->ea[0], size);
      Ea d = eaBegin(m, &in->ea[1], size);
      uint32_t src = eaLoad(m, &a, size), dst = eaLoad(m, &d, size);
      uint32_t r = in->id == OP_ADDX ? addFlags(m, dst, src, size, true) : subFlags(m, dst, src, size, true);
      eaStore(m, &d, size, r);
      if(in->type) return size == SZ_L ? 30 : 18;
      return size == SZ_L ? 8 : 4;
    }

    case OP_CMPM: {
      uint32_t src = eaRead(m, &in->ea[0], size);
      uint32_t dst = eaRead(m, &in->ea[1], size);
      cmpFlags(m, dst, src, size);
      return 4 + 2 * eaClocks(&in->ea[0], size);
    }

    case OP_TAS: {
      // All bits set, then the flags of the byte it started with.
      Ea e = eaBegin(m, &in->ea[0], SZ_B);
      uint32_t v = eaLoad(m, &e, SZ_B);
      eaStore(m, &e, SZ_B, 0xFF);
      setNZ(m, v, SZ_B);
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      return isMemory(&in->ea[0]) ? 10 + eaClocks(&in->ea[0], SZ_B) : 4;
    }

    case OP_PEA:
      push32(m, eaAddress(m, &in->ea[0]));
      return 8 + leaClocks(&in->ea[0]);

    case OP_SWAP:
      m->d[in->reg] = (m->d[in->reg] >> 16) | (m->d[in->reg] << 16);
      setNZ(m, m->d[in->reg], SZ_L);
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      return 4;

    case OP_EXT:
      if(size == SZ_W) {
        m->d[in->reg] = (m->d[in->reg] & 0xFFFF0000u) | (uint16_t) (int16_t) (int8_t) (m->d[in->reg] & 0xFF);
        setNZ(m, m->d[in->reg], SZ_W);
      } else {
        m->d[in->reg] = (uint32_t) (int32_t) (int16_t) (m->d[in->reg] & 0xFFFF);
        setNZ(m, m->d[in->reg], SZ_L);
      }
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      return 4;

    case OP_EXG: {
      uint32_t a;
      int other = in->type == 1 ? in->ea[0].reg + 8 : in->ea[0].reg;
      int reg = in->type == 0 ? in->reg : in->reg + 8;
      a = getRegister(m, reg);
      setRegister(m, reg, getRegister(m, other));
      setRegister(m, other, a);
      return 6;
    }

    case OP_LINK:
      push32(m, m->a[in->reg]);
      m->a[in->reg] = m->a[7];
      m->a[7] += (uint32_t) (int32_t) in->imm;
      return 16;

    case OP_UNLK:
      m->a[7] = m->a[in->reg];
      m->a[in->reg] = pop32(m);
      return 12;

    case OP_TRAP: exception(m, 32 + in->vec); return 34;
    case OP_TRAPV:
      if(flag(m, M68K_V)) { exception(m, 7); return 34; }
      return 4;
    case OP_RTE: {
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      uint16_t sr = pop16(m);
      uint32_t pc = pop32(m);
      m->pc = pc;
      setSR(m, sr);
      return 20;
    }
    case OP_RTS: m->pc = pop32(m); return 16;
    case OP_RTR: {
      uint16_t ccr = pop16(m);
      m->sr = (uint16_t) ((m->sr & 0xFF00) | (ccr & 0xFF));
      m->pc = pop32(m);
      return 20;
    }
    case OP_RESET:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      return 132;
    case OP_NOP: return 4;
    case OP_STOP:
      if(!flag(m, M68K_S)) { exception(m, 8); return 34; }
      setSR(m, (uint16_t) in->imm);
      m->stopped = true;
      return 4;

    case OP_JSR: {
      uint32_t target = eaAddress(m, &in->ea[0]);
      push32(m, m->pc);
      m->pc = target;
      return 8 + jumpClocks(&in->ea[0]);
    }
    case OP_JMP:
      m->pc = eaAddress(m, &in->ea[0]);
      return jumpClocks(&in->ea[0]);
    case OP_LEA:
      m->a[in->reg] = eaAddress(m, &in->ea[0]);
      return leaClocks(&in->ea[0]);
    case OP_CHK: {
      int16_t bound = (int16_t) eaRead(m, &in->ea[0], SZ_W);
      int16_t v = (int16_t) m->d[in->reg];
      clocks = 10 + eaClocks(&in->ea[0], SZ_W);
      if(v < 0 || v > bound) { exception(m, 6); return 40 + eaClocks(&in->ea[0], SZ_W); }
      return clocks;
    }

    case OP_ARITH: {
      // One switch for the eight forms: OR / AND / SUB / ADD / EOR / CMP, either
      // <ea> into a data register or a data register into <ea>.
      uint32_t src, dst, r;
      if(in->dir) {
        src = m->d[in->reg];
        Ea d = eaBegin(m, &in->ea[0], size);
        dst = eaLoad(m, &d, size);
        // Table 8-4: Dn into memory 8 + <ea> (long 12); EOR into a register 4 (long 8).
        if(isMemory(&in->ea[0])) clocks = (size == SZ_L ? 12 : 8) + eaClocks(&in->ea[0], size);
        else clocks = size == SZ_L ? 8 : 4;
        switch(in->opmode) {
          case 0: r = dst | src; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
          case 1: r = dst & src; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
          case 5: r = dst ^ src; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
          case 2: r = subFlags(m, dst, src, size, false); break;
          default: r = addFlags(m, dst, src, size, false); break;
        }
        eaStore(m, &d, size, r);
      } else {
        dst = m->d[in->reg];
        src = eaRead(m, &in->ea[0], size);
        // Table 8-4: into a register 4 + <ea>; long 6 + <ea>, 8 in all from a register or
        // immediate (CMP stays at 6 + <ea>).
        int mode = in->ea[0].mode;
        if(size != SZ_L) clocks = 4;
        else if(in->opmode != 6 && (mode == EA_DN || mode == EA_AN || mode == EA_IMM)) clocks = 8;
        else clocks = 6;
        clocks += eaClocks(&in->ea[0], size);
        switch(in->opmode) {
          case 0: r = dst | src; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
          case 1: r = dst & src; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
          case 5: r = dst ^ src; setNZ(m, r, size); setFlag(m, M68K_V, false); setFlag(m, M68K_C, false); break;
          case 2: r = subFlags(m, dst, src, size, false); break;
          case 6: cmpFlags(m, dst, src, size); return clocks;
          default: r = addFlags(m, dst, src, size, false); break;
        }
        m->d[in->reg] = (m->d[in->reg] & ~kMask[size]) | (r & kMask[size]);
      }
      return clocks;
    }

    case OP_ADDA: case OP_SUBA: case OP_CMPA: {
      uint32_t v = eaRead(m, &in->ea[0], size);
      if(size == SZ_W) v = (uint32_t) (int32_t) (int16_t) v;
      // The timing table: CMPA 6 + <ea> either size; ADDA / SUBA word 8 + <ea>, long 6 + <ea>
      // and 8 in all when the source is a register or immediate.
      int mode = in->ea[0].mode;
      if(in->id == OP_CMPA) clocks = 6;
      else if(size == SZ_W) clocks = 8;
      else clocks = mode == EA_DN || mode == EA_AN || mode == EA_IMM ? 8 : 6;
      clocks += eaClocks(&in->ea[0], size);
      // ADDA and SUBA change no flags.
      if(in->id == OP_CMPA) cmpFlags(m, m->a[in->reg], v, SZ_L);
      else if(in->id == OP_SUBA) m->a[in->reg] -= v;
      else m->a[in->reg] += v;
      return clocks;
    }

    case OP_ADDQ: case OP_SUBQ: {
      uint32_t n = in->count == 0 ? 8 : in->count;
      if(in->ea[0].mode == EA_AN) {
        m->a[in->ea[0].reg] += in->id == OP_ADDQ ? n : (uint32_t) - (int32_t) n;
        return 8;
      }
      Ea e = eaBegin(m, &in->ea[0], size);
      uint32_t v = eaLoad(m, &e, size);
      uint32_t r = in->id == OP_ADDQ ? addFlags(m, v, n, size, false) : subFlags(m, v, n, size, false);
      eaStore(m, &e, size, r);
      // Table 8-5: a register 4 (long 8), memory 8 + <ea> (long 12).
      if(!isMemory(&in->ea[0])) return size == SZ_L ? 8 : 4;
      return (size == SZ_L ? 12 : 8) + eaClocks(&in->ea[0], size);
    }

    case OP_DIVU: case OP_DIVS: {
      uint32_t v = eaRead(m, &in->ea[0], SZ_W);
      clocks = eaClocks(&in->ea[0], SZ_W);
      if(in->id == OP_DIVU) {
        uint16_t divisor = (uint16_t) v;
        if(divisor == 0) { exception(m, 5); return 38 + clocks; }
        clocks += divuClocks(m->d[in->reg], divisor);
        lastWindow = 2;
        uint32_t q = m->d[in->reg] / divisor, r = m->d[in->reg] % divisor;
        if(q > 0xFFFF) { setFlag(m, M68K_V, true); }
        else {
          m->d[in->reg] = (r << 16) | q;
          setNZ(m, q, SZ_W);
          setFlag(m, M68K_V, false);
          setFlag(m, M68K_C, false);
        }
      } else {
        int16_t divisor = (int16_t) v;
        if(divisor == 0) { exception(m, 5); return 38 + clocks; }
        int32_t dividend = (int32_t) m->d[in->reg];
        clocks += divsClocks(dividend, divisor);
        lastWindow = 2;
        if(dividend == INT32_MIN && divisor == -1) {
          setFlag(m, M68K_V, true);
        } else {
          int32_t q = dividend / divisor, r = dividend % divisor;
          if(q > 32767 || q < -32768) { setFlag(m, M68K_V, true); }
          else {
            m->d[in->reg] = ((uint32_t) (uint16_t) r << 16) | (uint16_t) q;
            setNZ(m, (uint32_t) q, SZ_W);
            setFlag(m, M68K_V, false);
            setFlag(m, M68K_C, false);
          }
        }
      }
      return clocks;
    }

    case OP_MULU: case OP_MULS: {
      uint32_t v = eaRead(m, &in->ea[0], SZ_W);
      // 38 + 2 a bit: MULU counts the source's ones, MULS its changes between neighbouring
      // bits (a 0 appended below).
      uint32_t bits = in->id == OP_MULU ? (v & 0xFFFF) : (((v << 1) ^ v) & 0xFFFF);
      int ones = 0;
      for(; bits; bits &= bits - 1) ones++;
      if(in->id == OP_MULU) m->d[in->reg] = (uint32_t) (uint16_t) m->d[in->reg] * (uint32_t) (uint16_t) v;
      else m->d[in->reg] = (uint32_t) ((int32_t) (int16_t) m->d[in->reg] * (int32_t) (int16_t) v);
      setNZ(m, m->d[in->reg], SZ_L);
      setFlag(m, M68K_V, false);
      setFlag(m, M68K_C, false);
      lastWindow = 26 + 2 * ones + eaClocks(&in->ea[0], SZ_W);
      return 38 + 2 * ones + eaClocks(&in->ea[0], SZ_W);
    }

    case OP_SHIFT: {
      bool left = in->dir != 0;
      if(in->ea[0].mode == EA_DN) {
        int n = in->reg ? (int) (m->d[in->count] & 63) : (in->count == 0 ? 8 : in->count);
        uint32_t v = m->d[in->ea[0].reg];
        uint32_t r = shiftValue(m, v, size, in->type, left, n);
        m->d[in->ea[0].reg] = (m->d[in->ea[0].reg] & ~kMask[size]) | (r & kMask[size]);
        if(in->reg) lastWindow = 12;  // by a register: from 13 clocks on, 9 (see md.c)
        return (size == SZ_L ? 8 : 6) + 2 * n;
      }
      Ea e = eaBegin(m, &in->ea[0], SZ_W);
      uint32_t v = eaLoad(m, &e, SZ_W);
      eaStore(m, &e, SZ_W, shiftValue(m, v, SZ_W, in->type, left, 1));
      return 8 + eaClocks(&in->ea[0], SZ_W);
    }

    case OP_BCC: {
      uint32_t target = in->ea[0].pcBase + (uint32_t) in->ea[0].disp;
      if(in->cond == 1) { // BSR
        push32(m, m->pc);
        m->pc = target;
        return 18;
      }
      if(condition(m, in->cond)) {
        m->pc = target;
        return 10;
      }
      return in->type ? 12 : 8;
    }

    case OP_DBCC: {
      if(condition(m, in->cond)) return 12;
      uint32_t c = (m->d[in->ea[0].reg] - 1) & 0xFFFF;
      m->d[in->ea[0].reg] = (m->d[in->ea[0].reg] & 0xFFFF0000u) | c;
      if(c != 0xFFFF) {
        m->pc = in->ea[1].pcBase + (uint32_t) in->ea[1].disp;
        return 10;
      }
      return 14;
    }

    case OP_SCC: {
      bool set = condition(m, in->cond);
      eaWrite(m, &in->ea[0], SZ_B, set ? 0xFF : 0x00);
      if(isMemory(&in->ea[0])) return 8 + eaClocks(&in->ea[0], SZ_B);
      return set ? 6 : 4;
    }

    case OP_ILLEGAL: exception(m, 4); return 34;
    case OP_LINEA: exception(m, 10); return 34;
    case OP_LINEF: exception(m, 11); return 34;
    default: return 4;
  }
}

// ---------------------------------------------------------------------------
// Interrupts, step, run

static bool takeInterrupt(M68k* m) {
  int level = m->irqLine;
  if(level < 1 || level > 7) return false;
  if(level != 7 && level <= intMask(m)) return false;
  int vec = m->iack != NULL ? m->iack(m->ctx, level) : 0;
  if(vec == 0) vec = 24 + level; // autovector
  uint16_t sr = m->sr;
  m->sr &= (uint16_t) ~M68K_T;
  m->sr = (uint16_t) ((m->sr & ~M68K_I) | (level << 8));
  setSupervisor(m, true);
  push32(m, m->pc);
  push16(m, sr);
  m->pc = read32(m, (uint32_t) vec * 4);
  m->stopped = false;
  return true;
}

void m68k_reset(M68k* m) {
  for(int i = 0; i < 8; i++) { m->d[i] = 0; m->a[i] = 0; }
  m->sr = M68K_S | M68K_I | M68K_T;
  m->sr = M68K_S | M68K_I;
  m->stopped = false;
  if(m->read16 == NULL) return;
  m->ssp = read32(m, 0);
  m->a[7] = m->ssp;
  m->usp = 0;
  m->pc = read32(m, 4);
}

int m68k_step(M68k* m) {
  lastWindow = -1;   // each step says its own (a step run without m68k_refresh_window leaves none)
  if(m->stopped) {
    if(!takeInterrupt(m)) return 4;
    return 44;
  }
  if(takeInterrupt(m)) return 44;

  uint32_t start = m->pc;
  Reader r;
  memset(&r, 0, sizeof r);
  r.m = m;
  r.adr = start;
  Insn in;
  bool ok = decode(&r, &in);
  if(r.fault) {
    m->pc = start + 2;
    addressError(m, start, 0);
    return 50;
  }
  m->pc = r.adr;
  if(!ok) {
    // Not a 68000 instruction: the frame holds the address of the next instruction.
    m->pc = start + 2;
    exception(m, in.id == OP_LINEA ? 10 : in.id == OP_LINEF ? 11 : 4);
    return 34;
  }
  return execute(m, &in);
}

int m68k_run(M68k* m, int clocks) {
  int used = 0;
  while(used < clocks) {
    if(m->stopped && m->irqLine == 0) {
      used = clocks;
      break;
    }
    used += m68k_step(m);
  }
  return used;
}

// ---------------------------------------------------------------------------
// Disassembler

static const char* const kCondName[16] = {
  "t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"
};

static void formatDisp(char* buf, size_t n, int32_t disp, const char* reg, uint8_t xreg, uint8_t xsize, bool indexed) {
  char d[24] = "";
  snprintf(d, sizeof d, disp < 0 ? "-$%x" : "$%x", (unsigned) (disp < 0 ? -disp : disp));
  if(indexed) {
    if(disp != 0) snprintf(buf, n, "%s(%s, %c%u.%c)", d, reg, (xreg & 8) ? 'a' : 'd', xreg & 7, xsize ? 'l' : 'w');
    else snprintf(buf, n, "(%s, %c%u.%c)", reg, (xreg & 8) ? 'a' : 'd', xreg & 7, xsize ? 'l' : 'w');
  } else {
    snprintf(buf, n, "%s(%s)", d, reg);
  }
}

static void formatOperand(const Insn* in, const Operand* o, char* buf, size_t n, int size) {
  char reg[8];
  switch(o->mode) {
    case EA_DN: snprintf(buf, n, "d%u", o->reg); break;
    case EA_AN: snprintf(buf, n, "a%u", o->reg); break;
    case EA_IND: snprintf(buf, n, "(a%u)", o->reg); break;
    case EA_POST: snprintf(buf, n, "(a%u)+", o->reg); break;
    case EA_PRE: snprintf(buf, n, "-(a%u)", o->reg); break;
    case EA_D16: snprintf(reg, sizeof reg, "a%u", o->reg); formatDisp(buf, n, o->disp, reg, 0, 0, false); break;
    case EA_IDX: snprintf(reg, sizeof reg, "a%u", o->reg); formatDisp(buf, n, o->disp, reg, o->xreg, o->xsize, true); break;
    case EA_ABSW: snprintf(buf, n, "$%x.w", (unsigned) (o->abs & 0xFFFF)); break;
    case EA_ABSL: snprintf(buf, n, "$%x.l", (unsigned) o->abs); break;
    case EA_PCD16:
      // The words print where the operand is, not the displacement.
      snprintf(buf, n, "$%x(pc)", (unsigned) (o->pcBase + (uint32_t) o->disp));
      break;
    case EA_PCIDX:
      snprintf(buf, n, "$%x(pc, %c%u.%c)", (unsigned) (o->pcBase + (uint32_t) o->disp),
        (o->xreg & 8) ? 'a' : 'd', o->xreg & 7, o->xsize ? 'l' : 'w');
      break;
    default:
      snprintf(buf, n, "#$%x", (unsigned) (o->imm & kMask[size]));
      break;
  }
  (void) in;
}

static void formatRegList(uint16_t mask, char* buf, size_t n) {
  size_t used = 0;
  buf[0] = 0;
  int i = 0;
  while(i < 16) {
    if(!(mask & (1 << i))) { i++; continue; }
    int j = i;
    while(j + 1 < 16 && (mask & (1 << (j + 1)))) j++;
    const char* names[2] = {"d", "a"};
    if(i == j) used += (size_t) snprintf(buf + used, n - used, "%s%u", names[i / 8], i % 8);
    else used += (size_t) snprintf(buf + used, n - used, "%s%u-%s%u", names[i / 8], i % 8, names[j / 8], j % 8);
    if(used >= n) return;
    i = j + 1;
    if(mask >> i) used += (size_t) snprintf(buf + used, n - used, "/");
  }
  if(mask == 0) snprintf(buf, n, "#$0");
}

static void formatInsn(const Insn* in, uint32_t addr, char* out, size_t n) {
  static const char* const kSizeName[3] = {"b", "w", "l"};
  static const char* const kAlu[7] = {"or", "and", "sub", "add", "?", "eor", "cmp"};
  char a[64], b[64], m[24];
  const char* sz = kSizeName[in->size];

  a[0] = b[0] = 0;
  switch(in->id) {
    case OP_ORI: case OP_ANDI: case OP_SUBI: case OP_ADDI: case OP_EORI: case OP_CMPI: {
      static const char* const names[6] = {"ori", "andi", "subi", "addi", "eori", "cmpi"};
      int k = in->id == OP_ORI ? 0 : in->id == OP_ANDI ? 1 : in->id == OP_SUBI ? 2 : in->id == OP_ADDI ? 3 :
        in->id == OP_EORI ? 4 : 5;
      snprintf(m, sizeof m, "%s.%s", names[k], sz);
      snprintf(a, sizeof a, "#$%x", (unsigned) (in->imm & kMask[in->size]));
      formatOperand(in, &in->ea[0], b, sizeof b, in->size);
      break;
    }
    case OP_ORI_CCR: snprintf(m, sizeof m, "ori.b"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); snprintf(b, sizeof b, "ccr"); break;
    case OP_ANDI_CCR: snprintf(m, sizeof m, "andi.b"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); snprintf(b, sizeof b, "ccr"); break;
    case OP_EORI_CCR: snprintf(m, sizeof m, "eori.b"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); snprintf(b, sizeof b, "ccr"); break;
    case OP_ORI_SR: snprintf(m, sizeof m, "ori.w"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); snprintf(b, sizeof b, "sr"); break;
    case OP_ANDI_SR: snprintf(m, sizeof m, "andi.w"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); snprintf(b, sizeof b, "sr"); break;
    case OP_EORI_SR: snprintf(m, sizeof m, "eori.w"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); snprintf(b, sizeof b, "sr"); break;
    case OP_BIT: {
      static const char* const names[4] = {"btst", "bchg", "bclr", "bset"};
      snprintf(m, sizeof m, "%s.%s", names[in->type], sz);
      if(in->dir) snprintf(a, sizeof a, "d%u", in->count);
      else snprintf(a, sizeof a, "#$%x", (unsigned) in->ea[1].imm);
      formatOperand(in, &in->ea[0], b, sizeof b, in->size);
      break;
    }
    case OP_MOVE: case OP_MOVEA:
      snprintf(m, sizeof m, "%s.%s", in->id == OP_MOVE ? "move" : "movea", sz);
      formatOperand(in, &in->ea[0], a, sizeof a, in->size);
      formatOperand(in, &in->ea[1], b, sizeof b, in->size);
      break;
    case OP_MOVEQ:
      snprintf(m, sizeof m, "moveq");
      snprintf(a, sizeof a, "#$%x", (unsigned) (in->imm & 0xFF));
      snprintf(b, sizeof b, "d%u", in->reg);
      break;
    case OP_MOVEM: {
      snprintf(m, sizeof m, "movem.%s", sz);
      {
        // The mask of the predecrement form runs the other way; show the registers.
        uint16_t list = in->mask;
        if(!in->dir && in->ea[0].mode == EA_PRE) {
          uint16_t rev = 0;
          for(int i = 0; i < 16; i++) if(list & (1 << i)) rev |= (uint16_t) (1 << (15 - i));
          list = rev;
        }
        formatRegList(list, a, sizeof a);
      }
      formatOperand(in, &in->ea[0], b, sizeof b, in->size);
      if(in->dir) { char t[64]; memcpy(t, a, sizeof t); snprintf(a, sizeof a, "%s", b); snprintf(b, sizeof b, "%s", t); }
      break;
    }
    case OP_MOVEP:
      snprintf(m, sizeof m, "movep.%s", sz);
      if(in->type < 2) {
        char r[8]; snprintf(r, sizeof r, "a%u", in->ea[0].reg);
        formatDisp(a, sizeof a, in->ea[0].disp, r, 0, 0, false);
        snprintf(b, sizeof b, "d%u", in->reg);
      } else {
        char r[8]; snprintf(r, sizeof r, "a%u", in->ea[0].reg);
        snprintf(a, sizeof a, "d%u", in->reg);
        formatDisp(b, sizeof b, in->ea[0].disp, r, 0, 0, false);
      }
      break;
    case OP_MOVE_SR: snprintf(m, sizeof m, "move.w"); snprintf(a, sizeof a, "sr"); formatOperand(in, &in->ea[0], b, sizeof b, SZ_W); break;
    case OP_MOVE_TO_SR: snprintf(m, sizeof m, "move.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "sr"); break;
    case OP_MOVE_CCR: snprintf(m, sizeof m, "move.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "ccr"); break;
    case OP_MOVE_USP:
      snprintf(m, sizeof m, "move");
      if(in->dir) { snprintf(a, sizeof a, "usp"); snprintf(b, sizeof b, "a%u", in->reg); }
      else { snprintf(a, sizeof a, "a%u", in->reg); snprintf(b, sizeof b, "usp"); }
      break;
    case OP_NEGX: case OP_CLR: case OP_NEG: case OP_NOT: case OP_TST: {
      static const char* const names[5] = {"negx", "clr", "neg", "not", "tst"};
      int k = in->id == OP_NEGX ? 0 : in->id == OP_CLR ? 1 : in->id == OP_NEG ? 2 : in->id == OP_NOT ? 3 : 4;
      snprintf(m, sizeof m, "%s.%s", names[k], sz);
      formatOperand(in, &in->ea[0], a, sizeof a, in->size);
      break;
    }
    case OP_ABCD: snprintf(m, sizeof m, "abcd.b");
      if(in->type) { snprintf(a, sizeof a, "-(a%u)", in->ea[0].reg); snprintf(b, sizeof b, "-(a%u)", in->ea[1].reg); }
      else { snprintf(a, sizeof a, "d%u", in->ea[0].reg); snprintf(b, sizeof b, "d%u", in->ea[1].reg); }
      break;
    case OP_SBCD: snprintf(m, sizeof m, "sbcd.b");
      if(in->type) { snprintf(a, sizeof a, "-(a%u)", in->ea[0].reg); snprintf(b, sizeof b, "-(a%u)", in->ea[1].reg); }
      else { snprintf(a, sizeof a, "d%u", in->ea[0].reg); snprintf(b, sizeof b, "d%u", in->ea[1].reg); }
      break;
    case OP_NBCD: snprintf(m, sizeof m, "nbcd.b"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_B); break;
    case OP_ADDX: case OP_SUBX: {
      snprintf(m, sizeof m, "%s.%s", in->id == OP_ADDX ? "addx" : "subx", sz);
      if(in->type) { snprintf(a, sizeof a, "-(a%u)", in->ea[0].reg); snprintf(b, sizeof b, "-(a%u)", in->ea[1].reg); }
      else { snprintf(a, sizeof a, "d%u", in->ea[0].reg); snprintf(b, sizeof b, "d%u", in->ea[1].reg); }
      break;
    }
    case OP_CMPM: snprintf(m, sizeof m, "cmpm.%s", sz);
      snprintf(a, sizeof a, "(a%u)+", in->ea[0].reg); snprintf(b, sizeof b, "(a%u)+", in->ea[1].reg); break;
    case OP_PEA: snprintf(m, sizeof m, "pea.l"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_L); break;
    case OP_TAS: snprintf(m, sizeof m, "tas.b"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_B); break;
    case OP_SWAP: snprintf(m, sizeof m, "swap"); snprintf(a, sizeof a, "d%u", in->reg); break;
    case OP_EXT: snprintf(m, sizeof m, "ext.%s", sz); snprintf(a, sizeof a, "d%u", in->reg); break;
    case OP_EXG:
      snprintf(m, sizeof m, "exg.l");
      if(in->type == 0) { snprintf(a, sizeof a, "d%u", in->reg); snprintf(b, sizeof b, "d%u", in->ea[0].reg); }
      else if(in->type == 1) { snprintf(a, sizeof a, "a%u", in->reg); snprintf(b, sizeof b, "a%u", in->ea[0].reg); }
      else { snprintf(a, sizeof a, "d%u", in->reg); snprintf(b, sizeof b, "a%u", in->ea[0].reg); }
      break;
    case OP_LINK: snprintf(m, sizeof m, "link.w"); snprintf(a, sizeof a, "a%u", in->reg); snprintf(b, sizeof b, "#$%x", (unsigned) (in->imm & 0xFFFF)); break;
    case OP_UNLK: snprintf(m, sizeof m, "unlk"); snprintf(a, sizeof a, "a%u", in->reg); break;
    case OP_TRAP: snprintf(m, sizeof m, "trap"); snprintf(a, sizeof a, "#$%x", (unsigned) in->vec); break;
    case OP_TRAPV: snprintf(m, sizeof m, "trapv"); break;
    case OP_RTE: snprintf(m, sizeof m, "rte"); break;
    case OP_RTS: snprintf(m, sizeof m, "rts"); break;
    case OP_RESET: snprintf(m, sizeof m, "reset"); break;
    case OP_NOP: snprintf(m, sizeof m, "nop"); break;
    case OP_STOP: snprintf(m, sizeof m, "stop"); snprintf(a, sizeof a, "#$%x", (unsigned) in->imm); break;
    case OP_RTR: snprintf(m, sizeof m, "rtr"); break;
    case OP_JSR: snprintf(m, sizeof m, "jsr"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_L); break;
    case OP_JMP: snprintf(m, sizeof m, "jmp"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_L); break;
    case OP_LEA: snprintf(m, sizeof m, "lea.l"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_L); snprintf(b, sizeof b, "a%u", in->reg); break;
    case OP_CHK: snprintf(m, sizeof m, "chk.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "d%u", in->reg); break;
    case OP_ARITH:
      snprintf(m, sizeof m, "%s.%s", kAlu[in->opmode], sz);
      if(in->dir) { snprintf(a, sizeof a, "d%u", in->reg); formatOperand(in, &in->ea[0], b, sizeof b, in->size); }
      else { formatOperand(in, &in->ea[0], a, sizeof a, in->size); snprintf(b, sizeof b, "d%u", in->reg); }
      break;
    case OP_ADDA: case OP_SUBA: case OP_CMPA:
      snprintf(m, sizeof m, "%s.%s", in->id == OP_ADDA ? "adda" : in->id == OP_SUBA ? "suba" : "cmpa", sz);
      formatOperand(in, &in->ea[0], a, sizeof a, in->size);
      snprintf(b, sizeof b, "a%u", in->reg);
      break;
    case OP_ADDQ: case OP_SUBQ:
      snprintf(m, sizeof m, "%s.%s", in->id == OP_ADDQ ? "addq" : "subq", sz);
      snprintf(a, sizeof a, "#$%x", (unsigned) (in->count == 0 ? 8 : in->count));
      formatOperand(in, &in->ea[0], b, sizeof b, in->size);
      break;
    case OP_DIVU: snprintf(m, sizeof m, "divu.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "d%u", in->reg); break;
    case OP_DIVS: snprintf(m, sizeof m, "divs.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "d%u", in->reg); break;
    case OP_MULU: snprintf(m, sizeof m, "mulu.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "d%u", in->reg); break;
    case OP_MULS: snprintf(m, sizeof m, "muls.w"); formatOperand(in, &in->ea[0], a, sizeof a, SZ_W); snprintf(b, sizeof b, "d%u", in->reg); break;
    case OP_SHIFT: {
      static const char* const names[4] = {"as", "ls", "rox", "ro"};
      snprintf(m, sizeof m, "%s%s.%s", names[in->type], in->dir ? "l" : "r", sz);
      if(in->ea[0].mode != EA_DN) {
        formatOperand(in, &in->ea[0], a, sizeof a, SZ_W);
        snprintf(out, n, "%s %s", m, a);
        return;
      }
      if(in->reg) {
        snprintf(a, sizeof a, "d%u", in->count);
      } else if(in->ea[0].mode == EA_DN) {
        snprintf(a, sizeof a, "#$%x", (unsigned) (in->count == 0 ? 8 : in->count));
      }
      formatOperand(in, &in->ea[0], b, sizeof b, in->size);
      break;
    }
    case OP_BCC: {
      uint32_t target = in->ea[0].pcBase + (uint32_t) in->ea[0].disp;
      const char* form = in->type ? "w" : "b";
      if(in->cond == 1) snprintf(m, sizeof m, "bsr.%s", form);
      else if(in->cond == 0) snprintf(m, sizeof m, "bra.%s", form);
      else snprintf(m, sizeof m, "b%s.%s", kCondName[in->cond], form);
      snprintf(a, sizeof a, "$%x", (unsigned) target);
      break;
    }
    case OP_DBCC:
      if(in->cond == 1) snprintf(m, sizeof m, "dbra");
      else if(in->cond == 0) snprintf(m, sizeof m, "dbt");
      else snprintf(m, sizeof m, "db%s", kCondName[in->cond]);
      snprintf(a, sizeof a, "d%u", in->ea[0].reg);
      snprintf(b, sizeof b, "$%x", (unsigned) (in->ea[1].pcBase + (uint32_t) in->ea[1].disp));
      break;
    case OP_SCC:
      if(in->cond == 0) snprintf(m, sizeof m, "st");
      else if(in->cond == 1) snprintf(m, sizeof m, "sf");
      else snprintf(m, sizeof m, "s%s", kCondName[in->cond]);
      formatOperand(in, &in->ea[0], a, sizeof a, SZ_B);
      break;
    default:
      snprintf(m, sizeof m, "illegal");
      break;
  }
  if(b[0] != 0) snprintf(out, n, "%s %s, %s", m, a, b);
  else if(a[0] != 0) snprintf(out, n, "%s %s", m, a);
  else snprintf(out, n, "%s", m);
}

int m68k_disassemble(const uint8_t* code, size_t size, uint32_t addr, char* out, size_t outSize) {
  Reader r;
  memset(&r, 0, sizeof r);
  r.img = code;
  r.size = size;
  r.adr = addr;
  Insn in;
  if(!decode(&r, &in)) {
    if(outSize > 0) out[0] = 0;
    return 0;
  }
  formatInsn(&in, addr, out, outSize);
  return (int) (r.adr - addr);
}
