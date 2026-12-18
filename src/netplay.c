#include "netplay.h"
#include "app_version.h"
#include "rom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
// Not on Windows yet (Winsock): netplay stays off there.
void net_set_name(const char* name) { (void) name; }
NetError net_error(void) { return NET_ERR_NONE; }
const char* net_local_address(void) { return ""; }
bool net_host(int port, int game, const char* settings) { (void) port; (void) game; (void) settings; return false; }
bool net_join(const char* address, int port, int game) { (void) address; (void) port; (void) game; return false; }
NetState net_poll(void) { return NET_OFF; }
NetState net_state(void) { return NET_OFF; }
const char* net_message(void) { return ""; }
const char* net_host_settings(void) { return NULL; }
int net_local_player(void) { return 1; }
void net_set_local(uint32_t frame, uint32_t buttons) { (void) frame; (void) buttons; }
bool net_have_local(uint32_t frame) { (void) frame; return true; }
uint32_t net_local(uint32_t frame) { (void) frame; return 0; }
bool net_ready(uint32_t frame) { (void) frame; return true; }
uint32_t net_remote(uint32_t frame) { (void) frame; return 0; }
void net_hash(uint32_t frame, uint32_t hash) { (void) frame; (void) hash; }
void net_close(void) {}
bool net_lobby_start(void) { return false; }
int net_lobby_races(NetRace* out, int max) { (void) out; (void) max; return 0; }
void net_lobby_stop(void) {}
#else

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum {
  kRing = 512,          // frames of buttons kept, each way
  kSendFrames = 48,     // the last frames of local buttons in every packet (packets get lost)
  kHashes = 32,
  kPacketMax = 1400,
};

typedef struct {
  uint32_t frame;
  uint32_t buttons;  // with the analog levels (game.h)
  bool set;
} Slot;

static struct {
  NetState state;
  bool host;
  int game;
  int fd;
  int port;
  struct sockaddr_in peer;
  bool havePeer;
  char settings[1024];    // host: its options; guest: the host's, once they came
  bool haveSettings;
  char message[256];
  NetError error;
  char address[64];       // host: this device's address
  Slot local[kRing], remote[kRing];
  uint32_t localTop;      // the newest local frame set (+1; 0: none)
  struct { uint32_t frame, hash; bool set; } mine[kHashes], theirs[kHashes];
  uint32_t lastHashFrame, lastHash;
  bool haveHash;
  double lastSend, lastReceive, lastHello, started;
} net;

static char deviceName[64];

void net_set_name(const char* name) { snprintf(deviceName, sizeof(deviceName), "%s", name ? name : ""); }

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void fail(NetError code, const char* m) {
  net.state = NET_FAILED;
  net.error = code;
  snprintf(net.message, sizeof(net.message), "%s", m);
}

