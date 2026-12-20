// Fiber context-switch test (src/fiber.c). It needs no SDL and no ROM.
//
// Built for 32-bit ARM it checks the hand-written tg_ctx_switch: that the callee-saved integer
// and floating-point registers (r4-r11, d8-d15) survive a switch, that the stack stays 8-byte
// aligned, and that many switches in a row work. tools/ci/fiber_arm32.sh runs it under QEMU.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/fiber.h"

static int failures = 0;

#define CHECK(cond) do { \
  if(!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } \
} while(0)

static int order[64];
static int orderLen = 0;

static void note(int v) {
  if(orderLen < 64) order[orderLen++] = v;
}

// 1. Two fibers resumed in turn run their steps in the expected order.
static void stepper(void* arg) {
  int id = (int) (intptr_t) arg;
  for(int i = 0; i < 3; i++) {
    note(id * 10 + i);
    tg_fiber_yield();
  }
  note(id * 10 + 9);
}

static void testInterleave(void) {
  orderLen = 0;
  TgFiber* a = tg_fiber_create(stepper, (void*) (intptr_t) 1, 64 * 1024);
  TgFiber* b = tg_fiber_create(stepper, (void*) (intptr_t) 2, 64 * 1024);
  bool ra = true, rb = true;
  int rounds = 0;
  while(ra || rb) {
    if(ra) ra = tg_fiber_resume(a);
    if(rb) rb = tg_fiber_resume(b);
    rounds++;
    CHECK(rounds < 20);
  }
  static const int want[] = {10, 20, 11, 21, 12, 22, 19, 29};
  CHECK(orderLen == 8);
  for(int i = 0; i < 8 && i < orderLen; i++) CHECK(order[i] == want[i]);
  CHECK(!tg_fiber_resume(a));  // already finished
  tg_fiber_destroy(a);
  tg_fiber_destroy(b);
}

// 2. Many live values across a switch: the compiler keeps them in callee-saved registers.
static int sumResult;
static double dsumResult;

static void manyLive(void* arg) {
  (void) arg;
  int a = 3, b = 5, c = 7, d = 11, e = 13, f = 17, g = 19, h = 23, i = 29;
  double x0 = 1.5, x1 = 2.5, x2 = 3.5, x3 = 4.5, x4 = 5.5, x5 = 6.5, x6 = 7.5, x7 = 8.5, x8 = 9.5;
  for(int k = 0; k < 1000; k++) {
    tg_fiber_yield();
    a += b; b += c; c += d; d += e; e += f; f += g; g += h; h += i; i += a;
    x0 += x1; x1 += x2; x2 += x3; x3 += x4; x4 += x5; x5 += x6; x6 += x7; x7 += x8; x8 += x0;
    a &= 0xFFFF; b &= 0xFFFF; c &= 0xFFFF; d &= 0xFFFF; e &= 0xFFFF; f &= 0xFFFF;
    g &= 0xFFFF; h &= 0xFFFF; i &= 0xFFFF;
    if(x8 > 1e6) { x0 *= 1e-6; x1 *= 1e-6; x2 *= 1e-6; x3 *= 1e-6; x4 *= 1e-6; x5 *= 1e-6; x6 *= 1e-6; x7 *= 1e-6; x8 *= 1e-6; }
  }
  sumResult = a + b + c + d + e + f + g + h + i;
  dsumResult = x0 + x1 + x2 + x3 + x4 + x5 + x6 + x7 + x8;
}

// The same computation without any switching, as the reference.
static void referenceManyLive(int* outI, double* outD) {
  int a = 3, b = 5, c = 7, d = 11, e = 13, f = 17, g = 19, h = 23, i = 29;
  double x0 = 1.5, x1 = 2.5, x2 = 3.5, x3 = 4.5, x4 = 5.5, x5 = 6.5, x6 = 7.5, x7 = 8.5, x8 = 9.5;
  for(int k = 0; k < 1000; k++) {
    a += b; b += c; c += d; d += e; e += f; f += g; g += h; h += i; i += a;
    x0 += x1; x1 += x2; x2 += x3; x3 += x4; x4 += x5; x5 += x6; x6 += x7; x7 += x8; x8 += x0;
    a &= 0xFFFF; b &= 0xFFFF; c &= 0xFFFF; d &= 0xFFFF; e &= 0xFFFF; f &= 0xFFFF;
    g &= 0xFFFF; h &= 0xFFFF; i &= 0xFFFF;
    if(x8 > 1e6) { x0 *= 1e-6; x1 *= 1e-6; x2 *= 1e-6; x3 *= 1e-6; x4 *= 1e-6; x5 *= 1e-6; x6 *= 1e-6; x7 *= 1e-6; x8 *= 1e-6; }
  }
  *outI = a + b + c + d + e + f + g + h + i;
  *outD = x0 + x1 + x2 + x3 + x4 + x5 + x6 + x7 + x8;
}

