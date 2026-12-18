#ifndef TG_PORT_H
#define TG_PORT_H

#include <stdbool.h>
#include <stdint.h>

// Interface for routines translated from the ROM to C.
//
// While the port is incomplete, translated routines are called from emulated code: when
// the emulated CPU reaches a routine's entry point, the C version runs instead (or, when
// checking, alongside it; see lockstep.h). So a routine sees the CPU registers it was
// called with and must leave them as the original would. As callers are translated too,
// these register-level signatures turn into ordinary C parameters and return values.

// CPU registers as a translated routine sees them. Flags other than N/V/Z/C are fixed by
// the routine's entry requirements (TgPortFunc.mx) and must be left unchanged.
typedef struct TgRegs {
  uint16_t a, x, y;
  uint16_t d;   // direct page
  uint8_t db;   // data bank
  bool n, v, z, c;
} TgRegs;

typedef void TgPortFn(TgRegs* r);

// Called by a translated routine, before it changes anything, when the original would
// never return (a deliberate hang): the call then runs emulated instead.
void tg_port_decline(void);
bool tg_port_take_declined(void);

// Runs original code from a translated routine: a JSR to target in the routine's bank,
// returning to ret (the address after the original's JSR), with the registers in r and
// the given M/X widths (TG_MX_*). r holds the registers it returns with. Translated
// routines reached inside run emulated too.
void tg_call_jsr(TgRegs* r, uint16_t target, uint16_t ret, uint8_t mx);
// The same for original code reached by a JMP that comes back by jumping to stop.
void tg_call_jmp(TgRegs* r, uint16_t target, uint16_t stop, uint8_t mx);
// Pushes a word on the machine's stack as PHA/PHX would (for original code that reads it
// with stack-relative addressing), and pulls it back off.
void tg_push16(uint16_t v);
uint16_t tg_pull16(void);
void tg_push8(uint8_t v);
uint8_t tg_pull8(void);
// The same for a JSL to bank:address from the routine's bank.
void tg_call_jsl(TgRegs* r, uint32_t target, uint16_t ret, uint8_t mx);
// CLI: lets IRQs in.
void tg_cpu_cli(void);
// SEI: keeps them out.
void tg_cpu_sei(void);
// For a TG_CALL_NONE routine that does end: the original code it jumps to when it
// returns (a JML out of the routine).
void tg_port_leave(uint32_t adr);
bool tg_port_take_leave(uint32_t* adr);
// Sets the CPU's program bank, returning the old one: C code calling a translated routine
// from another bank directly sets it first, as that routine's tg_call_* are in its bank.
uint8_t tg_port_set_bank(uint8_t bank);
bool tg_port_in_emulated_call(void);
// Lowest stack pointer reached in original code run from C since the last call.
uint16_t tg_port_take_min_sp(void);

enum {
  TG_CALL_JSR = 0,  // returns with RTS
  TG_CALL_JSL = 1,  // returns with RTL
  TG_CALL_NONE = 2, // reached by a jump or a return, and never returns
  TG_CALL_RTI = 3,  // an interrupt handler: returns with RTI (native mode only)
};

// Entry width requirements: the routine only runs translated when M/X match.
enum {
  TG_MX_ANY = 0,
  TG_MX_16 = 1,     // M=0, X=0 (16-bit A and index)
  TG_MX_8 = 2,      // M=1, X=1
  TG_MX_A8_I16 = 3, // M=1, X=0
  TG_MX_I16 = 4,    // X=0, M either
};

// Registers the callers never read after the routine returns. They aren't compared, and in
// verify mode they're overwritten with junk after each call, so the recording tests prove
// nothing reads them.
enum {
  TG_DEAD_A = 1,
  TG_DEAD_X = 2,
  TG_DEAD_Y = 4,
  TG_DEAD_FLAGS = 8,  // N, V, Z and C
  TG_DEAD_AXY_FLAGS = 15,
  TG_DEAD_NVZ = 16,   // N, V and Z only: callers test the carry
};

