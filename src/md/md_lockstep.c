#include "md_lockstep.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "md_port.h"

enum { kMaxSteps = 2000000, kMaxDetails = 3, kMaxPending = 32 };

typedef struct FuncStats {
  unsigned long calls, matched, mismatched, unchecked, declined;
  unsigned long steps;  // verify mode: the original's instructions over all its checked calls
} FuncStats;

// A call that is running for real (the original, in verify mode): where it comes back to.
typedef struct Pending {
  uint32_t ret, sp;
  const MdPortFunc* f;
} Pending;

struct MdLockstep {
  MdPortMode mode;
  uint8_t entryBits[0x10000];  // entry points by (address & $FFFFF) / 2, as a bitmap
  FuncStats* stats;
  Md* state;   // the machine at the call
  Md* orig;    // after the original
  Md* c;       // after the C version
  Pending pending[kMaxPending];
  int pendingCount;
  bool busy;
  bool paced;    // native mode: a stretch after a wait has run, at video frame paceFrame
  int paceFrame;
  unsigned long emulated, translated;
  unsigned long covered;  // verify mode: instructions of the originals the C versions replace
  char* details;
  size_t detailsLen;
};

// What md_port_call and md_port_decline report to the lockstep.
static bool declined;
static bool callFailed;
static uint32_t lowestSp;

void md_port_decline(void) { declined = true; }
bool md_port_take_declined(void) {
  bool d = declined;
  declined = false;
  return d;
}

const MdPortFunc* md_port_find(uint32_t addr) {
  int lo = 0, hi = md_port_func_count - 1;
  while(lo <= hi) {
    int mid = (lo + hi) / 2;
    if(md_port_funcs[mid].addr == addr) return &md_port_funcs[mid];
    if(md_port_funcs[mid].addr < addr) lo = mid + 1; else hi = mid - 1;
  }
  return NULL;
}

static long runSteps;   // how many instructions the last runUntil took
// Steps md_port_call ran of the original from inside a translated routine: not C's work.
static long calledSteps;

// Whether pc is where the call ends: `ret`, or for a stretch between waits (f) any of them.
static bool atEnd(uint32_t pc, const MdPortFunc* f, uint32_t ret) {
  if(f == NULL || f->call != MD_CALL_WAIT) return pc == ret;
  if(f->exit && pc == f->exit) return true;
  for(int i = 0; i < md_port_idle_count; i++) if(pc == md_port_idle[i][0]) return true;
  return false;
}

// Steps the 68000 alone (no time passes, no interrupt is taken) until pc is at the call's end
// with the stack pointer at `sp`. False if it doesn't get there.
static bool runUntil(Md* md, const MdPortFunc* f, uint32_t ret, uint32_t sp) {
  uint8_t irq = md->cpu.irqLine;
  bool back = false;
  runSteps = 0;
  for(int i = 0; i < kMaxSteps; i++) {
    if(md->cpu.a[7] == sp && atEnd(md->cpu.pc, f, ret)) { back = true; runSteps = i; break; }
    if(f == NULL && md_port_watch) md_port_watch(md);
    md->cpu.irqLine = 0;
    m68k_step(&md->cpu);
    if(md->cpu.a[7] < lowestSp) lowestSp = md->cpu.a[7];
  }
  md->cpu.irqLine = irq;
  return back;
}

void (*md_port_watch)(Md* md);

void md_port_call(Md* md, uint32_t target, uint32_t ret) {
  uint32_t sp = md->cpu.a[7];
  md->cpu.a[7] = sp - 4;
  if(md->cpu.a[7] < lowestSp) lowestSp = md->cpu.a[7];
  md_write32(md, md->cpu.a[7], ret);
  md->cpu.pc = target;
  if(!runUntil(md, NULL, ret, sp)) callFailed = true;
  calledSteps += runSteps;
}