static void testManyLive(void) {
  TgFiber* f = tg_fiber_create(manyLive, NULL, 128 * 1024);
  // The resumer's own registers must survive too: keep values live around the resume loop.
  volatile double keepD = 123.456;
  int keepI = 987654;
  int n = 0;
  while(tg_fiber_resume(f)) n++;
  CHECK(n == 1000);
  CHECK(keepD == 123.456);
  CHECK(keepI == 987654);
  int refI;
  double refD;
  referenceManyLive(&refI, &refD);
  CHECK(sumResult == refI);
  CHECK(dsumResult == refD);
  tg_fiber_destroy(f);
}

// 3. 32-bit ARM only: write the callee-saved registers by hand on both sides of a switch.
#if defined(__arm__) && defined(__VFP_FP__)
static int regsOk = 0;

static void clobberer(void* arg) {
  (void) arg;
  // The fiber sets its own values in r4-r11/d8-d15 (the asm lists them as clobbered, so the
  // compiler saves the caller's copies) and checks them after a yield.
  uint32_t in = 0xA5A5A500u;
  uint32_t out[5];
  double dIn = 42.25, dOut = 0;
  __asm__ volatile(
    "mov r4, %[v]\n"
    "add r5, %[v], #1\n"
    "add r6, %[v], #2\n"
    "add r10, %[v], #3\n"
    "add r8, %[v], #4\n"
    "vmov.f64 d8, %P[d]\n"
    "vmov.f64 d12, %P[d]\n"
    "vmov.f64 d15, %P[d]\n"
    :
    : [v] "r"(in), [d] "w"(dIn)
    : "r4", "r5", "r6", "r10", "r8", "d8", "d12", "d15");
  tg_fiber_yield();
  __asm__ volatile(
    "mov %[o0], r4\n"
    "mov %[o1], r5\n"
    "mov %[o2], r6\n"
    "mov %[o3], r10\n"
    "mov %[o4], r8\n"
    "vmov.f64 %P[dres], d12\n"
    : [o0] "=r"(out[0]), [o1] "=r"(out[1]), [o2] "=r"(out[2]), [o3] "=r"(out[3]), [o4] "=r"(out[4]), [dres] "=w"(dOut));
  regsOk = out[0] == in && out[1] == in + 1 && out[2] == in + 2 && out[3] == in + 3 && out[4] == in + 4 && dOut == 42.25;
}

static void testRegisters(void) {
  TgFiber* f = tg_fiber_create(clobberer, NULL, 64 * 1024);
  CHECK(tg_fiber_resume(f));
  // The resumer scribbles over the same registers while the fiber is parked.
  uint32_t junk = 0x5A5A5A5Au;
  double dJunk = -1.0;
  __asm__ volatile(
    "mov r4, %[v]\nmov r5, %[v]\nmov r6, %[v]\nmov r10, %[v]\nmov r8, %[v]\n"
    "vmov.f64 d8, %P[d]\nvmov.f64 d12, %P[d]\nvmov.f64 d15, %P[d]\n"
    :
    : [v] "r"(junk), [d] "w"(dJunk)
    : "r4", "r5", "r6", "r10", "r8", "d8", "d12", "d15");
  CHECK(!tg_fiber_resume(f));
  CHECK(regsOk);
  tg_fiber_destroy(f);
}
#endif

// 4. The stack is 8-byte aligned inside a fiber (doubles and 64-bit values need it).
static int alignOk = 0;

static void alignCheck(void* arg) {
  (void) arg;
  volatile double d = 1.0;
  volatile uint64_t q = 2;
  alignOk = (((uintptr_t) &d) % 8 == 0) && (((uintptr_t) &q) % 8 == 0);
  tg_fiber_yield();
  alignOk = alignOk && (((uintptr_t) &d) % 8 == 0);
}

static void testAlignment(void) {
  TgFiber* f = tg_fiber_create(alignCheck, NULL, 64 * 1024);
  while(tg_fiber_resume(f)) {}
  CHECK(alignOk);
  tg_fiber_destroy(f);
}

// 5. A lot of fibers, created and destroyed, each switching many times.
static long counter;

static void counterFiber(void* arg) {
  (void) arg;
  for(int i = 0; i < 100; i++) {
    counter++;
    tg_fiber_yield();
  }
}

static void testChurn(void) {
  counter = 0;
  for(int round = 0; round < 50; round++) {
    TgFiber* f = tg_fiber_create(counterFiber, NULL, 32 * 1024);
    while(tg_fiber_resume(f)) {}
    tg_fiber_destroy(f);
  }
  CHECK(counter == 50 * 100);
}

int main(void) {
  testInterleave();
  testManyLive();
#if defined(__arm__) && defined(__VFP_FP__)
  testRegisters();
#endif
  testAlignment();
  testChurn();
  if(failures) {
    fprintf(stderr, "fiber_switch_test: %d failure(s)\n", failures);
    return 1;
  }
  printf("fiber_switch_test: ok\n");
  return 0;
}
