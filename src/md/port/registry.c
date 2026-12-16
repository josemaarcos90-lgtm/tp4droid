// The Mega Drive Top Gear 2's translated routines, in address order (see md_port.h and
// md_lockstep.h). Each entry: where it starts, its name, the C version, how it is called
// (MD_CALL_RTS: JSR/BSR to RTS; MD_CALL_SPAN: a stretch of code up to `exit`; MD_CALL_WAIT:
// one up to the next wait loop, or `exit`; MD_CALL_RTE: an interrupt handler), the registers
// its callers never read, and flags.

#include "../md_port.h"
#include "../md_race.h"
#include "port.h"

// $00B5D8..$00B634: the race's object loop (md_race.c), at the screen's own width.
static void ObjectLoop(Md* md) { md_race_objectLoop(md, 0); }

const MdPortFunc md_port_funcs[] = {
  {0x004430, "Random", md_port_random, MD_CALL_RTS, 0, 0, 0},
  {0x00445A, "RaceRandom", md_port_raceRandom, MD_CALL_RTS, 0, 0, 0},
  {0x004714, "Vblank", md_port_vblank, MD_CALL_RTE, 0, 0, 0},
  {0x0049CC, "LateVblank", md_port_lateVblank, MD_CALL_RTE, 0, 0, 0},
  {0x004A24, "Upload", md_port_upload, MD_CALL_RTS, 0, 0, 0},
  {0x0065EE, "RaceLoop", md_port_raceLoop, MD_CALL_WAIT, 0, 0, 0},
  {0x0065F8, "RaceNext", md_port_raceNext, MD_CALL_WAIT, 0, 0, 0},
  {0x006622, "FadeStart", md_port_fadeStart, MD_CALL_WAIT, 0, 0, 0},
  {0x006646, "FadeNext", md_port_fadeNext, MD_CALL_WAIT, 0x006656, 0, 0},
  {0x0067B6, "RaceFrame", md_port_raceFrame, MD_CALL_RTS, 0, 0, 0},
  {0x006996, "SpriteEnd", md_port_spriteEnd, MD_CALL_RTS, 0, 0, 0},
  {0x0079D6, "StripesP1", md_port_stripesP1, MD_CALL_RTS, 0, 0, 0},
  {0x007A10, "StripesP2", md_port_stripesP2, MD_CALL_RTS, 0, 0, 0},
  {0x007F90, "RoadP1", md_port_roadP1, MD_CALL_RTS, 0, 0, 0},
  {0x007FA8, "RoadP2", md_port_roadP2, MD_CALL_RTS, 0, 0, 0},
  {0x008402, "LinesP2", md_port_linesP2, MD_CALL_RTS, 0, 0, 0},
  {0x008414, "LinesP1", md_port_linesP1, MD_CALL_RTS, 0, 0, 0},
  {0x0084E6, "ScrollsP2", md_port_scrollsP2, MD_CALL_RTS, 0, 0, 0},
  {0x008548, "ScrollsP1", md_port_scrollsP1, MD_CALL_RTS, 0, 0, 0},
  {0x0087EA, "RainP1", md_port_rainP1, MD_CALL_RTS, 0, 0, 0},
  {0x0087FC, "RainP2", md_port_rainP2, MD_CALL_RTS, 0, 0, 0},
  {0x00887C, "Lightning", md_port_lightning, MD_CALL_RTS, 0, 0, 0},
  {0x0088A2, "CarPlaces", md_port_carPlaces, MD_CALL_RTS, 0, 0, 0},
  {0x008CBE, "RoadObjects", md_port_roadObjects, MD_CALL_RTS, 0, 0, 0},
  {0x0091B0, "CollideP1", md_port_collideP1, MD_CALL_RTS, 0, 0, 0},
  {0x00929A, "HardHit", md_port_hardHit, MD_CALL_RTS, 0, 0, 0},
  {0x009336, "RoomAhead", md_port_roomAhead, MD_CALL_RTS, 0, 0, 0},
  {0x0093E4, "CollideP2", md_port_collideP2, MD_CALL_RTS, 0, 0, 0},
  {0x009408, "HitOpponents", md_port_hitOpponents, MD_CALL_RTS, 0, 0, 0},
  {0x009510, "HitP2", md_port_hitP2, MD_CALL_RTS, 0, 0, 0},
  {0x009520, "HitP1", md_port_hitP1, MD_CALL_RTS, 0, 0, 0},
  {0x009612, "Tunnel", md_port_tunnel, MD_CALL_RTS, 0, 0, 0},
  {0x00977C, "RoadsideP1", md_port_roadsideP1, MD_CALL_RTS, 0, 0, 0},
  {0x009AF2, "Wheels", md_port_wheels, MD_CALL_RTS, 0, 0, 0},
  {0x009C12, "Sparks", md_port_sparks, MD_CALL_RTS, 0, 0, 0},
  {0x009CF0, "Dust", md_port_dust, MD_CALL_RTS, 0, 0, 0},
  {0x009DEA, "Spray", md_port_spray, MD_CALL_RTS, 0, 0, 0},
  {0x009ED2, "Flame", md_port_flame, MD_CALL_RTS, 0, 0, 0},
  {0x00A544, "CarP1", md_port_carP1, MD_CALL_RTS, 0, 0, 0},
  {0x00AFC2, "ListedP1", md_port_listedP1, MD_CALL_RTS, 0, 0, 0},
  {0x00B008, "ListedP2", md_port_listedP2, MD_CALL_RTS, 0, 0, 0},
  {0x00B04C, "SceneryP1", md_port_sceneryP1, MD_CALL_RTS, 0, 0, 0},
  {0x00B1B2, "SceneryP2", md_port_sceneryP2, MD_CALL_RTS, 0, 0, 0},
  {0x00B5D8, "ObjectLoop", ObjectLoop, MD_CALL_SPAN, 0x00B634, MD_DEAD_FLAGS, 0},
  {0x00B7C0, "Lowest", md_port_lowest, MD_CALL_RTS, 0, 0, 0},
  {0x00B85E, "SpriteLinks", md_port_spriteLinks, MD_CALL_RTS, 0, 0, 0},
  {0x00C2E2, "MouthP1", md_port_mouthP1, MD_CALL_RTS, 0, 0, 0},
  {0x00C366, "MouthFarP2", md_port_mouthFarP2, MD_CALL_RTS, 0, 0, 0},
  {0x00C380, "MouthFarP1", md_port_mouthFarP1, MD_CALL_RTS, 0, 0, 0},
  {0x00C3C4, "NoteStructure", md_port_noteStructure, MD_CALL_RTS, 0, 0, 0},
  {0x00C3E2, "NotedStructure", md_port_notedStructure, MD_CALL_RTS, 0, 0, 0},
  {0x00C404, "Structure", md_port_structure, MD_CALL_RTS, 0, 0, 0},
  {0x00CD76, "CarP2Logic", md_port_carLogicP2, MD_CALL_RTS, 0, 0, 0},
  {0x00CD84, "CarP1Logic", md_port_carLogicP1, MD_CALL_RTS, 0, 0, 0},
  {0x00CDBE, "CarEngine", md_port_carEngine, MD_CALL_RTS, 0, 0, 0},
  {0x00CDEA, "CarTimers", md_port_carTimers, MD_CALL_RTS, 0, 0, 0},
  {0x00CE18, "CarKind", md_port_carKind, MD_CALL_RTS, 0, 0, 0},
  {0x00CE5A, "CarEdges", md_port_carEdges, MD_CALL_RTS, 0, 0, 0},
  {0x00D446, "GridRevs", md_port_gridRevs, MD_CALL_RTS, 0, 0, 0},
  {0x00D492, "GridStart", md_port_gridStart, MD_CALL_RTS, 0, 0, 0},
  {0x00D4C6, "CarMove", md_port_carMove, MD_CALL_RTS, 0, 0, 0},
  {0x00D644, "CarRoad", md_port_carRoad, MD_CALL_RTS, 0, 0, 0},
  {0x00D706, "CarDemo", md_port_carDemo, MD_CALL_RTS, 0, 0, 0},
  {0x00D7A6, "Pads", md_port_pads, MD_CALL_RTS, 0, 0, 0},
  {0x00D98A, "Opponents", md_port_opponents, MD_CALL_RTS, 0, 0, 0},
  {0x00DA82, "CarLap", md_port_carLap, MD_CALL_RTS, 0, 0, 0},
  {0x00DB02, "RaceLogic", md_port_raceLogic, MD_CALL_RTS, 0, 0, 0},
  {0x00DEF6, "GridCreep", md_port_gridCreep, MD_CALL_RTS, 0, 0, 0},
  {0x00DFFA, "RaceOver", md_port_raceOver, MD_CALL_RTS, 0, 0, 0},
  {0x00E068, "Nitro", md_port_nitro, MD_CALL_RTS, 0, 0, 0},
  {0x00E146, "RaceClock", md_port_raceClock, MD_CALL_RTS, 0, 0, 0},
  {0x00E15A, "Counters", md_port_counters, MD_CALL_RTS, 0, 0, 0},
  {0x00E170, "KeepFrame", md_port_keepFrame, MD_CALL_RTS, 0, 0, 0},
  {0x00E1DE, "FinishOrder", md_port_finishOrder, MD_CALL_RTS, 0, 0, 0},
  {0x00E1E2, "RaceEnd", md_port_raceEnd, MD_CALL_RTS, 0, 0, 0},
  {0x00E348, "Placings", md_port_placings, MD_CALL_RTS, 0, 0, 0},
  {0x00E418, "Tasks", md_port_tasks, MD_CALL_RTS, 0, 0, 0},
  {0x00E4A0, "DashUpload", md_port_dashUpload, MD_CALL_RTS, 0, 0, 0},
  {0x00F37E, "DashSprites", md_port_dashboardSprites, MD_CALL_RTS, 0, 0, 0},
  {0x00F522, "Dashboard", md_port_dashboard, MD_CALL_RTS, 0, 0, 0},
  {0x00FF6A, "RaceMessages", md_port_raceMessages, MD_CALL_RTS, 0, 0, 0},
  {0x0102DC, "Notice", md_port_notice, MD_CALL_RTS, 0, 0, 0},
  {0x010458, "NoticeArt", md_port_noticeArt, MD_CALL_RTS, 0, 0, 0},
};

const int md_port_func_count = (int) (sizeof md_port_funcs / sizeof md_port_funcs[0]);

// The race's wait for the vertical interrupt to send the picture ($65EE's loop and the ones
// before and after it: tst.b -$5fe4(a3) / bne): time the game has to spare, not work.
const uint32_t md_port_idle[][2] = {
  {0x0065C2, 0x0065C8}, {0x0065F2, 0x0065F8}, {0x00661C, 0x006622}, {0x006640, 0x006646},
};
const int md_port_idle_count = (int) (sizeof md_port_idle / sizeof md_port_idle[0]);

// The original sends a new picture every third vertical interrupt (a few at the second or
// the fourth). The ones in between, with no picture ready, do the rest: the fades' colours,
// the dashboard and the lights ($4714). With a picture at every interrupt the race would
// stay black and never end.
const int md_port_pace = 3;
