#ifndef TG_MD_PORT_PORT_H
#define TG_MD_PORT_PORT_H

// The translated routines of src/md/port, as registry.c lists them.

#include "../md.h"

// road.c: $7F90 and $7FA8, the road's 128 lines for player 1 and player 2.
void md_port_roadP1(Md* md);
void md_port_roadP2(Md* md);
// road.c, not the game's: player 1's lines for the car's exact place between two of them.
void md_port_roadBetween(Md* md);
void md_port_roadBetweenP2(Md* md);
// road.c: $8414 and $8402, the screen's lines from the road's, for player 1 and player 2.
void md_port_linesP1(Md* md);
void md_port_linesP2(Md* md);
// horizon.c: $8548 and $84E6, the sky's and the road's scroll tables, player 1 and player 2.
void md_port_scrollsP1(Md* md);
void md_port_scrollsP2(Md* md);
// stripes.c: $79D6 and $7A10, the road's stripe patterns, player 1 and player 2.
void md_port_stripesP1(Md* md);
void md_port_stripesP2(Md* md);
// scenery.c: $B04C / $B1B2 (a roadside object of the track) and $AFC2 / $B008 (one from the
// list at -$6D62), player 1 and player 2, and $B314 behind them.
void md_port_sceneryP1(Md* md);
void md_port_sceneryP2(Md* md);
void md_port_listedP1(Md* md);
void md_port_listedP2(Md* md);
// roadside.c: $977C, player 1's roadside objects, cars and signs for the frame.
void md_port_roadsideP1(Md* md);
// $A544, a car of the list (called by $977C; registered for when the original's loop runs).
void md_port_carP1(Md* md);
void md_port_carView(Md* md);       // $AEC2
void md_port_carLimits(Md* md);     // $A896
void md_port_clearCarTiles(Md* md); // $A8E8
// carcases.c: the cars' rarer cases.
void md_port_carTurned(Md* md);     // $A59C
void md_port_carSpinP1(Md* md);     // $A940
void md_port_carSpinP2(Md* md);     // $A9B2
void md_port_carFlipP1(Md* md);     // $AB02
void md_port_carFlipP2(Md* md);     // $AB52
// hud.c: $F522, the dashboard's DMA list and the minimap.
void md_port_dashboard(Md* md);
// hud.c: $F37E, the dashboard's sprites into the sprite list.
void md_port_dashboardSprites(Md* md);
// sprites.c: $6996, the sprite table's last link (and player 2's copy).
void md_port_spriteEnd(Md* md);
// sprites.c: $B85E, the sprite list closed for the frame (links, the table's DMA).
void md_port_spriteLinks(Md* md);
// weather.c: $87EA/$87FC the rain, $887C the lightning, $4430 the random numbers.
void md_port_rainP1(Md* md);
void md_port_rainP2(Md* md);
void md_port_lightning(Md* md);
void md_port_random(Md* md);
void md_port_raceRandom(Md* md);   // $445A
// effects.c: the player car's extra sprites, called from $977C.
void md_port_wheels(Md* md);    // $9AF2
void md_port_sparks(Md* md);    // $9C12
void md_port_dust(Md* md);      // $9CF0
void md_port_spray(Md* md);     // $9DEA
void md_port_flame(Md* md);     // $9ED2
// structures.c: overhead structures and tunnels.
void md_port_tunnel(Md* md);            // $9612
void md_port_lowest(Md* md);            // $B7C0
void md_port_lowestClose(Md* md);       // $B7CE
void md_port_mouthP1(Md* md);           // $C2E2
void md_port_mouthFarP2(Md* md);        // $C366
void md_port_mouthFarP1(Md* md);        // $C380
void md_port_noteStructure(Md* md);     // $C3C4
void md_port_notedStructure(Md* md);    // $C3E2
void md_port_structure(Md* md);         // $C404
// messages.c: $FF6A, the race messages' sprites.
void md_port_raceMessages(Md* md);
// frame.c: the race frame.
void md_port_raceFrame(Md* md);    // $67B6
// race_loop.c: the race loop, one stretch from each wait to the next.
void md_port_raceLoop(Md* md);     // $65EE
void md_port_raceNext(Md* md);     // $65F8
void md_port_fadeStart(Md* md);    // $6622
void md_port_fadeNext(Md* md);     // $6646
// upload.c: the frame sent to the VDP.
void md_port_upload(Md* md);       // $4A24
void md_port_dashUpload(Md* md);   // $E4A0
// interrupts.c: the vertical interrupt.
void md_port_vblank(Md* md);       // $4714
void md_port_lateVblank(Md* md);   // $49CC
// control.c: the pads.
void md_port_pads(Md* md);         // $D7A6
// car.c: the player cars.
void md_port_carLogicP2(Md* md);   // $CD76
void md_port_carLogicP1(Md* md);   // $CD84
void md_port_carEngine(Md* md);    // $CDBE
void md_port_carTimers(Md* md);    // $CDEA
void md_port_carKind(Md* md);      // $CE18
void md_port_carEdges(Md* md);     // $CE5A
void md_port_carMove(Md* md);      // $D4C6
void md_port_carRoad(Md* md);      // $D644
void md_port_carDemo(Md* md);      // $D706
void md_port_carLap(Md* md);       // $DA82
void md_port_wear(Md* md, int part); // $8BC8, $8BEA, $8C0C, $8C2E (part 0 to 3), not registered
// opponents.c
void md_port_opponents(Md* md);    // $D98A
// collisions.c: what the players' cars run into.
void md_port_roadObjects(Md* md);  // $8CBE
void md_port_collideP1(Md* md);    // $91B0
void md_port_hardHit(Md* md);      // $929A
void md_port_roomAhead(Md* md);    // $9336
void md_port_collideP2(Md* md);    // $93E4
void md_port_hitOpponents(Md* md); // $9408
void md_port_hitP2(Md* md);        // $9510
void md_port_hitP1(Md* md);        // $9520
// logic.c: the race's logic.
void md_port_gridRevs(Md* md);     // $D446
void md_port_gridStart(Md* md);    // $D492
void md_port_gridCreep(Md* md);    // $DEF6
void md_port_raceOver(Md* md);     // $DFFA
void md_port_nitro(Md* md);        // $E068
void md_port_raceClock(Md* md);    // $E146
void md_port_counters(Md* md);     // $E15A
void md_port_finishOrder(Md* md);  // $E1DE
void md_port_raceEnd(Md* md);      // $E1E2
void md_port_placings(Md* md);     // $E348
void md_port_tasks(Md* md);        // $E418
void md_port_raceLogic(Md* md);    // $DB02
// notices.c: a message to a player.
void md_port_notice(Md* md);       // $102DC
void md_port_noticeArt(Md* md);    // $10458
void md_port_carPlaces(Md* md);    // $88A2
void md_port_keepFrame(Md* md);    // $E170

#endif
