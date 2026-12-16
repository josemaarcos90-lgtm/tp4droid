// RetroAchievements through rcheevos (see cheevos.h). The server calls run on their own
// threads (libcurl on desktops, the app's Java side on Android); their answers are handed
// back to rcheevos on the game's thread, at the next frame.

#include "cheevos.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include <stdlib.h>

#include "rc_client.h"
#include "rc_consoles.h"
#include "../third_party/rcheevos/src/rhash/md5.h"

#if defined(TG_HAVE_CURL)
#include <curl/curl.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#endif

#ifndef TG_CHEEVOS_CLIENT
#define TG_CHEEVOS_CLIENT "TP4Droid"
#endif
#ifndef TG_CHEEVOS_VERSION
#define TG_CHEEVOS_VERSION "1.0.0"
#endif

static rc_client_t* g_client;
static const uint8_t* g_wram;
static bool g_md;  // it is a Mega Drive's
static char g_user_agent[256];
static bool g_game_loaded;

// ---- Messages over the game ----------------------------------------------------------------

enum { kPopupMs = 4500, kPopupMax = 8 };
static CheevosPopup g_popups[kPopupMax];
static int g_popup_count;
static uint64_t g_popup_start;  // when the first one started showing (0: not yet)

// Only what SDL's debug font can draw: accents dropped, anything else becomes '?'.
static void ascii(char* dst, size_t size, const char* src) {
  static const char* from[] = {"á", "à", "â", "ã", "ä", "é", "è", "ê", "ë", "í", "ì", "î", "ï", "ó", "ò", "ô", "õ", "ö",
                               "ú", "ù", "û", "ü", "ç", "ñ", "Á", "À", "Â", "Ã", "É", "Ê", "Í", "Ó", "Ô", "Õ", "Ú", "Ç", "’", "‘", "“", "”", "–", "—"};
  static const char to[] = "aaaaaeeeeiiiiooooouuuucnAAAAEEIOOOUC''\"\"--";
  size_t n = 0;
  while(src && *src && n + 1 < size) {
    unsigned char c = (unsigned char) *src;
    if(c < 0x80) {
      dst[n++] = (char) c;
      src++;
      continue;
    }
    bool done = false;
    for(size_t i = 0; i < SDL_arraysize(from); i++) {
      size_t len = strlen(from[i]);
      if(strncmp(src, from[i], len) == 0) {
        dst[n++] = to[i];
        src += len;
        done = true;
        break;
      }
    }
    if(done) continue;
    dst[n++] = '?';
    src++;
    while((*src & 0xC0) == 0x80) src++;  // the rest of the UTF-8 sequence
  }
  dst[n] = 0;
}

static void popup(const char* title, const char* text, uint32_t points, bool unlock) {
  SDL_Log("RetroAchievements: %s: %s", title, text);
  if(g_popup_count == kPopupMax) return;
  CheevosPopup* p = &g_popups[g_popup_count++];
  ascii(p->title, sizeof(p->title), title);
  ascii(p->text, sizeof(p->text), text);
  p->points = points;
  p->unlock = unlock;
}

bool cheevos_popup(CheevosPopup* out, float* progress) {
  if(g_popup_count == 0) return false;
  uint64_t now = SDL_GetTicks();
  if(g_popup_start == 0) g_popup_start = now;
  if(now - g_popup_start >= kPopupMs) {
    memmove(&g_popups[0], &g_popups[1], sizeof(g_popups[0]) * (size_t) (g_popup_count - 1));
    g_popup_count--;
    g_popup_start = g_popup_count ? now : 0;
    if(g_popup_count == 0) return false;
  }
  *out = g_popups[0];
  *progress = (float) (now - g_popup_start) / kPopupMs;
  return true;
}

// ---- Server calls --------------------------------------------------------------------------

