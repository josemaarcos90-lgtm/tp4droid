// The 68000's flags and memory access for the translated routines: each helper sets the
// flags exactly as the instruction it stands for (see the comments). X is bit 4 of sr, N 3,
// Z 2, V 1, C 0.
#ifndef MD_PORT_FLAGS_H
#define MD_PORT_FLAGS_H

#include "../md_port.h"

static inline uint32_t sx(uint16_t v) { return (uint32_t) (int32_t) (int16_t) v; }
static inline uint16_t lo(uint32_t v) { return (uint16_t) v; }
static inline uint32_t setlo(uint32_t r, uint16_t v) { return (r & 0xFFFF0000u) | v; }
static inline uint32_t setb(uint32_t r, uint8_t v) { return (r & 0xFFFFFF00u) | v; }
static inline uint32_t A3(Md* md, int32_t off) { return (md->cpu.a[3] + (uint32_t) off) & 0xFFFFFFu; }
static inline uint8_t rb(Md* md, uint32_t a) { return md_read8(md, a & 0xFFFFFFu); }
static inline uint16_t rw(Md* md, uint32_t a) { return md_read16(md, a & 0xFFFFFFu); }
static inline uint32_t rl(Md* md, uint32_t a) { return md_read32(md, a & 0xFFFFFFu); }
static inline void wb(Md* md, uint32_t a, uint8_t v) { md_write8(md, a & 0xFFFFFFu, v); }
static inline void ww(Md* md, uint32_t a, uint16_t v) { md_write16(md, a & 0xFFFFFFu, v); }
static inline void wl(Md* md, uint32_t a, uint32_t v) { md_write32(md, a & 0xFFFFFFu, v); }
static inline uint16_t var16(Md* md, int32_t off) { return rw(md, A3(md, off)); }