typedef struct TgPortFunc {
  uint32_t addr;     // entry point, bank:address
  const char* name;  // as in disasm/symbols.txt
  TgPortFn* fn;
  uint8_t call;      // TG_CALL_*
  uint8_t mx;        // TG_MX_*: widths required on entry
  uint8_t mx_out;    // TG_MX_*: widths on return (TG_MX_ANY: as on entry)
  uint8_t dead;      // TG_DEAD_*
  uint16_t bus_noise; // a low-RAM byte the original fills from open bus, where HDMA can leave
                      // a byte mid-instruction; not compared (0: none)
  uint8_t flags;     // TG_WAITS, TG_TIMED
} TgPortFunc;

// The routine waits for interrupts (tg_port_wait). It runs on its own stack, as a fiber,
// and only in native mode: the per-call check can't follow a call across frames.
// TG_TIMED: the original code that calls it relies on how long it takes (the menu fade
// routines: a screen queued for the next NMI goes out before the fade's first step). The C code
// that calls it allows for that; the reference run of tools/shift_compare.py, where the
// callers run emulated, runs it emulated too.
// TG_NATIVE: runs only in native mode (verify mode runs the original): code whose effect
// can't be compared call by call, like an interrupt handler.
enum { TG_WAITS = 1, TG_TIMED = 2, TG_NATIVE = 4 };

// Inside a routine marked TG_WAITS: lets the machine run until the next interrupt has
// been handled. Use in place of the original's spin loops, checking the condition after
// each return, as the original did between interrupts.
void tg_port_wait(void);
// For the next frames, DMAs in vertical blank take a quarter of their time (lakesnes/dma.c).
void tg_port_quick_dma(uint8_t frames);
// The machine is on the line of its H and V timer interrupt ($4207-$420A), past the dot where
// that fires: a WAI for it now would last until the next interrupt of another kind.
bool tg_port_line_irq_passed(void);

// Where the machine has to be for a waiting routine to carry on: after tg_port_wait, back
// where it waited, with the CPU idling (WAI) until then; after a call to original code
// (tg_call_*, which from a waiting routine runs on the machine itself, so it may take
// frames), at the call's return.
typedef struct TgResumePoint {
  uint16_t pc, sp;
  uint8_t k;
  bool idle;
} TgResumePoint;
const TgResumePoint* tg_port_resume_point(void);
// Where tg_port_wait and calls from a fiber note their resume point (each fiber has its
// own, so two can wait at once: the menus' two players' threads). NULL: the default.
void tg_port_use_resume_point(TgResumePoint* rp);

// The translated routines of the game being run, in address order: Top Gear's
// (registry.c) unless tg_port_select_game picked another.
extern const TgPortFunc* tg_port_funcs;
extern int tg_port_func_count;
const TgPortFunc* tg_port_find(uint32_t addr);
// game: a TgGameId (rom.h).
void tg_port_select_game(int game);
// Top Gear 2's routines (src/port2/registry.c).
extern const TgPortFunc tg2_port_funcs[];
extern const int tg2_port_func_count;
extern const TgPortFunc tg3_port_funcs[];  // Top Gear 3000 (src/port3)
extern const int tg3_port_func_count;

// 128 KiB of work RAM, $7E:0000-$7F:FFFF. Low RAM ($0000-$1FFF in banks $00-$3F) is its
// first 8 KiB.
extern uint8_t* g_ram;

static inline uint16_t ram16(uint32_t adr) { return (uint16_t) (g_ram[adr] | g_ram[adr + 1] << 8); }
static inline void ram16_set(uint32_t adr, uint16_t v) { g_ram[adr] = (uint8_t) v; g_ram[adr + 1] = (uint8_t) (v >> 8); }

// Any address on the CPU bus: ROM, RAM, PPU and CPU registers. Use for hardware
// registers; ROM tables are cheaper through tg_rom.
// What a read from an address nothing answers gives: the last byte on the bus.
void tg_bus_set_open(uint8_t v);
uint8_t tg_bus_read8(uint32_t adr);
// The APU ports, $2140-$2143 (in verify mode, what the original read).
uint8_t tg_apu_read8(uint32_t adr);
void tg_port_set_apu_replay(int (*fn)(void* ctx, uint32_t adr), void* ctx);
void tg_bus_write8(uint32_t adr, uint8_t val);
static inline void tg_bus_write16(uint32_t adr, uint16_t v) { tg_bus_write8(adr, (uint8_t) v); tg_bus_write8(adr + 1, (uint8_t) (v >> 8)); }