// This device's address on the local network, for the host's screen.
static void localAddress(char* out, size_t size) {
  snprintf(out, size, "?");
  struct ifaddrs* list;
  if(getifaddrs(&list) != 0) return;
  int best = -1;
  for(struct ifaddrs* i = list; i; i = i->ifa_next) {
    if(!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
    struct sockaddr_in* a = (struct sockaddr_in*) i->ifa_addr;
    uint32_t ip = ntohl(a->sin_addr.s_addr);
    if((ip >> 24) == 127) continue;
    // Home networks use private ranges; VPNs (Tailscale's 100.x and so on) don't.
    int score = 0;
    if((ip >> 16) == 0xC0A8 || (ip >> 24) == 10 || (ip >> 20) == 0xAC1) score = 2;
    if(strncmp(i->ifa_name, "wlan", 4) == 0 || strncmp(i->ifa_name, "en", 2) == 0) score++;
    if(score > best) { best = score; inet_ntop(AF_INET, &a->sin_addr, out, (socklen_t) size); }
  }
  freeifaddrs(list);
}

static bool openSocket(int port) {
  net.fd = socket(AF_INET, SOCK_DGRAM, 0);
  if(net.fd < 0) { fail(NET_ERR_SOCKET, "Couldn't open a network socket."); return false; }
  int yes = 1;
  setsockopt(net.fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  setsockopt(net.fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
  fcntl(net.fd, F_SETFL, fcntl(net.fd, F_GETFL, 0) | O_NONBLOCK);
  struct sockaddr_in a;
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons((uint16_t) port);
  if(bind(net.fd, (struct sockaddr*) &a, sizeof(a)) != 0) {
    char m[128];
    snprintf(m, sizeof(m), "Couldn't use network port %d (%s).", port, strerror(errno));
    fail(NET_ERR_PORT, m);
    close(net.fd);
    net.fd = -1;
    return false;
  }
  return true;
}

static void reset(void) {
  memset(&net, 0, sizeof(net));
  net.fd = -1;
}

bool net_host(int port, int game, const char* settings) {
  reset();
  net.host = true;
  net.game = game;
  net.port = port;
  snprintf(net.settings, sizeof(net.settings), "%s", settings ? settings : "");
  net.haveSettings = true;
  if(!openSocket(port)) return false;
  net.state = NET_WAITING;
  localAddress(net.address, sizeof(net.address));
  snprintf(net.message, sizeof(net.message), "Waiting for player 2...\nThis device: %s", net.address);
  net.started = now();
  return true;
}

bool net_join(const char* address, int port, int game) {
  reset();
  net.host = false;
  net.game = game;
  net.port = port;
  if(!openSocket(0)) return false;
  struct addrinfo hints, *res = NULL;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  if(getaddrinfo(address, NULL, &hints, &res) != 0 || res == NULL) {
    fail(NET_ERR_ADDRESS, "Couldn't find that address.");
    return false;
  }
  memcpy(&net.peer, res->ai_addr, sizeof(net.peer));
  net.peer.sin_port = htons((uint16_t) port);
  freeaddrinfo(res);
  net.havePeer = true;
  net.state = NET_WAITING;
  snprintf(net.message, sizeof(net.message), "Connecting to %s...", address);
  net.started = now();
  return true;
}

static void sendTo(const struct sockaddr_in* to, const void* data, size_t size) {
  sendto(net.fd, data, size, 0, (const struct sockaddr*) to, sizeof(*to));
}

static void put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); p[2] = (uint8_t) (v >> 16); p[3] = (uint8_t) (v >> 24); }
static uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

// The input packet: "TPI1", the first frame, a count, the newest RAM checksum (frame, hash),
// then the local buttons for count frames from the first.
static void sendInputs(void) {
  if(!net.havePeer || net.localTop == 0) return;
  uint8_t p[kPacketMax];
  uint32_t top = net.localTop - 1;
  uint32_t first = top + 1 > kSendFrames ? top + 1 - kSendFrames : 0;
  uint32_t count = top - first + 1;
  memcpy(p, "TPI2", 4);  // 2: four bytes a frame (1 had the 12 SNES buttons in two)
  put32(p + 4, first);
  p[8] = (uint8_t) count;
  put32(p + 9, net.haveHash ? net.lastHashFrame : 0xFFFFFFFFu);
  put32(p + 13, net.lastHash);
  size_t n = 17;
  for(uint32_t f = first; f <= top; f++) {
    put32(p + n, net_local(f));
    n += 4;
  }
  sendTo(&net.peer, p, n);
  net.lastSend = now();
}

// The host's announcement, "TP4D 1 <game> <port> <name>": broadcast twice a second while it
// waits, and sent straight back to a launcher that asks ("TP4D-SEEK 1"), since some handhelds'
// Wi-Fi sleeps through broadcasts but always hears the answer to its own question.
static int beacon(char* b, size_t size) {
  char name[64];
  snprintf(name, sizeof(name), "%s", deviceName);
  if(!name[0] && (gethostname(name, sizeof(name)) != 0 || strcmp(name, "localhost") == 0)) snprintf(name, sizeof(name), "TP4Droid");
  return snprintf(b, size, "TP4D 1 %d %d %s", net.game, net.port, name);
}

static void broadcastBeacon(void) {
  char b[128];
  int len = beacon(b, sizeof(b));
  struct sockaddr_in to;
  memset(&to, 0, sizeof(to));
  to.sin_family = AF_INET;
  to.sin_port = htons(TG_NET_BEACON_PORT);
  to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
  sendTo(&to, b, (size_t) len);
  // Also each network's own broadcast address (192.168.0.255 and so on): some routers pass
  // only those along.
  struct ifaddrs* list;
  if(getifaddrs(&list) != 0) return;
  for(struct ifaddrs* i = list; i; i = i->ifa_next) {
    if(!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_BROADCAST) || !i->ifa_broadaddr) continue;
    if((ntohl(((struct sockaddr_in*) i->ifa_addr)->sin_addr.s_addr) >> 24) == 127) continue;
    to.sin_addr = ((struct sockaddr_in*) i->ifa_broadaddr)->sin_addr;
    sendTo(&to, b, (size_t) len);
  }
  freeifaddrs(list);
}

