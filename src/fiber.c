// Fibers: Windows fibers, or ucontext elsewhere.

#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 600  // newer macOS SDKs declare the ucontext functions only with it
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "fiber.h"

#ifdef _WIN32
#include <windows.h>

struct TgFiber {
  void* handle;
  void* caller;
  TgFiberFn* fn;
  void* arg;
  bool done;
};

static TgFiber* g_current;

static VOID CALLBACK entry(LPVOID p) {
  TgFiber* f = p;
  f->fn(f->arg);
  f->done = true;
  SwitchToFiber(f->caller);
}

TgFiber* tg_fiber_create(TgFiberFn* fn, void* arg, size_t stack_size) {
  TgFiber* f = calloc(1, sizeof *f);
  f->fn = fn;
  f->arg = arg;
  f->handle = CreateFiber(stack_size, entry, f);
  return f;
}

void tg_fiber_destroy(TgFiber* f) {
  DeleteFiber(f->handle);
  free(f);
}

bool tg_fiber_resume(TgFiber* f) {
  if(f->done) return false;
  // The caller is the fiber that's running: another one of ours, or the thread itself
  // (made a fiber the first time).
  static void* thread_fiber;
  if(g_current == NULL && thread_fiber == NULL) thread_fiber = ConvertThreadToFiber(NULL);
  TgFiber* prev = g_current;
  f->caller = prev != NULL ? prev->handle : thread_fiber;
  g_current = f;
  SwitchToFiber(f->handle);
  g_current = prev;
  return !f->done;
}

void tg_fiber_yield(void) { SwitchToFiber(g_current->caller); }

#elif ((defined(__ANDROID__) || defined(__APPLE__)) && defined(__aarch64__)) || \
      (defined(__ANDROID__) && defined(__arm__))
// Android's C library has no ucontext functions (and iOS forbids them, while macOS has
// deprecated them): a small AArch64 context switch instead. Apple's assembler wants a
// leading underscore on C names and has no .type/.size; x18 is left alone (Apple reserves it).
// tg_ctx_switch saves the callee-saved registers (x19-x30, d8-d15) on the current stack,
// stores that stack pointer in *save, then switches to the stack `to` and restores them.
//
// 32-bit ARM (armeabi-v7a, for Android TV boxes with a 32-bit system) has its own version of
// the same switch below: it saves r4-r11, lr and d8-d15 (the AAPCS callee-saved registers).

#ifdef __APPLE__
#define TG_SYM(n) "_" #n
#define TG_FUNC(n) ".global _" #n "\n_" #n ":\n"
#define TG_END(n) ""
#else
#define TG_SYM(n) #n
#define TG_FUNC(n) ".global " #n "\n.type " #n ", %function\n" #n ":\n"
#define TG_END(n) ".size " #n ", .-" #n "\n"
#endif

void tg_ctx_switch(void** save, void* to);
#if defined(__arm__)
// 32-bit ARM. The frame is 104 bytes, from the lowest address up: d8-d15 (64 bytes), one
// padding word (keeps sp 8-byte aligned, as the AAPCS wants at every call), r4-r11 (32 bytes),
// lr. The code is forced into ARM state with .arm (the NDK builds the rest in Thumb): the
// linker adds the interworking for the calls in and out, and the final `pop {..., pc}` goes to
// the saved lr, whose low bit is 0 for tg_ctx_start (ARM) and whatever the caller's `bl`/`blx`
// stored for any other return (so Thumb callers come back in Thumb).
__asm__(
  ".text\n"
  ".arm\n"
  ".p2align 2\n"
  TG_FUNC(tg_ctx_switch)
  "  push {r4-r11, lr}\n"
  "  sub sp, sp, #4\n"
  "  vpush {d8-d15}\n"
  "  str sp, [r0]\n"
  "  mov sp, r1\n"
  "  vpop {d8-d15}\n"
  "  add sp, sp, #4\n"
  "  pop {r4-r11, pc}\n"
  TG_END(tg_ctx_switch)
  // A new fiber's first switch 'returns' here with the fiber in r4.
  ".p2align 2\n"
  TG_FUNC(tg_ctx_start)
  "  mov r0, r4\n"
  "  bl " TG_SYM(tg_fiber_run) "\n"
  "  bkpt #0\n"
  TG_END(tg_ctx_start)
#ifdef __thumb__
  ".thumb\n"
#endif
  );