// Reads ROM and RAM directly and anything else through the bus.
uint8_t tg_read8(uint32_t adr);
static inline uint16_t tg_read16(uint32_t adr) {
  return (uint16_t) (tg_read8(adr) | tg_read8((adr & 0xff0000) | (uint16_t) (adr + 1)) << 8);
}

// ROM bytes at a LoROM bank:address.
const uint8_t* tg_rom(uint32_t adr);
static inline uint16_t rom16(uint32_t adr) { const uint8_t* p = tg_rom(adr); return (uint16_t) (p[0] | p[1] << 8); }

// Video frames per race update when the race loop runs in C (program.c). The original
// takes 3 when it keeps up and more when it doesn't (slowdown); the C loop always takes
// this many. 2 is the most the loop allows: it's what the original would do with no CPU
// time, which is how the comparison tests run it.
extern int tg_port_race_frames;

// Smooth motion (an enhancement) runs three race updates where the original runs one.
// Changes the original makes once per update, whatever its length, go through this so
// they keep the original's pace: it returns a third of a signed step, keeping the
// remainder in *carry for the next update. Without smooth motion it returns the step.
static inline uint16_t tg_port_smooth_step(int16_t* carry, uint16_t step) {
  if(tg_port_race_frames != 1) return step;
  int32_t total = (int32_t) (int16_t) step + *carry;
  int32_t third = total / 3;
  *carry = (int16_t) (total - third * 3);
  return (uint16_t) third;
}