static void checkHash(uint32_t frame) {
  int i = (int) (frame / kNetHashEvery % kHashes);
  if(net.mine[i].set && net.theirs[i].set && net.mine[i].frame == frame && net.theirs[i].frame == frame &&
     net.mine[i].hash != net.theirs[i].hash) {
    char m[160];
    snprintf(m, sizeof(m), "The two games drifted apart (frame %u), so the race had to stop.", (unsigned) frame);
    fail(NET_ERR_DRIFT, m);
  }
}

// The join, "TP4D-JOIN <join> <game> <app version code>". Up to 1.0.x it was "TP4D-JOIN
// <race> <game>": a number for how the game's race ran (2 for both Top Gear 2s, 1 for the rest),
// the only thing the host compared. From 1.1 both devices must have the same TP4Droid, since any
// release may change how a race runs (and the two copies would drift apart): the join carries
// the app's version code. 3 is a number no older host takes, so an older host turns a newer guest
// away with a bare "TP4D-NO"; a newer host answers "TP4D-NO <its code> <its game>", and each side
// says which device needs the update.
enum { kJoinVersion = 3 };

static const char kOldThere[] = "The other device has an older version of TP4Droid. Update it and try again.";
static const char kOldHere[] = "This device has an older version of TP4Droid than the other one. Update it and try again.";

// The refusal goes three times: after it the host may stop listening, and a lost one would
// leave the guest waiting for nothing.
static void refuse(const struct sockaddr_in* to, bool bare) {
  char no[48];
  int len = bare ? snprintf(no, sizeof(no), "TP4D-NO") : snprintf(no, sizeof(no), "TP4D-NO %d %d", TG_APP_VERSION_CODE, net.game);
  for(int k = 0; k < 3; k++) sendTo(to, no, (size_t) len);
}

static void received(const uint8_t* p, size_t n, const struct sockaddr_in* from) {
  char text[kPacketMax + 1];
  if(n >= 17 && memcmp(p, "TPI2", 4) == 0) {
    if(!net.havePeer || from->sin_addr.s_addr != net.peer.sin_addr.s_addr || from->sin_port != net.peer.sin_port) return;
    net.lastReceive = now();
    if(net.host && net.state == NET_WAITING) net.state = NET_PLAYING;  // the guest got the welcome
    uint32_t first = get32(p + 4);
    uint32_t count = p[8];
    if(17 + count * 4 > n) return;
    for(uint32_t k = 0; k < count; k++) {
      uint32_t f = first + k;
      Slot* s = &net.remote[f % kRing];
      s->frame = f;
      s->buttons = get32(p + 17 + 4 * k);
      s->set = true;
    }
    uint32_t hf = get32(p + 9);
    if(hf != 0xFFFFFFFFu) {
      int i = (int) (hf / kNetHashEvery % kHashes);
      net.theirs[i].frame = hf;
      net.theirs[i].hash = get32(p + 13);
      net.theirs[i].set = true;
      checkHash(hf);
    }
    return;
  }
  memcpy(text, p, n);
  text[n] = 0;
  int version = 0, game = -1, code = 0;
  if(net.host && net.state == NET_WAITING && strncmp(text, "TP4D-SEEK 1", 11) == 0) {
    char b[128];
    int len = beacon(b, sizeof(b));
    sendTo(from, b, (size_t) len);
    return;
  }
  int got = net.host ? sscanf(text, "TP4D-JOIN %d %d %d", &version, &game, &code) : 0;
  if(got >= 2) {
    if(version != kJoinVersion || got < 3) {
      // A TP4Droid from before 1.1: a bare refusal, which it shows as "update both".
      refuse(from, true);
      if(!net.havePeer && net.state == NET_WAITING) fail(NET_ERR_OLD_THERE, kOldThere);
      return;
    }
    if(code != TG_APP_VERSION_CODE) {
      refuse(from, false);
      if(!net.havePeer && net.state == NET_WAITING) fail(code < TG_APP_VERSION_CODE ? NET_ERR_OLD_THERE : NET_ERR_OLD_HERE, code < TG_APP_VERSION_CODE ? kOldThere : kOldHere);
      return;
    }
    if(game != net.game) {
      refuse(from, false);  // the host keeps waiting for the right game
      return;
    }
    if(!net.havePeer) {
      net.peer = *from;
      net.havePeer = true;
      net.lastReceive = now();
    }
    if(from->sin_addr.s_addr != net.peer.sin_addr.s_addr || from->sin_port != net.peer.sin_port) return;
    // The welcome carries the host's options (the guest's game must run like the host's).
    char w[kPacketMax];
    int len = snprintf(w, sizeof(w), "TP4D-WELCOME 1 %d\n%s", net.game, net.settings);
    sendTo(from, w, (size_t) (len < (int) sizeof(w) ? len : (int) sizeof(w) - 1));
    return;
  }
  if(!net.host && strncmp(text, "TP4D-WELCOME 1 ", 15) == 0 && net.state == NET_WAITING) {
    const char* body = strchr(text, '\n');
    snprintf(net.settings, sizeof(net.settings), "%s", body ? body + 1 : "");
    net.haveSettings = true;
    net.state = NET_PLAYING;
    net.lastReceive = now();
    snprintf(net.message, sizeof(net.message), "Connected");
    return;
  }
  if(!net.host && net.state == NET_WAITING && strncmp(text, "TP4D-NO", 7) == 0) {
    int theirCode = 0, theirGame = -1;
    if(sscanf(text, "TP4D-NO %d %d", &theirCode, &theirGame) < 2) fail(NET_ERR_OLD_THERE, kOldThere);  // a host from before 1.1
    else if(theirCode > TG_APP_VERSION_CODE) fail(NET_ERR_OLD_HERE, kOldHere);
    else if(theirCode < TG_APP_VERSION_CODE) fail(NET_ERR_OLD_THERE, kOldThere);
    else fail(NET_ERR_GAME, "The other device is playing a different game.");
  }
}