typedef struct Call {
  char* url;
  char* post;
  char* content_type;
  rc_client_server_callback_t callback;
  void* callback_data;
  rc_client_t* client;  // the session that asked (answers to an older one are dropped)
  void (*raw)(void* user, const void* data, size_t size);  // a plain GET (cheevos_get)
  void* rawUser;
  char* body;
  size_t body_length;
  int status;
  struct Call* next;
} Call;

static SDL_Mutex* g_lock;
static Call* g_done;  // answered, waiting for the game's thread

#if defined(TG_HAVE_CURL)
static size_t curl_write(char* data, size_t size, size_t n, void* user) {
  Call* c = user;
  size_t add = size * n;
  char* body = SDL_realloc(c->body, c->body_length + add + 1);
  if(body == NULL) return 0;
  memcpy(body + c->body_length, data, add);
  c->body = body;
  c->body_length += add;
  body[c->body_length] = 0;
  return add;
}

static void http(Call* c) {
  CURL* curl = curl_easy_init();
  if(curl == NULL) return;
  struct curl_slist* headers = NULL;
  char type[160];
  if(c->post && c->content_type) {
    snprintf(type, sizeof(type), "Content-Type: %s", c->content_type);
    headers = curl_slist_append(headers, type);
  }
  curl_easy_setopt(curl, CURLOPT_URL, c->url);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, g_user_agent);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, c);
  if(headers) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
#ifdef __linux__
  // The AppImage carries its own libcurl, built where the certificates live in one place;
  // each distribution keeps them elsewhere, so point it at this system's.
  static const char* const kCaFiles[] = {
    "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem",
    "/etc/pki/tls/cacert.pem", "/etc/ssl/cert.pem",
  };
  for(size_t i = 0; i < sizeof(kCaFiles) / sizeof(kCaFiles[0]); i++) {
    FILE* f = fopen(kCaFiles[i], "r");
    if(f) { fclose(f); curl_easy_setopt(curl, CURLOPT_CAINFO, kCaFiles[i]); break; }
  }
