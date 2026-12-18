// The rear warning's rule (rear_warning.h), on made-up cars: the arrow grows as a car closes
// in, shrinks (and stays) when the player pulls away, blinks only when the car is about to overtake,
// and behaves the same at 60 and 120 pictures a second.

#include <stdio.h>
#include <stdlib.h>

#include "rear_warning.h"

static int fails;
#define CHECK(c) do { if(!(c)) { printf("line %d: %s\n", __LINE__, #c); fails++; } } while(0)

static RearWatch w;
static const int kLap = 60000;

// One race update with a car (id 3) d behind the player (negative: ahead), then the time.
static void at(int d, float ms) {
  RearCars c = {.n = 2, .len = kLap, .me = {0, -1}, .id = {0, 3}, .pos = {30000, 30000 - d}, .side = {0, 4000}};
  rear_update(&w, &c, 0);
  rear_ease(&w, ms);
}
static void clear(void) { w = (RearWatch) {.nearest = -1}; rear_clear(&w); }
static void go(int from, int to, int step, float ms) {
  for(int d = from; step < 0 ? d > to : d < to; d += step) at(d, ms);
}

int main(void) {
  const float f = 1000.0f / 60;
  // Nothing before a race, and nothing for a car that only falls back.
  clear();
  rear_ease(&w, f);
  CHECK(w.level == 0);
  go(50, 1600, 6, f);
  CHECK(w.level == 0 && !w.close);

  // Closing in: it grows all the way, on the car's side, and does not blink until close.
  clear();
  float last = 0;
  bool early = false, shrank = false;
  for(int d = 1700; d > 40; d -= 5) {
    at(d, f);
    if(w.level > 0 && rear_size(&w) < last - 0.001f) shrank = true;
    if(w.level > 0) last = rear_size(&w);
    if(d > kRearClose && w.close) early = true;
  }
  CHECK(!early && !shrank && w.close && w.side == 1);
  CHECK(last > 1.6f && last <= 1.7f);

  // Pulling away: it stays, shrinks, and stops blinking; out of range it goes.
  go(40, 1000, 5, f);
  CHECK(w.nearest > 900 && !w.close && w.level > 0.25f && rear_size(&w) < 1.0f);
  go(1000, 2200, 5, f);
  CHECK(w.nearest == -1 && w.level == 0);

  // A fast car still some way off does not blink.
  clear();
  go(1400, 330, -45, f);
  CHECK(w.level > 0 && !w.close);

  // A fast car that is close only for a moment still blinks, once.
  clear();
  int once = 0;
  bool wasDim = false;
  for(int d = 900; d > -1500; d -= 40) {
    at(d, f);
    bool dimNow = w.level > 0 && rear_alpha(&w) < 0.2f;
    once += dimNow && !wasDim;
    wasDim = dimNow;
  }
  CHECK(once == 1);

  // At the edge it does not flicker: 290 to 340 and back stays close.
  clear();
  go(500, 290, -5, f);
  CHECK(w.close);
  int flips = 0;
  for(int i = 0; i < 300; i++) {
    bool was = w.close;
    at(290 + (i % 20 < 10 ? i % 20 * 5 : (20 - i % 20) * 5), f);
    flips += was != w.close;
  }
  CHECK(flips == 0);

  // Overtaken: the arrow goes.
  for(int i = 0; i < 90; i++) at(-20 - i, f);
  CHECK(w.nearest == -1 && w.level == 0);

  // The blink, by time: no more than three a second, the same at 60 and 120 a second.
  int blinks[2];
  float level[2];
  for(int k = 0; k < 2; k++) {
    float ms = f / (k + 1);
    clear();
    go(400, 60, -5, f);
    blinks[k] = 0;
    bool dim = false;
    for(int i = 0; i < 240 * (k + 1); i++) {
      at(60, ms);
      bool now = rear_alpha(&w) < 0.2f;
      blinks[k] += now && !dim;
      dim = now;
    }
    clear();
    go(400, 300, -5, f);
    for(int i = 0; i < 6 * (k + 1); i++) rear_ease(&w, ms);
    level[k] = w.level;
  }
  CHECK(abs(blinks[0] - blinks[1]) <= 1 && blinks[0] >= 8 && blinks[0] <= 12);
  CHECK(fabsf(level[0] - level[1]) < 0.005f);

  printf("blinks in four seconds: %d at 60, %d at 120\n", blinks[0], blinks[1]);
  printf(fails ? "%d failed\n" : "ok\n", fails);
  return fails != 0;
}