NetState net_poll(void) {
  if(net.state == NET_OFF || net.state == NET_FAILED) return net.state;
  uint8_t p[kPacketMax];
  for(int k = 0; k < 64; k++) {
    struct sockaddr_in from;
    socklen_t fl = sizeof(from);
    ssize_t n = recvfrom(net.fd, p, sizeof(p), 0, (struct sockaddr*) &from, &fl);
    if(n <= 0) break;
    received(p, (size_t) n, &from);
    if(net.state == NET_FAILED) return net.state;
  }
  double t = now();
  if(net.state == NET_WAITING) {
    if(net.host) {
      // Announce the game on the network twice a second (the launcher lists these).
      if(t - net.lastHello > 0.5) {
        broadcastBeacon();
        net.lastHello = t;
      }
    } else {
      if(t - net.lastHello > 0.2) {
        char b[64];
        int len = snprintf(b, sizeof(b), "TP4D-JOIN %d %d %d", kJoinVersion, net.game, TG_APP_VERSION_CODE);
        sendTo(&net.peer, b, (size_t) len);
        net.lastHello = t;
      }
      if(t - net.started > 15) fail(NET_ERR_NO_ANSWER, "No answer from the other device. Check that both are on the same Wi-Fi.");
    }
  } else if(net.state == NET_PLAYING) {
    if(t - net.lastSend > 0.03) sendInputs();  // keeps the other side going while we wait
    if(t - net.lastReceive > 8) fail(NET_ERR_LOST, "The connection to the other device was lost.");
  }
  return net.state;
}

NetState net_state(void) { return net.state; }
NetError net_error(void) { return net.error; }
const char* net_local_address(void) { return net.address; }
const char* net_message(void) { return net.message; }
const char* net_host_settings(void) { return net.haveSettings && !net.host ? net.settings : NULL; }
int net_local_player(void) { return net.host ? 1 : 2; }

void net_set_local(uint32_t frame, uint32_t buttons) {
  Slot* s = &net.local[frame % kRing];
  s->frame = frame;
  s->buttons = buttons;
  s->set = true;
  if(frame + 1 > net.localTop) net.localTop = frame + 1;
  if(net.state == NET_PLAYING) sendInputs();
}

bool net_have_local(uint32_t frame) {
  const Slot* s = &net.local[frame % kRing];
  return s->set && s->frame == frame;
}

uint32_t net_local(uint32_t frame) { return net_have_local(frame) ? net.local[frame % kRing].buttons : 0; }

bool net_ready(uint32_t frame) {
  if(net.state != NET_PLAYING) return false;
  const Slot* s = &net.remote[frame % kRing];
  return s->set && s->frame == frame;
}

uint32_t net_remote(uint32_t frame) { return net.remote[frame % kRing].buttons; }

void net_hash(uint32_t frame, uint32_t hash) {
  int i = (int) (frame / kNetHashEvery % kHashes);
  net.mine[i].frame = frame;
  net.mine[i].hash = hash;
  net.mine[i].set = true;
  net.lastHashFrame = frame;
  net.lastHash = hash;
  net.haveHash = true;
  checkHash(frame);
}