// Flags. X is bit 4, N 3, Z 2, V 1, C 0.
enum { FX = 0x10, FN = 0x08, FZ = 0x04, FV = 0x02, FC = 0x01 };
static inline void setNZVC(Md* md, uint16_t f) { md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x0Fu) | f); }
static inline void setAll(Md* md, uint16_t f) { md->cpu.sr = (uint16_t) ((md->cpu.sr & ~0x1Fu) | f); }
static inline bool flag(Md* md, uint16_t f) { return (md->cpu.sr & f) != 0; }
// move, tst, and, or, clr, swap: N and Z, V and C clear.
static inline void nzw(Md* md, uint16_t v) { setNZVC(md, (v & 0x8000 ? FN : 0) | (v == 0 ? FZ : 0)); }
static inline void nzb(Md* md, uint8_t v) { setNZVC(md, (v & 0x80 ? FN : 0) | (v == 0 ? FZ : 0)); }
static inline void nzl(Md* md, uint32_t v) { setNZVC(md, (v & 0x80000000u ? FN : 0) | (v == 0 ? FZ : 0)); }
static inline uint16_t subFlags(uint32_t dst, uint32_t src, uint32_t top) {
  uint32_t mask = top | (top - 1), r = (dst - src) & mask;
  return (r & top ? FN : 0) | (r == 0 ? FZ : 0) | (((dst ^ src) & (dst ^ r) & top) ? FV : 0) | ((src & mask) > (dst & mask) ? FC : 0);
}
// cmp: dst - src, X kept.
static inline void cmpw(Md* md, uint16_t dst, uint16_t src) { setNZVC(md, subFlags(dst, src, 0x8000)); }
static inline void cmpb(Md* md, uint8_t dst, uint8_t src) { setNZVC(md, subFlags(dst, src, 0x80)); }
static inline void cmpl(Md* md, uint32_t dst, uint32_t src) { setNZVC(md, subFlags(dst, src, 0x80000000u)); }
// add / sub (and addq, subq, addi, subi): every flag.
static inline uint16_t subw(Md* md, uint16_t dst, uint16_t src) {
  uint16_t f = subFlags(dst, src, 0x8000);
  setAll(md, f | (f & FC ? FX : 0));
  return (uint16_t) (dst - src);
}
static inline uint16_t addw(Md* md, uint16_t dst, uint16_t src) {
  uint16_t r = (uint16_t) (dst + src);
  bool c = (uint32_t) dst + src > 0xFFFF;
  bool v = ((~(dst ^ src) & (dst ^ r)) & 0x8000) != 0;
  setAll(md, (c ? FX | FC : 0) | (r & 0x8000 ? FN : 0) | (r == 0 ? FZ : 0) | (v ? FV : 0));
  return r;
}
// lsl / lsr by a count of 1 to 8: X and C the last bit out.
static inline uint16_t lslw(Md* md, uint16_t v, int n) {
  uint16_t r = (uint16_t) (v << n);
  bool c = (v >> (16 - n)) & 1;
  setAll(md, (c ? FX | FC : 0) | (r & 0x8000 ? FN : 0) | (r == 0 ? FZ : 0));
  return r;
}
static inline uint16_t lsrw(Md* md, uint16_t v, int n) {
  uint16_t r = (uint16_t) (v >> n);
  bool c = (v >> (n - 1)) & 1;
  setAll(md, (c ? FX | FC : 0) | (r == 0 ? FZ : 0));
  return r;
}
static inline uint32_t lsrl(Md* md, uint32_t v, int n) {
  uint32_t r = v >> n;
  bool c = (v >> (n - 1)) & 1;
  setAll(md, (c ? FX | FC : 0) | (r == 0 ? FZ : 0));
  return r;
}
static inline uint32_t addl(Md* md, uint32_t dst, uint32_t src) {
  uint32_t r = dst + src;
  bool c = r < dst;
  bool v = ((~(dst ^ src) & (dst ^ r)) & 0x80000000u) != 0;
  setAll(md, (c ? FX | FC : 0) | (r & 0x80000000u ? FN : 0) | (r == 0 ? FZ : 0) | (v ? FV : 0));
  return r;
}
static inline uint32_t lsll(Md* md, uint32_t v, int n) {
  uint32_t r = v << n;
  bool c = (v >> (32 - n)) & 1;
  setAll(md, (c ? FX | FC : 0) | (r & 0x80000000u ? FN : 0) | (r == 0 ? FZ : 0));
  return r;
}
static inline uint32_t swapl(Md* md, uint32_t v) { uint32_t r = (v << 16) | (v >> 16); nzl(md, r); return r; }
static inline uint16_t negw(Md* md, uint16_t v) {
  uint16_t r = (uint16_t) (0 - v);
  setAll(md, (v != 0 ? FX | FC : 0) | (r & 0x8000 ? FN : 0) | (r == 0 ? FZ : 0) | (v == 0x8000 ? FV : 0));
  return r;
}
// ror: C the last bit out (the result's top bit), X kept.
static inline uint16_t rorw(Md* md, uint16_t v, int n) {
  uint16_t r = (uint16_t) ((v >> n) | (v << (16 - n)));
  setNZVC(md, (r & 0x8000 ? FN | FC : 0) | (r == 0 ? FZ : 0));
  return r;
}
// btst: Z the bit's complement, nothing else.
static inline void btst(Md* md, uint32_t v, int bit) {
  md->cpu.sr = (uint16_t) ((md->cpu.sr & ~FZ) | ((v >> bit) & 1 ? 0 : FZ));
}
// The conditions.
static inline bool lt(Md* md) { return flag(md, FN) != flag(md, FV); }
static inline bool ge(Md* md) { return !lt(md); }
static inline bool le(Md* md) { return flag(md, FZ) || lt(md); }
static inline bool eq(Md* md) { return flag(md, FZ); }
static inline bool gt(Md* md) { return !le(md); }