// Counts the race's top-of-frame interrupts (RaceIrqTop): changes every frame of a race.
extern uint32_t tg_port_race_irqs;
// Top Gear 2 and 3000: counts of each player's knocks and nitro bursts, and of the car's updates
// with its tyres skidding, for controller rumble.
extern uint32_t tg2_rumble_bump[2], tg2_rumble_nitro[2], tg2_rumble_skid[2];
// Top Gear 3000's sprite lists, $1576 on: two of $220 bytes for each half of the screen.
#define TG3_LISTS 0x880
// Counts of the player cars' race updates (Top Gear 2 and 3000): the frontend sees a race
// going on when they move (modern controls).
// Top Gear 2 with the Mega Drive game's music (an enhancement, src/md/md_music.h): the
// Mega Drive song that goes with what this game is playing (0: none), set where the menus
// and the race start their music, and whether the race is paused.
extern int tg2_md_song;
extern bool tg2_md_paused;
extern uint32_t tg2_drive_updates, tg2_drive_updates2, tg3_drive_updates, tg3_drive_updates2;  // updates2: player 2's car (a two-player race)
// Top Gear: each player's knocks (a car, a roadside object), counted where the game sets
// the "bumped" flag. The flag itself can't be watched: the sound code clears it again,
// sometimes within the same frame.
extern uint32_t tg_rumble_bump[2];
// Full-screen 1-player view and widescreen (sprites.c, LakeSnes ppu_full.c), enhancements:
// when either is on, the sprite builder records each OAM entry's ground line in
// tg_port_obj_grounds (widescreen: and keeps sprites out to the wider edges), and
// RaceIrqTop sets tg_port_race_frame (PPU_RACE_FRAME, PPU_FULL_VIEW in 1-player races) for
// the PPU to redraw the next frame (tg_game_set_full_view and tg_game_set_wide connect
// them).
// Top Gear's title (an enhancement, off for the comparison tests): START at any point of
// "KEMCO PRESENTS", the logo or the wait goes straight to the main menu (menu_flow.c).
extern bool tg_port_quick_title;
// Each player's analog controls (game.h, TG_STEER_MASK): steering 1-255 of 256, accelerator
// and brake 1-63 of 64; 0 is all the way.
extern uint8_t tg_port_steer_level[2], tg_port_gas_level[2], tg_port_brake_level[2];
void tg_port_menu_reset(void);  // after a reset of the machine
// Championship checkpoints (an enhancement, Top Gear): the menus' state ($1F00-$1FFF:
// names, cars, gears, controls, skill level, countries open, course, points and records)
// is copied out after each race's results (tg_port_checkpoint_new set), and when
// tg_port_resume is set at power-on, copied back in place of the title and menus.
// Top Gear 2 keeps the season in the block at $1CD7 (the copy its own records go to at
// $7E:FE00): names, cars, money, country, race, points and records. Its checkpoint is that
// block after each race's standings. Top Gear 3000's menus run as the original code, so its
// checkpoint is the whole machine (a saved state, made by the frontend) when the shop opens
// before each race (tg_port_checkpoint_new set, the buffer unused).
#define TG_CHECKPOINT_SIZE 0x100
#define TG2_CHECKPOINT_SIZE 0x11C
#define TG_CHECKPOINT_MAX 0x11C
extern uint8_t tg_port_checkpoint[TG_CHECKPOINT_MAX];
extern bool tg_port_checkpoint_new, tg_port_resume;
// The title and its menus came up: whatever championship was under way is behind, so the next
// checkpoint belongs to another one (the frontend keeps several, each in its slot).
extern bool tg_port_checkpoint_fresh;
extern bool tg_port_raced;  // Top Gear 3000: a race has run (set by it, cleared by the frontend)
extern bool tg_port_checkpoint_over;  // the championship has ended: its checkpoint is no use now
extern bool tg_port_full_view;
extern bool tg_port_smooth_hills;  // Top Gear 2 / 3000: the 1-player race's hills move the horizon gently
extern bool tg_port_net;  // a network race: nothing the game goes by may depend on this screen's width
extern bool tg_port_side_by_side;  // 2 players in widescreen: the views side by side
// Network races: only this player's view (1 or 2), over the whole screen; 0: both views. With
// tg_port_solo_inset the other player's is drawn too, small (tg_game_inset_pixels). Each
// device's own choice: nothing the game keeps in its memory depends on them.
extern uint8_t tg_port_solo_view;
extern bool tg_port_solo_inset;
extern int tg_port_wide_margin;  // extra pixels on each side, 0 when off
extern uint8_t tg_port_race_frame;
extern int16_t tg_port_obj_grounds[0x2000];
// Widescreen windows: by work RAM address, where a window edge byte the HDMA lists hold
// would be on the wider screen (tg_port_win_key is $100 | that byte while it's valid).
extern int16_t tg_port_win_wide[0x20000];
extern uint16_t tg_port_win_key[0x20000];
// Top Gear 2: a tunnel's edges as on the wider screen, from the object pass for the
// window builder: by $C0C0 record offset / 2 (left, right - 1), and the mouth's ($6C/$6E).
extern int16_t tg2_tunnel_wide[0x200];
extern int16_t tg2_tunnel_wide_6c, tg2_tunnel_wide_6e;

// Ghost car (ghost.c), an enhancement: the player's best race on each course, replayed as a
// see-through car in 1-player races. The sprite builder flags the ghost's OAM entries in
// tg_port_obj_flags (PPU_OBJ_GHOST) for the PPU to draw them see-through.
#define TG_GHOST_COURSES 64  // Top Gear 2: 16 countries x 4 races
#define TG_GHOST_SAMPLES 8192
typedef struct TgGhostSample {
  uint16_t time;  // the race clock
  uint16_t pos, side, kind;  // the car record's track position, side position, kind bits
  uint16_t pos_hi;           // Top Gear 2: the track section (pos is its fraction); kind is the height
} TgGhostSample;
typedef struct TgGhostLap {
  uint16_t time;  // the race's finishing time
  int count;      // samples; 0 for no lap yet
  TgGhostSample samples[TG_GHOST_SAMPLES];
} TgGhostLap;
extern bool tg_port_ghost;