#endif
  if(c->post) curl_easy_setopt(curl, CURLOPT_POSTFIELDS, c->post);
  if(curl_easy_perform(curl) == CURLE_OK) {
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    c->status = (int) status;
  }
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
}
#elif defined(__ANDROID__)
// GameActivity.http(url, post, contentType, userAgent): "status\nbody", or null.
static void http(Call* c) {
  JNIEnv* env = (JNIEnv*) SDL_GetAndroidJNIEnv();
  jobject activity = (jobject) SDL_GetAndroidActivity();
  if(env == NULL || activity == NULL) return;
  jclass cls = (*env)->GetObjectClass(env, activity);
  jmethodID m = (*env)->GetMethodID(env, cls, "http",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
  jstring url = (*env)->NewStringUTF(env, c->url);
  jstring post = c->post ? (*env)->NewStringUTF(env, c->post) : NULL;
  jstring type = c->content_type ? (*env)->NewStringUTF(env, c->content_type) : NULL;
  jstring agent = (*env)->NewStringUTF(env, g_user_agent);
  jstring r = m ? (jstring) (*env)->CallObjectMethod(env, activity, m, url, post, type, agent) : NULL;
  if((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
    r = NULL;
  }
  if(r) {
    const char* s = (*env)->GetStringUTFChars(env, r, NULL);
    if(s) {
      const char* nl = strchr(s, '\n');
      if(nl) {
        c->status = atoi(s);
        c->body = SDL_strdup(nl + 1);
        c->body_length = strlen(c->body);
      }
      (*env)->ReleaseStringUTFChars(env, r, s);
    }
    (*env)->DeleteLocalRef(env, r);
  }
  (*env)->DeleteLocalRef(env, url);
  if(post) (*env)->DeleteLocalRef(env, post);
  if(type) (*env)->DeleteLocalRef(env, type);
  (*env)->DeleteLocalRef(env, agent);
  (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, activity);
}
#elif defined(TG_HAVE_IOS_HTTP)
int tg_ios_http(const char* url, const char* post, const char* contentType, const char* userAgent, char** body, size_t* length);

static void http(Call* c) {  // ios/ios_http.m
  char* body = NULL;
  size_t length = 0;
  c->status = tg_ios_http(c->url, c->post, c->content_type, g_user_agent, &body, &length);
  if(body) {
    c->body = SDL_malloc(length + 1);
    if(c->body) { memcpy(c->body, body, length + 1); c->body_length = length; }
    free(body);
  }
}
#else
static void http(Call* c) { (void) c; }  // no network library: every call fails
#endif

static int SDLCALL call_thread(void* data) {
  Call* c = data;
  http(c);
  SDL_LockMutex(g_lock);
  c->next = g_done;
  g_done = c;
  SDL_UnlockMutex(g_lock);
  return 0;
}

static char* dup_or_null(const char* s) { return s ? SDL_strdup(s) : NULL; }

static void setup(void) {
  if(g_lock) return;
  g_lock = SDL_CreateMutex();
#if defined(TG_HAVE_CURL)
  curl_global_init(CURL_GLOBAL_DEFAULT);
#endif
}

static void start_call(Call* c) {
  SDL_Thread* t = SDL_CreateThread(call_thread, "cheevos", c);
  if(t) SDL_DetachThread(t);
  else call_thread(c);
}

void cheevos_get(const char* url, void (*done)(void* user, const void* data, size_t size), void* user) {
  setup();
  Call* c = SDL_calloc(1, sizeof(Call));
  if(c == NULL) return;
  c->url = dup_or_null(url);
  c->raw = done;
  c->rawUser = user;
  start_call(c);
}

bool cheevos_online(void) {
#if defined(TG_HAVE_CURL) || defined(__ANDROID__) || defined(TG_HAVE_IOS_HTTP)
  return true;
#else
  return false;
#endif
}

static void RC_CCONV server_call(const rc_api_request_t* request, rc_client_server_callback_t callback,
                                 void* callback_data, rc_client_t* client) {
  Call* c = SDL_calloc(1, sizeof(Call));
  if(c == NULL) return;
  c->url = dup_or_null(request->url);
  c->post = dup_or_null(request->post_data);
  c->content_type = dup_or_null(request->content_type);
  c->callback = callback;
  c->callback_data = callback_data;
  c->client = client;
  start_call(c);
}

// Answers back to rcheevos, oldest first.
static void deliver(void) {
  if(g_lock == NULL) return;
  SDL_LockMutex(g_lock);
  Call* list = g_done;
  g_done = NULL;
  SDL_UnlockMutex(g_lock);
  Call* order = NULL;
  while(list) {
    Call* next = list->next;
    list->next = order;
    order = list;
    list = next;
  }
  while(order) {
    Call* c = order;
    order = c->next;
    rc_api_server_response_t r;
    memset(&r, 0, sizeof(r));
    r.body = c->body ? c->body : "";
    r.body_length = c->body_length;
    // No answer at all: rcheevos treats this code as "try again later".
    r.http_status_code = c->status ? c->status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    if(c->raw) c->raw(c->rawUser, c->body, c->status >= 200 && c->status < 300 ? c->body_length : 0);
    else if(g_client && c->client == g_client) c->callback(&r, c->callback_data);
    SDL_free(c->url);
    SDL_free(c->post);
    SDL_free(c->content_type);
    SDL_free(c->body);
    SDL_free(c);
  }
}

// ---- The client ----------------------------------------------------------------------------

// The SNES game's RAM is at address 0 (128 KiB); the cartridge RAM after it isn't used.
static uint32_t RC_CCONV read_memory(uint32_t address, uint8_t* buffer, uint32_t num_bytes, rc_client_t* client) {
  (void) client;
  if(g_md) {
    // The Mega Drive's 64 KiB at address 0. The achievement sets are written for the RAM as
    // emulators on PCs keep it: the two bytes of every 16-bit word the other way round.
    if(g_wram == NULL || address >= 0x10000) return 0;
    if(num_bytes > 0x10000 - address) num_bytes = 0x10000 - address;
    for(uint32_t i = 0; i < num_bytes; i++) buffer[i] = g_wram[(address + i) ^ 1];
    return num_bytes;
  }
  if(g_wram == NULL || address >= 0x20000) return 0;
  if(num_bytes > 0x20000 - address) num_bytes = 0x20000 - address;
  memcpy(buffer, g_wram + address, num_bytes);
  return num_bytes;
}

// The app's language for these messages (the achievements' own texts come from the server,
// in English): the debug font has no accents, so the Portuguese avoids them.
bool cheevos_portuguese;
#define T(en, pt) (cheevos_portuguese ? (pt) : (en))

static void RC_CCONV event_handler(const rc_client_event_t* e, rc_client_t* client) {
  (void) client;
  switch(e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
      popup(e->achievement->title, e->achievement->description, e->achievement->points, true);
      break;
    case RC_CLIENT_EVENT_GAME_COMPLETED: {
      const rc_client_game_t* g = rc_client_get_game_info(g_client);
      popup(T("Game mastered!", "Jogo dominado!"), g ? g->title : "", 0, false);
      break;
    }
    case RC_CLIENT_EVENT_SERVER_ERROR:
      popup(T("RetroAchievements error", "Erro do RetroAchievements"), e->server_error && e->server_error->error_message ? e->server_error->error_message : "", 0, false);
      break;
    case RC_CLIENT_EVENT_DISCONNECTED:
      popup("RetroAchievements", T("Offline: unlocks will be sent when the connection is back", "Sem internet: as conquistas serao enviadas quando ela voltar"), 0, false);
      break;
    case RC_CLIENT_EVENT_RECONNECTED:
      popup("RetroAchievements", T("Back online: unlocks sent", "De volta online: conquistas enviadas"), 0, false);
      break;
    default:
      break;
  }
}

static char g_hash[33];
void cheevos_stop(void);

static int g_game_state;
static char g_game_error[200];
static uintptr_t g_load_generation;
static rc_client_async_handle_t* g_load_handle;
static int g_login_state;
static char g_login_error[200];

static void RC_CCONV game_loaded(int result, const char* error, rc_client_t* client, void* userdata) {
  if((uintptr_t) userdata != g_load_generation) return;  // a game asked for before
  g_load_handle = NULL;
  if(result != RC_OK) {
    g_game_state = result == RC_NO_GAME_LOADED ? CHEEVOS_GAME_NO_SET : CHEEVOS_GAME_ERROR;
    snprintf(g_game_error, sizeof(g_game_error), "%s", error ? error : "");
    popup("RetroAchievements", result == RC_NO_GAME_LOADED ? T("This ROM has no achievements", "Esta ROM nao tem conquistas") : (error ? error : T("Could not load the achievements", "Falha ao carregar as conquistas")), 0, false);
    return;
  }
  g_game_loaded = true;
  rc_client_user_game_summary_t s;
  rc_client_get_user_game_summary(client, &s);
  g_game_state = s.num_core_achievements ? CHEEVOS_GAME_LOADED : CHEEVOS_GAME_NO_SET;
  const rc_client_game_t* g = rc_client_get_game_info(client);
  char text[160];
  if(s.num_core_achievements == 0) snprintf(text, sizeof(text), "%s", T("No achievements yet for this game", "Ainda sem conquistas para este jogo"));
  else snprintf(text, sizeof(text), T("%u of %u achievements unlocked (casual mode)", "%u de %u conquistas desbloqueadas (modo casual)"), s.num_unlocked_achievements, s.num_core_achievements);
  popup(g ? g->title : "RetroAchievements", text, 0, false);
}

static void load_if_ready(void) {
  if(g_client && g_hash[0] && rc_client_get_user_info(g_client) && !g_game_loaded && g_load_handle == NULL) {
    g_game_state = CHEEVOS_GAME_LOADING;
    g_load_handle = rc_client_begin_load_game(g_client, g_hash, game_loaded, (void*) g_load_generation);
  }
}

static void RC_CCONV logged_in(int result, const char* error, rc_client_t* client, void* userdata) {
  (void) userdata;
  if(result != RC_OK) {
    g_login_state = CHEEVOS_LOGIN_FAILED;
    snprintf(g_login_error, sizeof(g_login_error), "%s", error ? error : "");
    if(g_game_state == CHEEVOS_GAME_LOADING) {
      g_game_state = CHEEVOS_GAME_ERROR;
      snprintf(g_game_error, sizeof(g_game_error), "%s", error ? error : "");
    }
    popup(T("RetroAchievements: login failed", "RetroAchievements: falha no login"), error ? error : T("Log in again in the launcher", "Entre de novo pelo launcher"), 0, false);
    return;
  }
  const rc_client_user_t* u = rc_client_get_user_info(client);
  char text[160];
  snprintf(text, sizeof(text), T("Logged in as %s", "Conectado como %s"), u && u->display_name ? u->display_name : "");
  popup("RetroAchievements", text, 0, false);
  g_login_state = CHEEVOS_LOGIN_DONE;
  load_if_ready();
}

static bool create_client(const char* os) {
  if(g_client) cheevos_stop();  // a new login
  g_game_loaded = false;
  g_load_handle = NULL;
  g_load_generation++;
  setup();
  g_client = rc_client_create(read_memory, server_call);
  if(g_client == NULL) return false;
  // Ports may only unlock in casual mode, and never send hardcore unlocks.
  rc_client_set_hardcore_enabled(g_client, 0);
  rc_client_set_event_handler(g_client, event_handler);
  char clause[128] = "";
  rc_client_get_user_agent_clause(g_client, clause, sizeof(clause));
  snprintf(g_user_agent, sizeof(g_user_agent), "%s/%s (%s) %s", TG_CHEEVOS_CLIENT, TG_CHEEVOS_VERSION, os && os[0] ? os : "Unknown", clause);
  return true;
}

void cheevos_start(const char* user, const char* token, const char* os) {
  if(user == NULL || token == NULL || !user[0] || !token[0]) return;
  g_hash[0] = 0;
  g_game_state = CHEEVOS_GAME_NONE;
  if(!create_client(os)) return;
  g_login_state = CHEEVOS_LOGIN_WAITING;
  rc_client_begin_login_with_token(g_client, user, token, logged_in, NULL);
}

void cheevos_login(const char* user, const char* password, const char* os) {
  if(user == NULL || password == NULL || !user[0] || !password[0]) return;
  if(!create_client(os)) return;  // the game's hash (if any) stays, to load once logged in
  g_login_state = CHEEVOS_LOGIN_WAITING;
  g_login_error[0] = 0;
  rc_client_begin_login_with_password(g_client, user, password, logged_in, NULL);
}

int cheevos_login_state(char* error, size_t size) {
  if(error && size) snprintf(error, size, "%s", g_login_error);
  return g_login_state;
}

const char* cheevos_user_name(void) {
  const rc_client_user_t* u = g_client ? rc_client_get_user_info(g_client) : NULL;
  return u ? u->username : NULL;
}

const char* cheevos_token(void) {
  const rc_client_user_t* u = g_client ? rc_client_get_user_info(g_client) : NULL;
  return u ? u->token : NULL;
}

int cheevos_score(void) {
  const rc_client_user_t* u = g_client ? rc_client_get_user_info(g_client) : NULL;
  return u ? (int) u->score_softcore : -1;
}

bool cheevos_read_login(const char* path, char* user, size_t userSize, char* token, size_t tokenSize) {
  user[0] = token[0] = 0;
  char* text = path && path[0] ? SDL_LoadFile(path, NULL) : NULL;
  if(text == NULL) return false;
  for(char* line = text; line && *line; ) {
    char* next = strpbrk(line, "\r\n");
    if(next) { *next++ = 0; while(*next == '\r' || *next == '\n') next++; }
    if(strncmp(line, "user ", 5) == 0) snprintf(user, userSize, "%s", line + 5);
    else if(strncmp(line, "token ", 6) == 0) snprintf(token, tokenSize, "%s", line + 6);
    line = next;
  }
  SDL_free(text);
  return user[0] && token[0];
}

bool cheevos_write_login(const char* path, const char* user, const char* token) {
  FILE* f = path && path[0] ? fopen(path, "w") : NULL;
  if(f == NULL) return false;
  fprintf(f, "user %s\ntoken %s\n", user, token);
  fclose(f);
  return true;
}

int cheevos_game_state(char* error, size_t size) {
  if(error && size) snprintf(error, size, "%s", g_game_error);
  return g_game_state;
}

int cheevos_list(CheevosAch* out, int max) {
  if(g_client == NULL || !g_game_loaded) return 0;
  rc_client_achievement_list_t* list = rc_client_create_achievement_list(g_client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE,
                                                                         RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
  if(list == NULL) return 0;
  int n = 0;
  for(uint32_t b = 0; b < list->num_buckets; b++) {
    const rc_client_achievement_bucket_t* bucket = &list->buckets[b];
    for(uint32_t i = 0; i < bucket->num_achievements && n < max; i++) {
      const rc_client_achievement_t* a = bucket->achievements[i];
      CheevosAch* o = &out[n++];
      memset(o, 0, sizeof(*o));
      o->id = a->id;
      snprintf(o->title, sizeof(o->title), "%s", a->title);
      snprintf(o->description, sizeof(o->description), "%s", a->description);
      o->points = a->points;
      o->unlocked = a->unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
      rc_client_achievement_get_image_url(a, o->unlocked ? RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED : RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE,
                                          o->badge, sizeof(o->badge));
    }
  }
  rc_client_destroy_achievement_list(list);
  return n;
}

void cheevos_load_game(const uint8_t* rom, size_t size, const uint8_t* ram, bool md) {
  g_wram = ram;
  g_md = md;
  if(g_client == NULL || rom == NULL) return;
  // Another game (the launcher's tabs): the one loaded or loading goes first.
  g_load_generation++;
  if(g_load_handle) { rc_client_abort_async(g_client, g_load_handle); g_load_handle = NULL; }
  if(g_game_loaded) { rc_client_unload_game(g_client); g_game_loaded = false; }
  g_game_state = CHEEVOS_GAME_LOADING;
  g_game_error[0] = 0;
  // The hash, for both consoles: the MD5 of the ROM without a copier header.
  md5_state_t md5;
  md5_byte_t digest[16];
  md5_init(&md5);
  md5_append(&md5, rom, (int) size);
  md5_finish(&md5, digest);
  for(int i = 0; i < 16; i++) snprintf(g_hash + 2 * i, 3, "%02x", digest[i]);
  load_if_ready();
}

void cheevos_frame(void) {
  deliver();
  if(g_client) rc_client_do_frame(g_client);
}

void cheevos_idle(void) {
  deliver();
  if(g_client) rc_client_idle(g_client);
}

void cheevos_reset(void) {
  if(g_client) rc_client_reset(g_client);
}

bool cheevos_active(void) { return g_client != NULL && g_game_loaded; }

void cheevos_stop(void) {
  if(g_client == NULL) return;
  rc_client_t* c = g_client;
  g_client = NULL;  // answers still on their way are dropped
  g_game_loaded = false;
  g_load_handle = NULL;
  g_game_state = CHEEVOS_GAME_NONE;
  g_login_state = CHEEVOS_LOGIN_NONE;
  rc_client_destroy(c);
}
