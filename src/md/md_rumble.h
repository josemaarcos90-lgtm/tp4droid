#ifndef TG_MD_RUMBLE_H
#define TG_MD_RUMBLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Controller rumble for the Mega Drive Top Gear 2 (an enhancement), read from the game's memory
// once a frame: nothing in the game changes, and it works whether the 68000 code or the C
// routines run the race.
//
// Each player's car has a block at $FF18CA / $FF1D22: its speed at +$E, whether it stands
// against something at +$9E, a knock with another car at +$B6, and the time left of a nitro
// (+$BA) or of a burst picked up (+$2EA). Any hit takes at least a quarter of the speed at
// once, which nothing else does (the brakes and a spin take it little by little).
//
// The tyres skid when they squeal ($D60C..): turned hard (+$10, $20 or more) against the way the
// car moves across the road (+$4, a pixel or more at once). Not past the finish line (+$1A),
// where the car goes on alone.
//
// race: the race's code ran in this frame. player: 0 or 1. *hit: the frame of a knock (one for
// a car that goes on leaning on something); *burning: its nitro burns; *skidding: its tyres skid.
static inline void md_race_rumble(const uint8_t* ram, bool race, int player, uint8_t* hit, uint8_t* burning, uint8_t* skidding) {
  static int speeds[2], quiet[2], idle[2] = {8, 8}, skids[2];
  static int32_t across[2];
  static bool touching[2];
  *hit = *burning = *skidding = 0;
#define MD_W(a) (ram[a] << 8 | ram[(a) + 1])
  // The race's code doesn't show in every frame without smooth motion: over after 8 without it.
  if(race) idle[player] = 0;
  else if(idle[player] < 8) idle[player]++;
  // Not in the attract demo ($FF183A), paused ($FF2332), or for a second player who isn't there ($FF189E).
  if(ram == NULL || idle[player] == 8 || MD_W(0x183A) != 0 || (player == 1 && MD_W(0x189E) == 0)) {
    speeds[player] = quiet[player] = skids[player] = 0;
    touching[player] = false;
    return;
  }
  if(MD_W(0x2332) != 0) return;
  int car = player == 1 ? 0x1D22 : 0x18CA;
  int speed = MD_W(car + 0x0E), was = speeds[player];
  bool touch = MD_W(car + 0x9E) != 0 || MD_W(car + 0xB6) != 0;
  bool lost = speed > 0 && was >= 0x200 && was < 0x8000 && was - speed > was / 6;
  bool knock = lost || (touch && !touching[player] && was >= 0x100);
  if(knock && quiet[player] == 0) *hit = 1;
  if(knock) quiet[player] = 10;
  else if(quiet[player] > 0) quiet[player]--;
  speeds[player] = speed;
  touching[player] = touch;
  *burning = MD_W(car + 0xBA) != 0 || MD_W(car + 0x2EA) != 0;
  int32_t at = (int32_t) ((uint32_t) MD_W(car + 4) << 16 | MD_W(car + 6));
  int64_t moved = (int64_t) at - across[player];
  int turn = (int16_t) MD_W(car + 0x10);
  across[player] = at;
  bool skid = (turn >= 0x20 && moved <= -0x10000) || (turn <= -0x20 && moved >= 0x10000);
  // Without smooth motion the car may take two frames or more to move again.
  if(skid) skids[player] = 4;
  else if(skids[player] > 0) skids[player]--;
  *skidding = skids[player] > 0 && MD_W(car + 0x1A) == 0;
#undef MD_W
}

#endif