#else
__asm__(
  ".text\n"
  ".p2align 2\n"
  TG_FUNC(tg_ctx_switch)
  "  sub sp, sp, #176\n"
  "  stp x19, x20, [sp, #0]\n"
  "  stp x21, x22, [sp, #16]\n"
  "  stp x23, x24, [sp, #32]\n"
  "  stp x25, x26, [sp, #48]\n"
  "  stp x27, x28, [sp, #64]\n"
  "  stp x29, x30, [sp, #80]\n"
  "  stp d8, d9, [sp, #96]\n"
  "  stp d10, d11, [sp, #112]\n"
  "  stp d12, d13, [sp, #128]\n"
  "  stp d14, d15, [sp, #144]\n"
  "  mov x9, sp\n"
  "  str x9, [x0]\n"
  "  mov sp, x1\n"
  "  ldp x19, x20, [sp, #0]\n"
  "  ldp x21, x22, [sp, #16]\n"
  "  ldp x23, x24, [sp, #32]\n"
  "  ldp x25, x26, [sp, #48]\n"
  "  ldp x27, x28, [sp, #64]\n"
  "  ldp x29, x30, [sp, #80]\n"
  "  ldp d8, d9, [sp, #96]\n"
  "  ldp d10, d11, [sp, #112]\n"
  "  ldp d12, d13, [sp, #128]\n"
  "  ldp d14, d15, [sp, #144]\n"
  "  add sp, sp, #176\n"
  "  ret\n"
  TG_END(tg_ctx_switch)
  // A new fiber's first switch 'returns' here with the fiber in x19.
  ".p2align 2\n"
  TG_FUNC(tg_ctx_start)
  "  mov x0, x19\n"
  "  bl " TG_SYM(tg_fiber_run) "\n"
  "  brk #0\n"
  TG_END(tg_ctx_start));
#endif
void tg_ctx_start(void);

struct TgFiber {
  void* sp;
  void* caller_sp;
  void* stack;
  TgFiberFn* fn;
  void* arg;
  bool done;
};

static TgFiber* g_current;

void tg_fiber_run(TgFiber* f);
void tg_fiber_run(TgFiber* f) {
  f->fn(f->arg);
  f->done = true;
  for(;;) tg_ctx_switch(&f->sp, f->caller_sp);
}

TgFiber* tg_fiber_create(TgFiberFn* fn, void* arg, size_t stack_size) {
  TgFiber* f = calloc(1, sizeof *f);
  f->fn = fn;
  f->arg = arg;
  f->stack = malloc(stack_size);
  uintptr_t top = ((uintptr_t) f->stack + stack_size) & ~(uintptr_t) 15;
#if defined(__arm__)
  // The initial frame, as tg_ctx_switch would have saved it: r4 = fiber, lr = start.
  // 26 words of 4 bytes: d8-d15 (0-15), padding (16), r4-r11 (17-24), lr (25).
  void** frame = (void**) (top - 104);
  for(int i = 0; i < 26; i++) frame[i] = NULL;
  frame[17] = f;                    // r4
  frame[25] = (void*) tg_ctx_start; // lr
#else
  // The initial frame, as tg_ctx_switch would have saved it: x19 = fiber, x30 = start.
  void** frame = (void**) (top - 176);
  for(int i = 0; i < 22; i++) frame[i] = NULL;
  frame[0] = f;                     // x19
  frame[11] = (void*) tg_ctx_start; // x30
#endif
  f->sp = frame;
  return f;
}

void tg_fiber_destroy(TgFiber* f) {
  free(f->stack);
  free(f);
}

bool tg_fiber_resume(TgFiber* f) {
  if(f->done) return false;
  TgFiber* prev = g_current;
  g_current = f;
  tg_ctx_switch(&f->caller_sp, f->sp);
  g_current = prev;
  return !f->done;
}

void tg_fiber_yield(void) {
  TgFiber* f = g_current;
  tg_ctx_switch(&f->sp, f->caller_sp);
}

#else
#include <ucontext.h>

struct TgFiber {
  ucontext_t ctx, caller;
  void* stack;
  TgFiberFn* fn;
  void* arg;
  bool done;
};

static TgFiber* g_current;

static void entry(void) {
  TgFiber* f = g_current;
  f->fn(f->arg);
  f->done = true;
}

TgFiber* tg_fiber_create(TgFiberFn* fn, void* arg, size_t stack_size) {
  TgFiber* f = calloc(1, sizeof *f);
  f->fn = fn;
  f->arg = arg;
  f->stack = malloc(stack_size);
  getcontext(&f->ctx);
  f->ctx.uc_stack.ss_sp = f->stack;
  f->ctx.uc_stack.ss_size = stack_size;
  f->ctx.uc_link = &f->caller;
  makecontext(&f->ctx, entry, 0);
  return f;
}

void tg_fiber_destroy(TgFiber* f) {
  free(f->stack);
  free(f);
}

bool tg_fiber_resume(TgFiber* f) {
  if(f->done) return false;
  TgFiber* prev = g_current;
  g_current = f;
  swapcontext(&f->caller, &f->ctx);
  g_current = prev;
  return !f->done;
}

void tg_fiber_yield(void) {
  TgFiber* f = g_current;
  swapcontext(&f->ctx, &f->caller);
}
#endif

bool tg_fiber_active(void) { return g_current != NULL; }
