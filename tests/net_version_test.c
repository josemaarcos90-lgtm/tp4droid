// A race over the network needs the same TP4Droid on both devices: the host and the guest turn
// each other away when the version codes differ, and each says which device needs the update.
// Played over the loopback, against a raw socket that speaks like an older or newer copy.
#include "../src/netplay.h"
#include "../src/app_version.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;
#define CHECK(c, ...) do { if(!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); failures++; } } while(0)

enum { kPort = 47911, kOther = 47912 };

static int rawSocket(int port) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  struct timeval tv = {0, 300000};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  struct sockaddr_in a = {0};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = htons((uint16_t) port);
  bind(fd, (struct sockaddr*) &a, sizeof(a));
  return fd;
}

static void sendText(int fd, const struct sockaddr_in* to, const char* text) {
  sendto(fd, text, strlen(text), 0, (const struct sockaddr*) to, sizeof(*to));
}

static struct sockaddr_in loop(int port) {
  struct sockaddr_in a = {0};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = htons((uint16_t) port);
  return a;
}

static void pollFor(int ms) {
  for(int k = 0; k < ms / 10; k++) { net_poll(); usleep(10000); }
}

static int receiveText(int fd, char* out, size_t size, struct sockaddr_in* from) {
  socklen_t fl = sizeof(*from);
  ssize_t n = recvfrom(fd, out, size - 1, 0, (struct sockaddr*) from, &fl);
  out[n > 0 ? n : 0] = 0;
  return (int) n;
}

// The host, and a guest that sends this join: how the host ends up, and what it answered.
static void hostSees(const char* join, NetState state, NetError error, const char* answer) {
  int fd = rawSocket(kOther);
  CHECK(net_host(kPort, 0, ""), "host");
  struct sockaddr_in host = loop(kPort);
  sendText(fd, &host, join);
  pollFor(100);
  CHECK(net_state() == state, "%s: host state %d, wanted %d", join, net_state(), state);
  CHECK(net_error() == error, "%s: host error %d, wanted %d", join, net_error(), error);
  char got[128];
  struct sockaddr_in from;
  receiveText(fd, got, sizeof(got), &from);
  CHECK(strcmp(got, answer) == 0, "%s: answer \"%s\", wanted \"%s\"", join, got, answer);
  net_close();
  close(fd);
}

// A guest, and a host that answers its join with this: how the guest ends up.
static void guestSees(const char* answer, NetError error) {
  int fd = rawSocket(kPort);
  CHECK(net_join("127.0.0.1", kPort, 0), "join");
  pollFor(50);
  char join[128], want[64];
  struct sockaddr_in from;
  receiveText(fd, join, sizeof(join), &from);
  snprintf(want, sizeof(want), "TP4D-JOIN 3 0 %d", TG_APP_VERSION_CODE);
  CHECK(strcmp(join, want) == 0, "join \"%s\", wanted \"%s\"", join, want);
  sendText(fd, &from, answer);
  pollFor(100);
  CHECK(net_state() == NET_FAILED && net_error() == error, "%s: guest state %d error %d, wanted error %d", answer, net_state(), net_error(), error);
  net_close();
  close(fd);
}

int main(void) {
  char t[64], no[64];
  const int code = TG_APP_VERSION_CODE;
  snprintf(no, sizeof(no), "TP4D-NO %d 0", code);
  // A guest from before 1.1 (its join has the race's number and no app version).
  hostSees("TP4D-JOIN 1 0", NET_FAILED, NET_ERR_OLD_THERE, "TP4D-NO");
  hostSees("TP4D-JOIN 2 0", NET_FAILED, NET_ERR_OLD_THERE, "TP4D-NO");
  // Newer guests with another version.
  snprintf(t, sizeof(t), "TP4D-JOIN 3 0 %d", code - 1);
  hostSees(t, NET_FAILED, NET_ERR_OLD_THERE, no);
  snprintf(t, sizeof(t), "TP4D-JOIN 3 0 %d", code + 1);
  hostSees(t, NET_FAILED, NET_ERR_OLD_HERE, no);
  // Same version, another game: the host goes on waiting.
  snprintf(t, sizeof(t), "TP4D-JOIN 3 1 %d", code);
  hostSees(t, NET_WAITING, NET_ERR_NONE, no);
  // Same version and game: welcome.
  snprintf(t, sizeof(t), "TP4D-JOIN 3 0 %d", code);
  hostSees(t, NET_WAITING, NET_ERR_NONE, "TP4D-WELCOME 1 0\n");

  guestSees("TP4D-NO", NET_ERR_OLD_THERE);  // a host from before 1.1
  snprintf(t, sizeof(t), "TP4D-NO %d 0", code + 1);
  guestSees(t, NET_ERR_OLD_HERE);
  snprintf(t, sizeof(t), "TP4D-NO %d 0", code - 1);
  guestSees(t, NET_ERR_OLD_THERE);
  snprintf(t, sizeof(t), "TP4D-NO %d 1", code);
  guestSees(t, NET_ERR_GAME);

  if(failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("net_version: ok\n");
  return 0;
}
