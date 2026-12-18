#ifndef TG_NETPLAY_H
#define TG_NETPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Two-player races over a local network (Wi-Fi). The game is deterministic: given the same
// buttons from power-on, two copies play the same race. So each device runs the whole game and
// the two only swap their player's buttons, frame by frame (lockstep), a few frames ahead of
// when they're used (kNetDelay) so the network has time to carry them. Every so often each
// copy sends a checksum of its RAM, so copies that drift apart (a desync) are caught.
//
// The host (player 1) waits for the guest and announces itself on the network (a UDP
// broadcast on TG_NET_BEACON_PORT, which the Android launcher lists); the guest (player 2)
// joins it by address. The host's options that change how the game runs go to the guest.

#define TG_NET_PORT 47820
#define TG_NET_BEACON_PORT 47821

enum { kNetDelay = 4 };

typedef enum {
  NET_OFF = 0,
  NET_WAITING,  // host: no guest yet; guest: no answer yet
  NET_PLAYING,
  NET_FAILED,   // see net_message
} NetState;

// game: which ROM (TgGameId); settings: the host's options, as "name value" lines.
// Why a race stopped (NET_FAILED), for the launcher's own words: net_message() has English.
typedef enum {
  NET_ERR_NONE, NET_ERR_SOCKET, NET_ERR_PORT, NET_ERR_ADDRESS, NET_ERR_NO_ANSWER, NET_ERR_LOST,
  NET_ERR_DRIFT, NET_ERR_GAME,
  NET_ERR_OLD_HERE, NET_ERR_OLD_THERE  // the two TP4Droids differ: which one needs the update
} NetError;
NetError net_error(void);
const char* net_local_address(void);  // host: this device's address on the network

void net_set_name(const char* name);  // the name the launchers list a hosted race under
bool net_host(int port, int game, const char* settings);
bool net_join(const char* address, int port, int game);
// Sends and receives; call it often (every pass of the main loop).
NetState net_poll(void);
NetState net_state(void);
const char* net_message(void);       // what's happening, for the screen
const char* net_host_settings(void);  // guest: the host's options, once they came (else NULL)
int net_local_player(void);           // 1 (host) or 2 (guest)
// The local player's buttons for a frame (with the analog levels, game.h) (set once per frame, kNetDelay ahead).
void net_set_local(uint32_t frame, uint32_t buttons);
bool net_have_local(uint32_t frame);
uint32_t net_local(uint32_t frame);
// The other player's buttons for a frame, once they arrived.
bool net_ready(uint32_t frame);
uint32_t net_remote(uint32_t frame);
// The local copy's RAM checksum after a frame (every kNetHashEvery frames).
enum { kNetHashEvery = 120 };
void net_hash(uint32_t frame, uint32_t hash);
void net_close(void);

// The launchers' list of races waiting on the network (hosts announcing themselves): listens
// for their announcements and asks for them every second.
typedef struct NetRace {
  char address[64];
  int port;
  int game;
  char name[64];
} NetRace;
bool net_lobby_start(void);
int net_lobby_races(NetRace* out, int max);  // also listens: call it often
void net_lobby_stop(void);

#endif