MdLockstep* md_lockstep_create(MdPortMode mode) {
  MdLockstep* ls = calloc(1, sizeof *ls);
  if(ls == NULL) return NULL;
  ls->mode = mode;
  ls->stats = calloc((size_t) md_port_func_count + 1, sizeof(FuncStats));
  for(int i = 1; i < md_port_func_count; i++) {
    if(md_port_funcs[i].addr <= md_port_funcs[i - 1].addr) {
      fprintf(stderr, "src/md/port/registry.c: %s is out of address order\n", md_port_funcs[i].name);
      abort();
    }
  }
  for(int i = 0; i < md_port_func_count; i++) {
    uint32_t k = (md_port_funcs[i].addr & 0xFFFFF) >> 1;
    ls->entryBits[k >> 3] |= (uint8_t) (1 << (k & 7));
  }
  if(mode == MD_PORT_VERIFY) {
    ls->state = malloc(sizeof(Md));
    ls->orig = malloc(sizeof(Md));
    ls->c = malloc(sizeof(Md));
  }
  return ls;
}

void md_lockstep_destroy(MdLockstep* ls) {
  if(ls == NULL) return;
  free(ls->stats);
  free(ls->state);
  free(ls->orig);
  free(ls->c);
  free(ls->details);
  free(ls);
}

MdPortMode md_lockstep_mode(const MdLockstep* ls) { return ls->mode; }

void md_lockstep_reset(MdLockstep* ls) {
  if(ls == NULL) return;
  ls->pendingCount = 0;
  ls->busy = false;
  ls->paced = false;
}

int md_lockstep_since(const MdLockstep* ls, const Md* md) {
  if(ls == NULL || !ls->paced) return md_port_pace;
  int since = md->frame - ls->paceFrame;
  return since < 0 || since > md_port_pace ? md_port_pace : since;
}

void md_lockstep_set_since(MdLockstep* ls, const Md* md, int since) {
  if(ls == NULL) return;
  ls->paced = since >= 0 && since < md_port_pace;
  ls->paceFrame = md->frame - since;
}

void md_lockstep_take_counts(MdLockstep* ls, unsigned long* emulated, unsigned long* translated,
                             unsigned long* covered) {
  if(emulated) *emulated = ls->emulated;
  if(translated) *translated = ls->translated;
  if(covered) *covered = ls->covered;
  ls->emulated = ls->translated = ls->covered = 0;
}