// Any size (sz 1, 2 or 4 bytes), as the 68000 core does them (src/md/m68k.c).
static inline uint32_t szMask(int sz) { return sz == 1 ? 0xFFu : sz == 2 ? 0xFFFFu : 0xFFFFFFFFu; }
static inline uint32_t szSign(int sz) { return sz == 1 ? 0x80u : sz == 2 ? 0x8000u : 0x80000000u; }
// move, tst, and, or, eor, not, clr: N and Z, V and C cleared, X kept.
static inline void nzs(Md* md, uint32_t v, int sz) {
  v &= szMask(sz);
  setNZVC(md, (v & szSign(sz) ? FN : 0) | (v == 0 ? FZ : 0));
}
// A data register's low sz bytes replaced.
static inline uint32_t putr(uint32_t reg, uint32_t v, int sz) {
  uint32_t m = szMask(sz);
  return (reg & ~m) | (v & m);
}
// add / addq / addi: every flag.
static inline uint32_t adds(Md* md, uint32_t dst, uint32_t src, int sz) {
  uint32_t m = szMask(sz), t = szSign(sz);
  dst &= m; src &= m;
  uint32_t r = (dst + src) & m;
  bool c = sz == 4 ? r < dst : (dst + src) > m;
  bool v = ((~(dst ^ src) & (dst ^ r)) & t) != 0;
  setAll(md, (c ? FX | FC : 0) | (r & t ? FN : 0) | (r == 0 ? FZ : 0) | (v ? FV : 0));
  return r;
}
// sub / subq / subi: every flag.
static inline uint32_t subs(Md* md, uint32_t dst, uint32_t src, int sz) {
  uint16_t f = subFlags(dst, src, szSign(sz));
  setAll(md, f | (f & FC ? FX : 0));
  return (dst - src) & szMask(sz);
}
// cmp: X kept.
static inline void cmps(Md* md, uint32_t dst, uint32_t src, int sz) { setNZVC(md, subFlags(dst, src, szSign(sz))); }
static inline uint32_t negs(Md* md, uint32_t v, int sz) { return subs(md, 0, v, sz); }
// asl/asr (type 0), lsl/lsr (1), roxl/roxr (2), rol/ror (3), by n (0 to 63).
static inline uint32_t shifts(Md* md, uint32_t v, int sz, int type, bool left, int n) {
  uint32_t mask = szMask(sz), sign = szSign(sz);
  bool x = flag(md, FX), c = false, overflow = false;
  v &= mask;
  if(n == 0) {
    md->cpu.sr &= (uint16_t) ~(FC | FV);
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
  uint16_t f = (uint16_t) ((c ? FC : 0) | (overflow ? FV : 0) | (v & sign ? FN : 0) | (v == 0 ? FZ : 0));
  if(type == 2) f |= x ? FX : 0;
  else if(type != 3) f |= c ? FX : 0;
  else f |= md->cpu.sr & FX;
  setAll(md, f);
  return v;
}
// mulu.w / muls.w: the long result, N and Z of it, V and C cleared.
static inline uint32_t mulu(Md* md, uint32_t dst, uint32_t src) {
  uint32_t r = (uint32_t) (uint16_t) dst * (uint16_t) src;
  setNZVC(md, (r & 0x80000000u ? FN : 0) | (r == 0 ? FZ : 0));
  return r;
}
static inline uint32_t muls(Md* md, uint32_t dst, uint32_t src) {
  uint32_t r = (uint32_t) ((int32_t) (int16_t) dst * (int32_t) (int16_t) src);
  setNZVC(md, (r & 0x80000000u ? FN : 0) | (r == 0 ? FZ : 0));
  return r;
}
// divu.w / divs.w (never by 0 here): the register as the core leaves it; on overflow only V
// is set and the register stays.
static inline uint32_t divu(Md* md, uint32_t dst, uint16_t divisor) {
  uint32_t q = dst / divisor, r = dst % divisor;
  if(q > 0xFFFF) { md->cpu.sr |= FV; return dst; }
  setNZVC(md, (q & 0x8000 ? FN : 0) | (q == 0 ? FZ : 0));
  return (r << 16) | q;
}
static inline uint32_t divs(Md* md, uint32_t dst, uint16_t divisor) {
  int32_t n = (int32_t) dst, d = (int16_t) divisor;
  if(n == INT32_MIN && d == -1) { md->cpu.sr |= FV; return dst; }
  int32_t q = n / d, r = n % d;
  if(q > 32767 || q < -32768) { md->cpu.sr |= FV; return dst; }
  setNZVC(md, (q & 0x8000 ? FN : 0) | ((q & 0xFFFF) == 0 ? FZ : 0));
  return ((uint32_t) (uint16_t) r << 16) | (uint16_t) q;
}
static inline bool mi(Md* md) { return flag(md, FN); }
static inline bool cs(Md* md) { return flag(md, FC); }
static inline bool hi(Md* md) { return !flag(md, FC) && !flag(md, FZ); }

#endif
