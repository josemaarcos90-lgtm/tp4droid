// Rear warning (an enhancement, in all four games): the games have no mirror, so a car closing
// in from behind shows as an arrow beside the player's car, on the side it comes up on. The
// arrow starts small, grows as the car gets nearer, shrinks if the player pulls away, and
// blinks while the car is about to overtake.
//
// Which car: the nearest behind, within kRearRange track units, that has been gaining. Gaining
// is measured, not guessed from speeds: each car's distance behind is followed by its id from
// one race update to the next, so a car just overtaken, which falls back, shows nothing. A car
// that has gained is followed until it passes or falls out of range, gaining or not.
#pragma once

#include <stdbool.h>
#include <math.h>

enum {
  kRearRange = 1500,
  kRearClose = 300,       // blinks from here (about ten car lengths): it is about to overtake...
  kRearCloseEnd = 380,    // ...until here, so it doesn't flicker on and off at the edge
  kRearBlinkMs = 400,     // two and a half blinks a second
  kRearBlinkOffMs = 160,  // a blink starts by going dim: a fast car is close for a moment only
};

// The cars, in Top Gear's track units: each car's id, distance round the lap and sideways
// position, the lap's length, and each player's car (-1: not racing now).
typedef struct { int n, len, me[2]; int id[32], pos[32], side[32]; } RearCars;

typedef struct {
  int dist[32];     // each car's distance behind at the last update, -1: none
  float gain[32];   // how fast it has been closing, track units per update
  bool follow[32];  // it has gained on the player since it came into range
  float level;      // shown: 0 (far, or nothing) to 1 (touching), eased
  int side;         // -1 left, 1 right, 0 right behind
  int nearest;      // the followed car's distance, -1: none
  bool close;
  bool blinking;    // a blink is under way: it runs to its end, close or not
  float blinkMs;    // how far into it
} RearWatch;

static inline void rear_clear(RearWatch* s) {
  for(int id = 0; id < 32; id++) {
    s->dist[id] = -1;
    s->gain[id] = 0;
    s->follow[id] = false;
  }
  s->nearest = -1;
}

// After a race update: c NULL, or player p not racing, clears it.
static inline void rear_update(RearWatch* s, const RearCars* c, int p) {
  if(c == NULL || c->me[p] < 0) {
    rear_clear(s);
    return;
  }
  int me = c->me[p], pos = c->pos[me], len = c->len;
  int best = kRearRange, bestSide = 0;
  for(int k = 0; k < c->n; k++) {
    if(k == me) continue;
    int id = c->id[k] & 0x1F;
    int d = ((pos - c->pos[k]) % len + len) % len;
    if(d <= 0 || d > len / 2) {
      s->dist[id] = -1;
      s->gain[id] = 0;
      s->follow[id] = false;
      continue;
    }
    if(s->dist[id] < 0) s->dist[id] = d;
    else if(d != s->dist[id]) {  // a race update moved it (or the player)
      int step = s->dist[id] - d;
      // Averaged over many updates: a car only a little faster (a rival closing by one or
      // two units an update, which is how they usually catch up) still counts.
      if(step > -400 && step < 400) s->gain[id] += ((float) step - s->gain[id]) * 0.15f;
      s->dist[id] = d;
    }
    if(d >= kRearRange) s->follow[id] = false;
    else if(s->gain[id] > 1.0f) s->follow[id] = true;
    if(s->follow[id] && d < best) {
      best = d;
      bestSide = c->side[k] - c->side[me];
    }
  }
  s->nearest = best < kRearRange ? best : -1;
  if(s->nearest >= 0) s->side = bestSide > 1500 ? 1 : bestSide < -1500 ? -1 : 0;
}

// Moves what is shown towards it, by the time gone by (the same at any frame rate).
static inline void rear_ease(RearWatch* s, float ms) {
  float want = s->nearest >= 0 ? 1.0f - (float) s->nearest / kRearRange : 0;
  s->level += (want - s->level) * (1.0f - powf(want > s->level ? 0.7f : 0.9f, ms * 60 / 1000));
  if(s->level < 0.01f) s->level = 0;
  bool close = s->nearest >= 0 && s->nearest <= (s->close ? kRearCloseEnd : kRearClose);
  s->close = close;
  if(s->blinking) {
    s->blinkMs += ms;
    if(s->blinkMs >= kRearBlinkMs) {
      s->blinkMs = fmodf(s->blinkMs, kRearBlinkMs);
      s->blinking = close;
    }
  } else if(close) {
    s->blinking = true;
    s->blinkMs = 0;
  }
}

// The arrow's size, times its usual one, and how solid it is.
static inline float rear_size(const RearWatch* s) { return 0.6f + 1.1f * s->level * sqrtf(s->level); }
static inline float rear_alpha(const RearWatch* s) {
  if(s->blinking && s->blinkMs < kRearBlinkOffMs) return 0.15f;
  float a = 0.4f + s->level;
  return a > 1 ? 1 : a;
}