#ifdef __GNUC__
static void addDetail(MdLockstep* ls, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
static void addDetail(MdLockstep* ls, const char* fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if(n < 0) return;
  if(n >= (int) sizeof buf) n = sizeof buf - 1;
  char* d = realloc(ls->details, ls->detailsLen + (size_t) n + 1);
  if(d == NULL) return;
  ls->details = d;
  memcpy(ls->details + ls->detailsLen, buf, (size_t) n + 1);
  ls->detailsLen += (size_t) n;
}

// Puts the CPU back at the caller after a translated routine.
static void leave(Md* md, const MdPortFunc* f, uint32_t ret, uint32_t sp) {
  if(f->call != MD_CALL_WAIT) md->cpu.pc = ret;
  md->cpu.a[7] = sp;
  if(f->call == MD_CALL_RTE) md->cpu.sr = md_read16(md, sp - 6);
}

// Where the call comes back to, and the stack pointer then.
static void exitOf(Md* md, const MdPortFunc* f, uint32_t* ret, uint32_t* sp) {
  if(f->call == MD_CALL_SPAN || f->call == MD_CALL_WAIT) {
    *ret = f->exit;
    *sp = md->cpu.a[7];
  } else if(f->call == MD_CALL_RTE) {
    *ret = md_read32(md, md->cpu.a[7] + 2) & 0xFFFFFF;
    *sp = md->cpu.a[7] + 6;
  } else {
    *ret = md_read32(md, md->cpu.a[7]) & 0xFFFFFF;
    *sp = md->cpu.a[7] + 4;
  }
}

// Runs the C version on the machine and takes the CPU back to the caller. False if it
// declined, leaving the machine as it was.
static bool runC(Md* md, const MdPortFunc* f, uint32_t ret, uint32_t sp) {
  declined = false;
  callFailed = false;
  f->fn(md);
  if(md_port_take_declined()) return false;
  leave(md, f, ret, sp);
  return true;
}

static int ramDiff(const MdLockstep* ls, int from, uint32_t skipLo, uint32_t skipHi) {
  for(int i = from; i < 0x10000; i++) {
    if((uint32_t) i >= skipLo && (uint32_t) i < skipHi) continue;
    if(ls->c->ram[i] != ls->orig->ram[i]) return i;
  }
  return -1;
}

static int bytesDiff(const uint8_t* a, const uint8_t* b, int n, int from) {
  for(int i = from; i < n; i++)
    if(a[i] != b[i]) return i;
  return -1;
}

// Compares the original's result with C's; describes the differences when `detailed`.
static bool compare(MdLockstep* ls, const MdPortFunc* f, uint32_t skipLo, uint32_t skipHi, bool detailed, int frame) {
  const Md* o = ls->orig;
  const Md* c = ls->c;
  bool regs = o->cpu.pc == c->cpu.pc && o->cpu.a[7] == c->cpu.a[7];
  for(int i = 0; i < 8; i++) {
    if(!(f->dead & MD_DEAD_D(i)) && o->cpu.d[i] != c->cpu.d[i]) regs = false;
    if(i < 7 && !(f->dead & MD_DEAD_A(i)) && o->cpu.a[i] != c->cpu.a[i]) regs = false;
  }
  uint16_t srMask = (f->dead & MD_DEAD_FLAGS) ? 0xFFE0 : 0xFFFF;
  if((o->cpu.sr & srMask) != (c->cpu.sr & srMask)) regs = false;
  bool ram = ramDiff(ls, 0, skipLo, skipHi) < 0;
  bool vdp = memcmp(&o->vdp, &c->vdp, sizeof o->vdp) == 0;
  bool sound = memcmp(o->zram, c->zram, sizeof o->zram) == 0 && memcmp(&o->ym, &c->ym, sizeof o->ym) == 0 &&
    memcmp(&o->psg, &c->psg, sizeof o->psg) == 0 && o->zbank == c->zbank &&
    o->z80BusRequested == c->z80BusRequested && o->z80ResetHeld == c->z80ResetHeld;
  bool bus = o->dmaBusy == c->dmaBusy && o->dmaFillPending == c->dmaFillPending &&
    o->vintPending == c->vintPending && o->hintPending == c->hintPending &&
    memcmp(o->pad, c->pad, sizeof o->pad) == 0;
  if(regs && ram && vdp && sound && bus) return true;
  if(!detailed) return false;
  addDetail(ls, "%s ($%06X) mismatch at frame %d:\n", f->name, f->addr, frame);
  if(!regs) {
    for(int k = 0; k < 2; k++) {
      const Md* m = k ? c : o;
      addDetail(ls, "  %s d: %08X %08X %08X %08X %08X %08X %08X %08X\n", k ? "C:       " : "original:",
        m->cpu.d[0], m->cpu.d[1], m->cpu.d[2], m->cpu.d[3], m->cpu.d[4], m->cpu.d[5], m->cpu.d[6], m->cpu.d[7]);
      addDetail(ls, "  %s a: %08X %08X %08X %08X %08X %08X %08X %08X pc %06X sr %04X\n", k ? "C:       " : "original:",
        m->cpu.a[0], m->cpu.a[1], m->cpu.a[2], m->cpu.a[3], m->cpu.a[4], m->cpu.a[5], m->cpu.a[6], m->cpu.a[7],
        m->cpu.pc, m->cpu.sr);
    }
  }
  for(int i = ramDiff(ls, 0, skipLo, skipHi), shown = 0; i >= 0 && shown < 8; i = ramDiff(ls, i + 1, skipLo, skipHi), shown++)
    addDetail(ls, "  RAM $FF%04X: original %02X, C %02X\n", i, o->ram[i], c->ram[i]);
  if(!vdp) {
    for(int i = bytesDiff(o->vdp.vram, c->vdp.vram, 0x10000, 0), shown = 0; i >= 0 && shown < 8;
        i = bytesDiff(o->vdp.vram, c->vdp.vram, 0x10000, i + 1), shown++)
      addDetail(ls, "  VRAM $%04X: original %02X, C %02X\n", i, o->vdp.vram[i], c->vdp.vram[i]);
    for(int i = bytesDiff(o->vdp.cram, c->vdp.cram, 0x80, 0), shown = 0; i >= 0 && shown < 4;
        i = bytesDiff(o->vdp.cram, c->vdp.cram, 0x80, i + 1), shown++)
      addDetail(ls, "  CRAM $%02X: original %02X, C %02X\n", i, o->vdp.cram[i], c->vdp.cram[i]);
    for(int i = bytesDiff(o->vdp.vsram, c->vdp.vsram, 0x50, 0), shown = 0; i >= 0 && shown < 4;
        i = bytesDiff(o->vdp.vsram, c->vdp.vsram, 0x50, i + 1), shown++)
      addDetail(ls, "  VSRAM $%02X: original %02X, C %02X\n", i, o->vdp.vsram[i], c->vdp.vsram[i]);
    for(int i = 0; i < 24; i++)
      if(o->vdp.reg[i] != c->vdp.reg[i]) addDetail(ls, "  VDP register %d: original %02X, C %02X\n", i, o->vdp.reg[i], c->vdp.reg[i]);
    if(o->vdp.adr != c->vdp.adr || o->vdp.code != c->vdp.code || o->vdp.latchFull != c->vdp.latchFull)
      addDetail(ls, "  VDP port: original adr %04X code %02X latch %d, C adr %04X code %02X latch %d\n",
        o->vdp.adr, o->vdp.code, o->vdp.latchFull, c->vdp.adr, c->vdp.code, c->vdp.latchFull);
  }
  if(!sound) addDetail(ls, "  the sound side differs (Z80 RAM, YM2612, PSG or the Z80's bus)\n");
  if(!bus) addDetail(ls, "  the bus state differs (DMA, pending interrupts or the pads)\n");
  return false;
}

// Junk in the registers the callers don't read, once the call is back.
static void poison(Md* md, const MdPortFunc* f) {
  for(int i = 0; i < 8; i++) {
    if(f->dead & MD_DEAD_D(i)) md->cpu.d[i] ^= 0xA5C35A3Cu + (uint32_t) i;
    if(i < 7 && (f->dead & MD_DEAD_A(i))) md->cpu.a[i] ^= 0x00C3A5F0u + (uint32_t) i * 2;
  }
  if(f->dead & MD_DEAD_FLAGS) md->cpu.sr ^= 0x001F;
}

// The machine as it was at the call, with the links the tool or the app set since.
static void restore(Md* md, const Md* state) {
  int audioLen = md->audioLen;
  md_load_state(md, (const uint8_t*) state, (int) sizeof *state);
  md->audioLen = audioLen;
}

static void verify(MdLockstep* ls, Md* md, const MdPortFunc* f, FuncStats* st) {
  uint32_t ret, sp;
  exitOf(md, f, &ret, &sp);
  // The hooks belong to the real run: the two trial runs keep out of them.
  void (*dmaHook)(void*, Md*, uint32_t, uint32_t, uint16_t, bool) = md->dmaHook;
  ls->busy = true;
  md_save_state(md, (uint8_t*) ls->state);
  md->dmaHook = NULL;
  uint32_t entrySp = md->cpu.a[7];
  lowestSp = entrySp;
  bool back = runUntil(md, f, ret, sp);
  uint32_t origLowest = lowestSp;
  long origSteps = back ? runSteps : 0;
  if(back) st->steps += (unsigned long) runSteps;
  if(back) {
    memcpy(ls->orig, md, sizeof *md);
    restore(md, ls->state);
    md->dmaHook = NULL;
    lowestSp = entrySp;
    calledSteps = 0;
    bool ran = runC(md, f, ret, sp) && !callFailed;
    // (A translated routine inside another one's call is part of that one's work; an
    // interrupt isn't: the routine it lands in was measured without it.)
    if(ran && (ls->pendingCount == 0 || f->call == MD_CALL_RTE) && origSteps > calledSteps) ls->covered += (unsigned long) (origSteps - calledSteps);
    if(!ran) {
      st->declined++;
    } else {
      memcpy(ls->c, md, sizeof *md);
      // The stack below the call is scratch: what either version pushed there.
      uint32_t lowest = lowestSp < origLowest ? lowestSp : origLowest;
      uint32_t skipLo = lowest & 0xFFFF, skipHi = entrySp & 0xFFFF;
      if(skipHi < skipLo) skipLo = skipHi;
      if(compare(ls, f, skipLo, skipHi, false, md->frame)) {
        st->matched++;
      } else {
        if(st->mismatched < kMaxDetails) compare(ls, f, skipLo, skipHi, true, md->frame);
        st->mismatched++;
      }
    }
  } else {
    st->unchecked++;
  }
  restore(md, ls->state);
  md->dmaHook = dmaHook;
  ls->busy = false;
  if(ls->pendingCount < kMaxPending) ls->pending[ls->pendingCount++] = (Pending) { ret, sp, f };
}

// Native mode: whether the stretch after a wait is too early (md_port_pace). If so the 68000
// goes back to the wait, which is over, and comes here again.
static bool hold(MdLockstep* ls, Md* md, const MdPortFunc* f) {
  if(f->call != MD_CALL_WAIT) return false;
  for(int i = 0; i < md_port_idle_count; i++) {
    if(md_port_idle[i][1] != f->addr) continue;
    int since = md->frame - ls->paceFrame;
    if(!ls->paced || since < 0 || since >= md_port_pace) break;
    md->cpu.pc = md_port_idle[i][0];
    return true;
  }
  ls->paced = true;
  ls->paceFrame = md->frame;
  return false;
}

void md_lockstep_step(MdLockstep* ls, Md* md) {
  if(ls == NULL || ls->mode == MD_PORT_OFF || ls->busy) return;
  uint32_t pc = md->cpu.pc & 0xFFFFFF;
  bool idle = false;
  for(int i = 0; i < md_port_idle_count && !idle; i++) idle = pc >= md_port_idle[i][0] && pc < md_port_idle[i][1];
  if(!idle) ls->emulated++;
  // Calls the original is running for real, back at their callers (or left behind).
  while(ls->pendingCount > 0) {
    Pending* p = &ls->pending[ls->pendingCount - 1];
    if(md->cpu.a[7] == p->sp && atEnd(pc, p->f, p->ret)) {
      poison(md, p->f);
      ls->pendingCount--;
    } else if(md->cpu.a[7] > p->sp) {
      ls->pendingCount--;
    } else {
      break;
    }
  }
  if(pc >= 0x400000) return;
  uint32_t k = (pc & 0xFFFFF) >> 1;
  if(!(ls->entryBits[k >> 3] & (1 << (k & 7)))) return;
  const MdPortFunc* f = md_port_find(pc);
  if(f == NULL) return;
  // A loop back to the entry of a stretch that is already running (the object loop
  // branches back to its own start): part of that call.
  for(int i = 0; i < ls->pendingCount; i++)
    if(ls->pending[i].f == f && ls->pending[i].sp == md->cpu.a[7]) return;
  if(ls->mode == MD_PORT_NATIVE && hold(ls, md, f)) return;
  FuncStats* st = &ls->stats[f - md_port_funcs];
  st->calls++;
  if(ls->mode == MD_PORT_VERIFY) {
    if(f->flags & MD_PORT_NATIVE_ONLY) return;
    verify(ls, md, f, st);
    return;
  }
  uint32_t ret, sp;
  exitOf(md, f, &ret, &sp);
  lowestSp = md->cpu.a[7];
  if(runC(md, f, ret, sp)) {
    ls->translated++;
  } else {
    st->declined++;
  }
}

int md_lockstep_report(const MdLockstep* ls, FILE* f) {
  unsigned long mismatches = 0;
  fprintf(f, "md port: %s, %d translated routines\n",
    ls->mode == MD_PORT_VERIFY ? "verify" : ls->mode == MD_PORT_NATIVE ? "native" : "off", md_port_func_count);
  for(int i = 0; i < md_port_func_count; i++) {
    const FuncStats* s = &ls->stats[i];
    if(ls->mode == MD_PORT_VERIFY)
      fprintf(f, "  $%06X %-24s calls %lu, matched %lu, mismatched %lu, unchecked %lu, declined %lu, %lu instructions a call\n",
        md_port_funcs[i].addr, md_port_funcs[i].name, s->calls, s->matched, s->mismatched, s->unchecked, s->declined,
        s->calls ? s->steps / s->calls : 0);
    else
      fprintf(f, "  $%06X %-24s calls %lu, declined %lu\n", md_port_funcs[i].addr, md_port_funcs[i].name,
        s->calls, s->declined);
    mismatches += s->mismatched;
  }
  if(ls->details) fputs(ls->details, f);
  return (int) mismatches;
}