// Rival highlight (an enhancement, Top Gear 1-player races): a star over the rival's car
// (the computer driver in player 2's slot) in the player's view (sprites.c), the name
// RIVAL for COMPUTER, and its pit stops announced (main.c).
extern bool tg_port_rival_star;
// Pit marker on the race HUD's map (sprites.c), on the courses with a pit lane.
extern bool tg_port_pit_map;
// Course number + 1 while its preview screen waits for a button (0 otherwise), for the
// pit marker main.c draws on the preview's map.
extern uint8_t tg_port_course_preview;
// Writes words straight into VRAM, bypassing the game's port registers.
void tg_port_vram_write(uint16_t adr, const uint16_t* words, int count);
void tg_port_vram_read(uint16_t adr, uint16_t* words, int count);
uint32_t tg_port_frame(void);       // the emulated frame count
uint16_t tg_port_obj_base(void);    // VRAM word address of the sprites' first name table
// Top Gear 2's Portuguese text (port2/lang2.c), when tg_port_lang is 1.
const char* tg2_lang_segment(uint32_t adr, uint32_t bank, char* buf, int size);
const char* tg2_lang_next(const char* s, uint8_t* c, uint8_t* accent);
uint8_t tg2_lang_mark_tile(bool big, uint8_t accent);
uint8_t tg2_lang_ordinal_tile(void);
bool tg2_lang_notice(uint16_t id, uint16_t vadr);
void tg2_lang_results(bool failed);
void tg2_lang_standings(void);
void tg2_lang_pause(void);
// Top Gear 3000's Portuguese text (port3/lang3.c), when tg_port_lang is 1.
enum { TG3_PLAIN, TG3_ACUTE, TG3_GRAVE, TG3_CIRCUMFLEX, TG3_TILDE, TG3_CEDILLA };
enum { TG3_ORDINAL = 1 };  // tg3_lang_next's letter for "º"
const char* tg3_lang_text(uint32_t adr);
const char* tg3_lang_name(const char* en);
const char* tg3_lang_next(const char* s, uint8_t* c, uint8_t* accent);
int tg3_lang_length(const char* s);
void tg3_lang_accent(uint8_t* px, int w, int h, uint8_t accent, uint8_t ink, uint8_t outline);
void tg3_lang_tile_to_px(const uint16_t* words, int bpp, uint8_t px[64], bool hflip, bool vflip);
void tg3_lang_px_to_tile(const uint8_t px[64], int bpp, uint16_t* words);
void tg3_lang_put_tile(uint16_t adr, const uint16_t* words, int count);
void tg2_lang_hud(void);
void tg2_lang_obj_base(int base);
void tg2_lang_ending(int level);
void tg2_lang_control(uint16_t screens, uint16_t base);
void tg2_lang_raceinfo(void);
void tg2_lang_shop(uint16_t map, uint16_t base);
const uint8_t* tg2_lang_narrow_glyph(const uint8_t* plain, uint8_t accent);
void tg2_text_override(const char* s);  // port2/menu.c
int tg2_narrow_width(const char* s);
// Game language (lang.c, an enhancement): 0 English, 1 Portuguese (the menus).
extern uint8_t tg_port_lang;
const char* tg_lang_text(uint16_t addr, uint8_t* align);
void tg_lang_menu_ordinal(void);  // the menus' "º": sprite character $8F
const char* tg_lang_text_ram(const char* en, uint8_t* align);
const char* tg_lang_next(const char* s, uint8_t* c, uint8_t* accent);
int tg_lang_length(const char* s);
int tg_lang_column(int col, int old_len, int new_len, uint8_t align, int width);
uint16_t tg_lang_small_accent(uint8_t accent, int* where);
uint16_t tg_lang_big_accent(uint8_t accent, int* where);
uint16_t tg_lang_small_inside(uint8_t c, uint8_t accent);
uint16_t tg_lang_big_inside(uint8_t c, uint8_t accent);
const char* tg_lang_race_text(uint16_t id);
bool tg_hud_manual(int player);  // setup.c
void tg_lang_hud_tiles(void);
void tg_lang_hud_gear(uint16_t base);
enum { kHudOrdinal = 0x2C85 };  // the HUD's "º" tile word (lang.c)  // a race message's translation (messages.c ids)
uint16_t tg_race_message_block(bool second, uint16_t cursor, uint16_t vram);
extern TgGhostLap tg_port_ghosts[TG_GHOST_COURSES];  // by course
extern bool tg_port_ghosts_changed;  // set when a new best lap is recorded
extern uint16_t tg_port_ghost_key, tg_port_ghost_word;
extern uint8_t tg_port_obj_flags[0x2000];
void tg_port_ghost_update(void);
void tg2_ghost_update(void);  // port2/ghost.c
// Best times (best_times.c), an enhancement: Top Gear's course preview shows the players' own
// best race time on each course (frames; 0 for none) in place of the game's lap record.
#define TG_BEST_COURSES 32
extern bool tg_port_best_times;
extern uint8_t tg_port_best_player;  // whose times are noted: 1 or 2 (a network race), 0 for both
extern uint16_t tg_port_best[TG_BEST_COURSES];
extern bool tg_port_best_changed;  // set when a new best time is noted
void tg_port_best_note(int player, uint16_t course, uint16_t time);
uint16_t tg_port_best_time(uint16_t course);  // the best of the noted times and the ghost race's
// Top Gear 2 auto-save (an enhancement, off by default): each country's password is kept
// (menu_flow.c), and the password screen starts with the last one filled in.
#define TG2_PASSWORD_LETTERS 22
extern bool tg2_autosave;
extern uint8_t tg2_saved_password[TG2_PASSWORD_LETTERS];  // all zero: none yet
extern bool tg2_password_changed;
extern bool tg2_raced;  // a season race has run since power-on (race.c)
void tg2_ghost_show(void);
extern bool tg2_sprite_ghost;
// Top Gear 2 high frame rate: the object being drawn (0: none), for matching it between
// frames: 0x8000 + its car record for a car, 0x4000 + road data slot or 0x2000 + object
// record for a roadside object. tg2_view_car_rec: the car record of each visible-car list
// entry (by entry / 8; TG2_GHOST_REC for the ghost).
extern uint16_t tg2_sprite_ident;
extern uint16_t tg2_view_car_rec[0x20];
#define TG2_GHOST_REC 0x7F00
extern int tg2_ghost_entry;