void net_close(void) {
  if(net.fd >= 0) close(net.fd);
  net.fd = -1;
  net.state = NET_OFF;
}
// ---- The launchers' list of races ---------------------------------------------------------

static struct {
  int fd;
  NetRace races[16];
  double seen[16];
  int count;
  double lastSeek;
} lobby = {-1};

bool net_lobby_start(void) {
  if(lobby.fd >= 0) return true;
  lobby.count = 0;
  lobby.fd = socket(AF_INET, SOCK_DGRAM, 0);
  if(lobby.fd < 0) return false;
  int yes = 1;
  setsockopt(lobby.fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#ifdef SO_REUSEPORT
  setsockopt(lobby.fd, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
#endif
  setsockopt(lobby.fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
  fcntl(lobby.fd, F_SETFL, fcntl(lobby.fd, F_GETFL, 0) | O_NONBLOCK);
  struct sockaddr_in a;
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons(TG_NET_BEACON_PORT);
  if(bind(lobby.fd, (struct sockaddr*) &a, sizeof(a)) != 0) {
    close(lobby.fd);
    lobby.fd = -1;
    return false;
  }
  lobby.lastSeek = 0;
  return true;
}

// Asks the waiting hosts to answer ("TP4D-SEEK 1" to the game port, broadcast).
static void lobbySeek(void) {
  static const char kSeek[] = "TP4D-SEEK 1";
  struct sockaddr_in to;
  memset(&to, 0, sizeof(to));
  to.sin_family = AF_INET;
  to.sin_port = htons(TG_NET_PORT);
  to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
  sendto(lobby.fd, kSeek, sizeof(kSeek) - 1, 0, (struct sockaddr*) &to, sizeof(to));
  struct ifaddrs* list;
  if(getifaddrs(&list) != 0) return;
  for(struct ifaddrs* i = list; i; i = i->ifa_next) {
    if(!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_BROADCAST) || !i->ifa_broadaddr) continue;
    if((ntohl(((struct sockaddr_in*) i->ifa_addr)->sin_addr.s_addr) >> 24) == 127) continue;
    to.sin_addr = ((struct sockaddr_in*) i->ifa_broadaddr)->sin_addr;
    sendto(lobby.fd, kSeek, sizeof(kSeek) - 1, 0, (struct sockaddr*) &to, sizeof(to));
  }
  freeifaddrs(list);
}

int net_lobby_races(NetRace* out, int max) {
  if(lobby.fd < 0) return 0;
  double t = now();
  if(t - lobby.lastSeek > 1.0) { lobby.lastSeek = t; lobbySeek(); }
  for(;;) {
    char b[256];
    struct sockaddr_in from;
    socklen_t len = sizeof(from);
    ssize_t n = recvfrom(lobby.fd, b, sizeof(b) - 1, 0, (struct sockaddr*) &from, &len);
    if(n <= 0) break;
    b[n] = 0;
    int game, port, used = 0;
    if(sscanf(b, "TP4D 1 %d %d %n", &game, &port, &used) < 2 || used <= 0) continue;
    NetRace r;
    memset(&r, 0, sizeof(r));
    inet_ntop(AF_INET, &from.sin_addr, r.address, sizeof(r.address));
    r.port = port;
    r.game = game;
    snprintf(r.name, sizeof(r.name), "%s", b + used);
    int k = 0;
    while(k < lobby.count && !(strcmp(lobby.races[k].address, r.address) == 0 && lobby.races[k].port == port)) k++;
    if(k == lobby.count) {
      if(lobby.count == (int) (sizeof(lobby.races) / sizeof(lobby.races[0]))) continue;
      lobby.count++;
    }
    lobby.races[k] = r;
    lobby.seen[k] = t;
  }
  // Races not heard from for three seconds are gone.
  int kept = 0;
  for(int k = 0; k < lobby.count; k++) {
    if(t - lobby.seen[k] > 3.0) continue;
    lobby.races[kept] = lobby.races[k];
    lobby.seen[kept++] = lobby.seen[k];
  }
  lobby.count = kept;
  int n = lobby.count < max ? lobby.count : max;
  memcpy(out, lobby.races, sizeof(NetRace) * (size_t) n);
  return n;
}

void net_lobby_stop(void) {
  if(lobby.fd >= 0) close(lobby.fd);
  lobby.fd = -1;
  lobby.count = 0;
}
#endif