// High frame rate (an enhancement): in-between frames are drawn from the last two race
// frames (LakeSnes ppu_full.c). The renderer records each road line's depth and camera
// position by the address of its scroll entry, and each object list entry's object
// (tg_port_list_ident, by list: 0 the top view's, and entry): 0x8000 + car for cars,
// else 1 + segment x 2 (+1 for a window object). visible.c keeps which car each entry of
// the visible car lists is (tg_port_view_car); the sprite builder marks each OAM entry
// with its object, plus the view (0x4000 for the bottom one), and the object's position.
extern bool tg_port_interp;
extern int16_t tg_port_line_depth[0x2000];
extern uint16_t tg_port_line_cam[0x2000];
extern uint16_t tg_port_list_ident[2][0x40];
extern uint8_t tg_port_view_car[2][0x14];
extern uint16_t tg_port_obj_idents[0x2000];
extern int16_t tg_port_obj_ax[0x2000], tg_port_obj_ay[0x2000];
#define TG_GHOST_CAR 0x7F  // tg_port_view_car for the ghost
#define TG_P2_CAR 0x7E     // and for player 2's car (both players' records say car 0)

// Connects the helpers above to the machine (port.c).
typedef struct Snes Snes;
void tg_port_bind(Snes* snes, const uint8_t* rom);

// Flag helpers for routines whose callers look at N/Z/C/V after they return.
static inline void flags_nz16(TgRegs* r, uint16_t v) { r->n = v >> 15; r->z = v == 0; }
// A - b - !C in 16-bit binary mode, as SBC sets the flags.
static inline uint16_t sbc16(TgRegs* r, uint16_t a, uint16_t b) {
  uint32_t res = (uint32_t) a - b - (r->c ? 0 : 1);
  uint16_t out = (uint16_t) res;
  r->v = ((a ^ b) & (a ^ out) & 0x8000) != 0;
  r->c = res < 0x10000;
  flags_nz16(r, out);
  return out;
}
static inline uint16_t adc16(TgRegs* r, uint16_t a, uint16_t b) {
  uint32_t res = (uint32_t) a + b + (r->c ? 1 : 0);
  uint16_t out = (uint16_t) res;
  r->v = (~(a ^ b) & (a ^ out) & 0x8000) != 0;
  r->c = res > 0xffff;
  flags_nz16(r, out);
  return out;
}
static inline void cmp16(TgRegs* r, uint16_t a, uint16_t b) { r->c = a >= b; flags_nz16(r, (uint16_t) (a - b)); }

#endif
