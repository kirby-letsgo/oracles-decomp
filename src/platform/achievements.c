#include "platform/achievements.h"
#include "core/gb.h"
#include "platform/achievement_cache.h"
#include "sync/sha256.h"
#include <rc_api_runtime.h>
#include <time.h>
#include "sync/http.h"
#include <SDL3/SDL.h>
#include <rc_client.h>
#include <rc_consoles.h>
#include <rc_hash.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

static rc_client_t *client;
static GB *game;
static char game_hash[33], token_path[1152], agent[160];
static void (*notify_status)(const char *, uint32_t);
static void notify_user(const char *msg) { notify_status(msg, 0); }
static bool login_failed, signing_in, loading, ready, cheated, retry;
static Uint64 refresh_at;
static char cache_dir[1024];
static bool offline, local_login, closing, sync_failed;
static unsigned account_generation;
static Uint64 upload_due;
static unsigned backoff;
static uint32_t uploading;
static AchievementList list = {.status = "Sign in to RetroAchievements."};

bool ra_hash(char out[33], const uint8_t *rom, size_t size) {
  rc_hash_iterator_t it;
  rc_hash_initialize_iterator(&it, "game.gbc", rom, size);
  bool ok = rc_hash_generate(out, RC_CONSOLE_GAMEBOY_COLOR, &it);
  rc_hash_destroy_iterator(&it);
  return ok;
}

// RA's GBC map exposes fixed banks even while the CPU pages another bank in.
// Reading the CPU bus directly would also apply LCD timing and I/O side effects.
static uint32_t RC_CCONV read_memory(uint32_t address, uint8_t *out, uint32_t size, rc_client_t *unused) {
  if (!game) return 0;
  for (uint32_t i = 0; i < size; i++, address++) {
    uint32_t a = address;
    if (a >= 0xe000 && a < 0xfe00) a -= 0x2000;
    if (a < 0x8000) {
      size_t offset = a < 0x4000 ? a : game->rom_bank * 0x4000u + (a & 0x3fff);
      if (offset >= game->rom_size) return i;
      out[i] = game->rom[offset];
    } else if (a < 0xa000) out[i] = game->vram[0][a-0x8000];
    else if (a < 0xc000 || a >= 0x16000) {
      size_t offset = a < 0xc000 ? a-0xa000 : a-0x14000;
      if (offset >= game->eram_size || offset >= sizeof game->eram) return i;
      out[i] = game->eram[offset];
    } else if (a < 0xe000) out[i] = game->wram[(a-0xc000)>>12][a & 4095];
    else if (a < 0xfea0) out[i] = game->oam[a-0xfe00];
    else if (a < 0xff00) return i;
    else if (a < 0xff80) out[i] = game->io[a-0xff00];
    else if (a < 0xffff) out[i] = game->hram[a-0xff80];
    else if (a == 0xffff) out[i] = game->ie;
    else out[i] = game->wram[2 + ((a-0x10000)>>12)][a & 4095];
  }
  return size;
}

typedef struct Request {
  struct Request *next;
  SDL_Thread *thread;
  SDL_AtomicInt done;
  char *url, *body, headers[320];
  rc_client_server_callback_t callback;
  void *data;
  HttpResponse response;
  uint32_t badge;
  unsigned set;
  char image_path[1200];
  bool cache_only;
  SDL_Surface *image;
  unsigned generation;
  char hash[33];
} Request;

static Request *requests;
// Badge surfaces belong to the current set, even when the list is reordered.
// The game window and the desktop companion each need their own textures.
typedef struct {
  uint32_t id;
  Uint64 retry_at;
  SDL_Surface *color, *gray;
  SDL_Texture *textures[2];
  bool earned[2];
} Badge;

static Badge *badges;
static int badge_count, in_flight;
static unsigned badge_set;
static uint32_t priority_badge;
static Uint64 next_download;

#if SDL_VERSION_ATLEAST(3, 4, 0)
static SDL_Surface *decode_badge(const uint8_t *data, size_t size) {
  if (size < 24 || size > 1024*1024 || memcmp(data, "\x89PNG\r\n\x1a\n", 8)) return NULL;
  // Bound the decoded dimensions before handing an external image to SDL.
  Uint32 w, h;
  memcpy(&w, data+16, 4);
  memcpy(&h, data+20, 4);
  if (SDL_Swap32BE(w) > 512 || SDL_Swap32BE(h) > 512) return NULL;
  SDL_Surface *png = SDL_LoadPNG_IO(SDL_IOFromConstMem(data, size), true);
  if (!png) return NULL;
  SDL_Surface *icon = SDL_CreateSurface(RA_BADGE_SIZE, RA_BADGE_SIZE, SDL_PIXELFORMAT_ARGB8888);
  SDL_SetSurfaceBlendMode(png, SDL_BLENDMODE_NONE);
  if (icon && !SDL_BlitSurfaceScaled(png, NULL, icon, NULL, SDL_SCALEMODE_NEAREST)) {
    SDL_DestroySurface(icon);
    icon = NULL;
  }
  SDL_DestroySurface(png);
  return icon;
}

static void fetch_badge(Request *r) {
  size_t size;
  uint8_t *data = SDL_LoadFile(r->image_path, &size);
  if (data) {
    r->image = decode_badge(data, size);
    SDL_free(data);
  }
  if (r->image || r->cache_only) return;
  HttpResponse *res = &r->response;
  if (!http_request("GET", r->url, r->headers, NULL, 0, res) || res->status != 200) return;
  r->image = decode_badge(res->body, res->size);
  if (r->image) SDL_SaveFile(r->image_path, res->body, res->size);
}
#endif

static int fetch(void *arg) {
  Request *r = arg;
#if SDL_VERSION_ATLEAST(3, 4, 0)
  if (r->badge) fetch_badge(r);
  else
#endif
  http_request(r->body ? "POST" : "GET", r->url, r->headers,
               (const uint8_t *)r->body, r->body ? strlen(r->body) : 0, &r->response);
  SDL_SetAtomicInt(&r->done, 1);
  return 0;
}

static bool send_request(const char *url, const char *post, const char *type,
                         rc_client_server_callback_t callback, void *data, uint32_t badge) {
  Request *r = calloc(1, sizeof *r);
  if (!r) return false;
  r->callback = callback;
  r->data = data;
  r->badge = badge;
  if (badge) {
    char digest[65];
    sha256_hex((const uint8_t *)url, strlen(url), digest);
    snprintf(r->image_path, sizeof r->image_path, "%sra-badge-%s.png", cache_dir, digest);
    r->set = badge_set;
    r->cache_only = offline;
  }
  r->generation = account_generation;
  SDL_strlcpy(r->hash, game_hash, sizeof r->hash);
  r->url = SDL_strdup(url);
  if (post) r->body = SDL_strdup(post);
  snprintf(r->headers, sizeof r->headers, "User-Agent: %s\n%s%s", agent, type ? "Content-Type: " : "", type ? type : "");
  if (r->url && (!post || r->body)) r->thread = SDL_CreateThread(fetch, "achievements", r);
  if (!r->thread) {
    SDL_free(r->url);
    SDL_free(r->body);
    free(r);
    return false;
  }
  r->next = requests;
  requests = r;
  return true;
}

// Keep the live rc_client callbacks until the server acknowledges the unlock.
// After a restart only the journal remains. Rebuild the request with the
// current account token and the original elapsed time using rcheevos itself.
typedef struct Deferred {
  struct Deferred *next;
  uint32_t id;
  rc_client_server_callback_t callback;
  void *data;
} Deferred;
static Deferred *deferred;

static bool unavailable(int status) {
  return status <= 0 || status == 408 || status == 429 || status >= 500;
}

static void postpone(void) {
  backoff = backoff ? SDL_min(120, backoff*2) : 1;
  upload_due = SDL_GetTicks() + 1000*backoff;
}

static void RC_CCONV uploaded(const rc_api_server_response_t *response, void *data) {
  uint32_t id = uploading;
  uploading = 0;
  refresh_at = 0;
  rc_api_award_achievement_response_t result;
  int code = rc_api_process_award_achievement_server_response(&result, response);
  bool duplicate = result.response.error_message &&
                   !strncmp(result.response.error_message, "User already has", 16);
  bool accepted = response->http_status_code == 200 && code == RC_OK && result.response.succeeded &&
                  (result.awarded_achievement_id == id || (duplicate && !result.awarded_achievement_id));
  bool rejected = !unavailable(response->http_status_code) && result.response.error_message && !accepted;
  rc_api_destroy_award_achievement_response(&result);
  if (!accepted) {
    if (rejected) {
      if (!sync_failed) notify_user("Achievement sync failed");
      ra_cache_rejected(id);
      sync_failed = true;
    } else {
      if (!offline) notify_user("Offline. Unlocks pending");
      offline = true;
    }
    postpone();
    return;
  }
  if (!ra_cache_confirm(id)) notify_user("Could not save achievement cache");
  Deferred **link = &deferred;
  while (*link) {
    Deferred *d = *link;
    if (d->id != id) { link = &d->next; continue; }
    *link = d->next;
    d->callback(response, d->data);
    free(d);
  }
  if (!sync_failed && (backoff || offline) && !ra_cache_next()) notify_user("Achievements synced");
  offline = false;
  backoff = 0;
  upload_due = SDL_GetTicks()+250;
}

static void sync_unlocks(void) {
  if (closing || ra_busy() || uploading || SDL_GetTicks() < upload_due) return;
  const RaUnlock *e = ra_cache_next();
  const rc_client_user_t *user = rc_client_get_user_info(client);
  if (!e || !user) return;
  // Match the service's 14-day backdating window before rcheevos signs the request.
  int64_t elapsed = (int64_t)time(NULL) - e->when;
  rc_api_award_achievement_request_t params = {
    .username = user->username, .api_token = user->token, .achievement_id = e->id,
    .hardcore = 0, .game_hash = e->hash, .seconds_since_unlock = (uint32_t)SDL_clamp(elapsed, 0, 14*24*60*60)
  };
  rc_api_request_t request;
  if (rc_api_init_award_achievement_request(&request, &params) != RC_OK) { postpone(); return; }
  if (send_request(request.url, request.post_data, request.content_type, uploaded, NULL, 0))
    uploading = e->id;
  else postpone();
  rc_api_destroy_request(&request);
}

static void close_account(void) {
  account_generation++;
  uploading = backoff = 0;
  upload_due = 0;
  local_login = offline = sync_failed = false;
  ra_cache_close();
  // Release the old client's callbacks without letting its retry timer
  // submit anything under the next account.
  const char msg[] = "{\"Success\":false,\"Error\":\"Session ended\"}";
  rc_api_server_response_t cancelled = {msg, sizeof msg-1, 400};
  while (deferred) {
    Deferred *d = deferred;
    deferred = d->next;
    d->callback(&cancelled, d->data);
    free(d);
  }
}

static bool starts_with(const char *form, const char *prefix) {
  return strncmp(form, prefix, strlen(prefix)) == 0;
}

static void RC_CCONV server_call(const rc_api_request_t *req, rc_client_server_callback_t callback,
                                 void *data, rc_client_t *c) {
  const char *form = req->post_data;
  if (form && starts_with(form, "r=awardachievement&")) {
    const char *field = strstr(form, "&a=");
    unsigned id = 0;
    if (field && sscanf(field, "&a=%u", &id) == 1 && id && strstr(form, "&h=0&")) {
      if (!ra_cache_record(game_hash, id, time(NULL))) notify_user("Could not save pending unlock");
      Deferred *d = malloc(sizeof *d);
      if (d && ra_cache_pending(id)) {
        *d = (Deferred){deferred, id, callback, data};
        deferred = d;
        sync_unlocks();
        return;
      }
      free(d);
    }
  }
  if (!send_request(req->url, form, req->content_type, callback, data, 0)) {
    rc_api_server_response_t failure = {"Connection failed", 17, RC_API_SERVER_RESPONSE_CLIENT_ERROR};
    callback(&failure, data);
  }
}

// Offline access is restricted to a previously verified token on this device.
// Never turn an explicit server denial or a password attempt into a login.
static char *cached_login(void) {
  char name[128], token[256];
  FILE *f = fopen(token_path, "r");
  if (!f) return NULL;
  bool valid = fscanf(f, "%127s %255s", name, token) == 2;
  fclose(f);
  if (!valid || strpbrk(name, "\"\\") || strpbrk(token, "\"\\") ||
      !ra_cache_open(cache_dir, name, token, false)) return NULL;
  char *json = NULL;
  SDL_asprintf(&json, "{\"Success\":true,\"User\":\"%s\",\"Token\":\"%s\"}", name, token);
  return json;
}

static void deliver(Request *r, rc_api_server_response_t response) {
  if (r->callback == uploaded) {
    if (r->generation == account_generation) uploaded(&response, NULL);
    return;
  }
  char *cached = NULL;
  if (!closing && r->generation == account_generation && r->body) {
    bool down = unavailable(response.http_status_code);
    if (down && starts_with(r->body, "r=login2&") && strstr(r->body, "&t=")) {
      cached = cached_login();
      if (cached) {
        local_login = offline = true;
        response = (rc_api_server_response_t){cached, strlen(cached), 200};
      }
    } else if (r->hash[0] && (down || response.http_status_code == 200)) {
      bool ok = true;
      if (starts_with(r->body, "r=achievementsets&"))
        ok = ra_cache_sets(r->hash, &response, down, &cached);
      else if (starts_with(r->body, "r=startsession&"))
        ok = ra_cache_session(r->hash, &response, down, &cached);
      else if (!starts_with(r->body, "r=ping&")) goto done;
      offline = down;
      if (!ok && !down) notify_user("Could not save achievement cache");
    }
  }
done:
  r->callback(&response, r->data);
  SDL_free(cached);
}

static Badge *find_badge(uint32_t id) {
  for (int i = 0; i < badge_count; i++)
    if (badges[i].id == id) return &badges[i];
  return NULL;
}

void ra_release_textures(SDL_Renderer *renderer) {
  for (int i = 0; i < badge_count; i++) {
    for (int j = 0; j < 2; j++) {
      SDL_Texture *t = badges[i].textures[j];
      if (t && (!renderer || SDL_GetRendererFromTexture(t) == renderer)) {
        SDL_DestroyTexture(t);
        badges[i].textures[j] = NULL;
      }
    }
  }
}

static void clear_badges(void) {
  ra_release_textures(NULL);
  for (int i = 0; i < badge_count; i++) {
    SDL_DestroySurface(badges[i].color);
    SDL_DestroySurface(badges[i].gray);
  }
  free(badges);
  badges = NULL;
  badge_count = 0;
  priority_badge = 0;
  next_download = 0;
  badge_set++;
}

static void load_badges(void) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
  Uint64 now = SDL_GetTicks();
  if (!ready || !badge_count || in_flight >= 2 || now < next_download) return;
  Badge *b = find_badge(priority_badge);
  priority_badge = 0;
  if (!b || b->color || b->retry_at > now) {
    b = NULL;
    for (int i = 0; i < badge_count; i++) {
      if (!badges[i].color && badges[i].retry_at <= now) { b = &badges[i]; break; }
    }
  }
  if (!b) return;
  const rc_client_achievement_t *a = rc_client_get_achievement_info(client, b->id);
  char url[512];
  b->retry_at = UINT64_MAX;
  // Cache the color version even when locked so an offline unlock has its art.
  if (!a || rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED,
      url, sizeof url) != RC_OK || strncmp(url, "https://", 8)) return;
  if (send_request(url, NULL, NULL, NULL, NULL, b->id)) in_flight++;
  else b->retry_at = now + 30000;
#endif
}

SDL_Surface *ra_badge(uint32_t id, bool earned) {
  Badge *b = find_badge(id);
  if (!b || !b->color) return NULL;
  if (earned) return b->color;
  if (!b->gray) {
    b->gray = SDL_DuplicateSurface(b->color);
    if (!b->gray) return NULL;
    for (int y = 0; y < b->gray->h; y++) {
      Uint32 *row = (Uint32 *)((Uint8 *)b->gray->pixels + y*b->gray->pitch);
      for (int x = 0; x < b->gray->w; x++) {
        Uint32 pix = row[x];
        Uint32 gray = (77*((pix>>16)&255) + 150*((pix>>8)&255) + 29*(pix&255)) >> 8;
        row[x] = (pix & 0xff000000) | gray*0x010101;
      }
    }
  }
  return b->gray;
}

SDL_Texture *ra_badge_texture(SDL_Renderer *renderer, uint32_t id, bool earned) {
  Badge *b = find_badge(id);
  if (!b || !renderer) return NULL;
  if (!b->color) {
    if (!priority_badge && !b->retry_at) priority_badge = id;
    return NULL;
  }
  int slot = -1;
  for (int j = 0; j < 2; j++) {
    if (!b->textures[j]) slot = j;
    else if (SDL_GetRendererFromTexture(b->textures[j]) == renderer) { slot = j; break; }
  }
  if (slot < 0) return NULL;
  if (b->textures[slot] && b->earned[slot] == earned) return b->textures[slot];
  SDL_Surface *image = ra_badge(id, earned);
  if (!image) return NULL;
  SDL_DestroyTexture(b->textures[slot]);
  b->earned[slot] = earned;
  b->textures[slot] = SDL_CreateTextureFromSurface(renderer, image);
  return b->textures[slot];
}

static void complete(Request *r) {
  SDL_WaitThread(r->thread, NULL);
  HttpResponse *res = &r->response;
  if (r->callback) {
    rc_api_server_response_t response = {res->body ? (const char *)res->body : "", res->size,
        res->status ? res->status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR};
    deliver(r, response);
  } else {
    in_flight--;
    Badge *b = r->set == badge_set ? find_badge(r->badge) : NULL;
    if (b) {
      b->color = r->image;
      if (!b->color) b->retry_at = SDL_GetTicks() + (r->cache_only ? 30000 : 120000);
      if (res->status == 429 || (!r->cache_only && !b->color && !res->status))
        next_download = SDL_GetTicks() + 30000;
    } else SDL_DestroySurface(r->image);
  }
  http_response_free(res);
  SDL_free(r->url);
  SDL_free(r->body);
  free(r);
}

static void refresh(void) {
  rc_client_achievement_list_t *all = rc_client_create_achievement_list(client,
      RC_CLIENT_ACHIEVEMENT_CATEGORY_PROMOTED, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
  if (!all) return;
  int count = 0;
  for (unsigned b = 0; b < all->num_buckets; b++) count += all->buckets[b].num_achievements;
  if (count != list.count) {
    free(list.items);
    list.items = count ? calloc(count, sizeof *list.items) : NULL;
    list.count = list.items ? count : 0;
  }
  list.earned = 0;
  int n = 0;
  for (unsigned b = 0; b < all->num_buckets && list.items; b++) {
    const rc_client_achievement_bucket_t *bucket = &all->buckets[b];
    for (unsigned i = 0; i < bucket->num_achievements; i++) {
      const rc_client_achievement_t *a = bucket->achievements[i];
      Achievement *item = &list.items[n++];
      item->id = a->id;
      item->points = a->points;
      item->earned = a->unlocked != 0;
      item->pending = ra_cache_pending(a->id);
      item->unsupported = a->state == RC_CLIENT_ACHIEVEMENT_STATE_DISABLED;
      list.earned += item->earned;
      SDL_strlcpy(item->title, a->title, sizeof item->title);
      SDL_strlcpy(item->description, a->description, sizeof item->description);
      SDL_strlcpy(item->progress, a->measured_progress, sizeof item->progress);
    }
  }
  rc_client_destroy_achievement_list(all);
#if SDL_VERSION_ATLEAST(3, 4, 0)
  if (list.count && !badges) {
    badges = calloc(list.count, sizeof *badges);
    if (badges) {
      badge_count = list.count;
      for (int i = 0; i < badge_count; i++) badges[i].id = list.items[i].id;
    }
  }
#endif
  if (list.count) snprintf(list.status, sizeof list.status, "%d / %d earned%s", list.earned, list.count,
      sync_failed ? " - Sync failed" : offline ? " - Offline" : ra_cache_next() ? " - Pending" : "");
  else SDL_strlcpy(list.status, "No achievements available.", sizeof list.status);
  refresh_at = SDL_GetTicks() + 500;
}

static void RC_CCONV event_handler(const rc_client_event_t *event, rc_client_t *c) {
  if (closing) return;
  if (event->type == RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED) {
    char msg[160];
    snprintf(msg, sizeof msg, "Earned  %s", event->achievement->title);
    priority_badge = event->achievement->id;
    notify_status(msg, priority_badge);
    refresh_at = 0;
  } else if (event->type == RC_CLIENT_EVENT_DISCONNECTED) notify_user("Offline. Retrying unlocks");
  else if (event->type == RC_CLIENT_EVENT_RECONNECTED) notify_user("Achievements synced");
  else if (event->type == RC_CLIENT_EVENT_SERVER_ERROR) notify_user("Achievement request failed");
}

void ra_poll(void) {
  if (!client) return;
  Request **link = &requests;
  while (*link) {
    Request *r = *link;
    if (!SDL_GetAtomicInt(&r->done)) { link = &r->next; continue; }
    *link = r->next;
    complete(r);
  }
  rc_client_idle(client);
  sync_unlocks();
  if (ready && SDL_GetTicks() >= refresh_at) refresh();
  load_badges();
}

void ra_frame(void) { if (ready) rc_client_do_frame(client); }
// Keep the portable state format intact. Only restore progress from the same
// local account and exact state, even after an import, undo or sync.
static char pending_state[1300];

static bool state_key(const char *path, Uint32 *key) {
  size_t size;
  void *bytes = SDL_LoadFile(path, &size);
  if (!bytes) return false;
  const char *name = ra_username();
  Uint32 crc = SDL_crc32(0, name, strlen(name));
  crc = SDL_crc32(crc, game_hash, strlen(game_hash));
  *key = SDL_crc32(crc, bytes, size);
  SDL_free(bytes);
  return true;
}

void ra_save(const char *path) {
  char sidecar[1400];
  snprintf(sidecar, sizeof sidecar, "%s.ra", path);
  SDL_RemovePath(sidecar);
  if (!ready) return;
  size_t len = rc_client_progress_size(client);
  Uint32 key;
  if (!len || !state_key(path, &key)) return;
  uint8_t *data = malloc(sizeof key + len);
  if (!data) return;
  memcpy(data, &key, sizeof key);
  if (rc_client_serialize_progress_sized(client, data + sizeof key, len) == RC_OK)
    SDL_SaveFile(sidecar, data, sizeof key + len);
  free(data);
}

void ra_restore(const char *path) {
  if (!ready) {
    if (loading || signing_in) SDL_strlcpy(pending_state, path, sizeof pending_state);
    return;
  }
  char sidecar[1400];
  snprintf(sidecar, sizeof sidecar, "%s.ra", path);
  size_t len;
  uint8_t *data = SDL_LoadFile(sidecar, &len);
  Uint32 key;
  if (!data || len <= sizeof key || !state_key(path, &key) || memcmp(data, &key, sizeof key) ||
      rc_client_deserialize_progress_sized(client, data + sizeof key, len - sizeof key) != RC_OK)
    rc_client_reset(client);
  SDL_free(data);
  refresh_at = 0;
}
const AchievementList *ra_list(void) { return &list; }
bool ra_busy(void) { return signing_in || loading; }
bool ra_can_retry(void) { return retry; }

const char *ra_username(void) {
  const rc_client_user_t *user = client ? rc_client_get_user_info(client) : NULL;
  return user ? user->username : NULL;
}

static void unload(void) {
  loading = ready = retry = false;
  if (client) rc_client_unload_game(client);
  clear_badges();
  free(list.items);
  list.items = NULL;
  list.count = list.earned = 0;
}

static void RC_CCONV loaded(int result, const char *error, rc_client_t *c, void *data) {
  loading = false;
  if (result == RC_OK) {
    ready = true;
    if (pending_state[0]) ra_restore(pending_state);
    pending_state[0] = 0;
    refresh();
  } else {
    retry = true;
    SDL_strlcpy(list.status, result == RC_NO_GAME_LOADED ? "Unsupported ROM." :
                offline ? "Connect once to cache achievements for this game." : "Could not load achievements.", sizeof list.status);
    notify_user(list.status);
  }
}

void ra_retry(void) {
  if (!client || ra_busy()) return;
  unload();
  if (!ra_username()) {
    if (!login_failed) SDL_strlcpy(list.status, "Sign in to RetroAchievements.", sizeof list.status);
  }
  else if (!game) SDL_strlcpy(list.status, "Start a game to track achievements.", sizeof list.status);
  else if (cheated) SDL_strlcpy(list.status, "Cheats used. Tracking paused until you leave the game.", sizeof list.status);
  else if (!game_hash[0]) {
    SDL_strlcpy(list.status, "Use Add ROM once with the original file to enable achievements.", sizeof list.status);
    notify_user("Use Add ROM for achievements");
  } else {
    loading = true;
    SDL_strlcpy(list.status, "Loading achievements...", sizeof list.status);
    rc_client_begin_load_game(client, game_hash, loaded, NULL);
  }
}

void ra_start(GB *gb, const char *dir) {
  game = gb;
  cheated = false;
  game_hash[0] = 0;
  char path[1300], line[512];
  snprintf(path, sizeof path, "%s/manifest.txt", dir);
  FILE *f = fopen(path, "r");
  if (f) {
    while (fgets(line, sizeof line, f)) {
      if (sscanf(line, "ra_hash %32[0-9a-f]", game_hash) == 1 && strlen(game_hash) == 32) break;
      game_hash[0] = 0;
    }
    fclose(f);
  }
  ra_retry();
}

void ra_end(void) {
  game = NULL;
  pending_state[0] = 0;
  unload();
  if (ra_username()) SDL_strlcpy(list.status, "Start a game to track achievements.", sizeof list.status);
}

void ra_cheated(void) {
  if (cheated) return;
  cheated = true;
  if (ra_username()) {
    unload();
    SDL_strlcpy(list.status, "Cheats used. Tracking paused until you leave the game.", sizeof list.status);
    notify_user("Cheats paused achievements");
  }
}

static bool remember(const rc_client_user_t *user) {
  char tmp[1200];
  snprintf(tmp, sizeof tmp, "%s.tmp", token_path);
  FILE *f = fopen(tmp, "w");
  if (!f) return false;
#ifndef _WIN32
  if (fchmod(fileno(f), 0600) != 0) { fclose(f); SDL_RemovePath(tmp); return false; }
#endif
  bool ok = fprintf(f, "%s\n%s\n", user->username, user->token) > 0;
  ok = fclose(f) == 0 && ok && SDL_RenamePath(tmp, token_path);
  if (!ok) SDL_RemovePath(tmp);
  return ok;
}

static void RC_CCONV logged_in(int result, const char *error, rc_client_t *c, void *data) {
  signing_in = false;
  login_failed = result != RC_OK;
  if (result != RC_OK) {
    if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED)
      SDL_RemovePath(token_path);
    SDL_strlcpy(list.status, "Sign-in failed. Check your connection and account details.", sizeof list.status);
    notify_user("RetroAchievements sign-in failed");
    return;
  }
  const rc_client_user_t *user = rc_client_get_user_info(c);
  if (!local_login && !closing) {
    if (!remember(user)) notify_user("Signed in for this session only");
    if (!ra_cache_open(cache_dir, user->username, user->token, true)) notify_user("Offline cache unavailable");
  }
  ra_retry();
}

bool ra_login_failed(void) { return login_failed; }

void ra_login(const char *name, const char *password) {
  if (!client || ra_busy() || ra_username() || !*name || !*password) return;
  login_failed = false;
  signing_in = true;
  SDL_strlcpy(list.status, "Signing in...", sizeof list.status);
  rc_client_begin_login_with_password(client, name, password, logged_in, NULL);
}

void ra_logout(void) {
  pending_state[0] = 0;
  unload();
  closing = true;
  close_account();
  rc_client_logout(client);
  closing = false;
  SDL_RemovePath(token_path);
  ra_retry();
}

void ra_init(const char *folder, void (*notify)(const char *, uint32_t)) {
  login_failed = false;
  closing = false;
  SDL_strlcpy(cache_dir, folder, sizeof cache_dir);
  notify_status = notify;
  client = rc_client_create(read_memory, server_call);
  if (!client) return;
  rc_client_set_hardcore_enabled(client, 0);
  rc_client_set_allow_background_memory_reads(client, 0);
  rc_client_set_event_handler(client, event_handler);
  char clause[80];
  rc_client_get_user_agent_clause(client, clause, sizeof clause);
  snprintf(agent, sizeof agent, "Oracles-Decomp/%s (%s) %s", *ORACLES_VERSION ? ORACLES_VERSION : "0.0.0", SDL_GetPlatform(), clause);
  snprintf(token_path, sizeof token_path, "%sretroachievements.token", folder);
  FILE *f = fopen(token_path, "r");
  if (!f) return;
  char name[128], token[256];
  if (fscanf(f, "%127s %255s", name, token) == 2) {
    signing_in = true;
    SDL_strlcpy(list.status, "Signing in...", sizeof list.status);
    rc_client_begin_login_with_token(client, name, token, logged_in, NULL);
  }
  fclose(f);
}

void ra_shutdown(void) {
  if (!client) return;
  closing = true;
  ra_end();
  while (requests) {
    Request *r = requests;
    requests = r->next;
    complete(r);
  }
  close_account();
  rc_client_destroy(client);
  client = NULL;
}

void ra_edit(RaInput *m, SDL_Window *win, int field) {
  SDL_StopTextInput(win);
  m->editing = field;
  if (field < 0) return;
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, field ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN : SDL_TEXTINPUT_TYPE_TEXT_USERNAME);
  SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
  SDL_StartTextInputWithProperties(win, props);
  SDL_DestroyProperties(props);
}

bool ra_input(RaInput *m, SDL_Window *win, const SDL_Event *ev) {
  if (m->editing < 0) return false;
  char *text = m->editing ? m->password : m->name;
  size_t size = m->editing ? sizeof m->password : sizeof m->name;
  if (ev->type == SDL_EVENT_TEXT_INPUT) {
    if (strlen(text) + strlen(ev->text.text) < size) SDL_strlcat(text, ev->text.text, size);
    return true;
  }
  if (ev->type != SDL_EVENT_KEY_DOWN) return false;
  SDL_Scancode key = ev->key.scancode;
  if (key == SDL_SCANCODE_BACKSPACE) {
    size_t n = strlen(text);
    if (n) {
      do { n--; } while (n && ((unsigned char)text[n] & 0xc0) == 0x80);
      text[n] = 0;
    }
  } else if (key == SDL_SCANCODE_V && (ev->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
    char *paste = SDL_GetClipboardText();
    if (paste) {
      paste[strcspn(paste, "\r\n")] = 0;
      if (strlen(text) + strlen(paste) < size) SDL_strlcat(text, paste, size);
      SDL_free(paste);
    }
  } else if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_AC_BACK) {
    ra_edit(m, win, -1);
  } else if (key == SDL_SCANCODE_TAB || key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) {
    if (!m->editing) ra_edit(m, win, 1);
    else if (key == SDL_SCANCODE_TAB) ra_edit(m, win, 0);
    else ra_submit(m, win);
  }
  return true;
}

void ra_submit(RaInput *m, SDL_Window *win) {
  ra_edit(m, win, -1);
  if (!m->name[0] || !m->password[0]) {
    ra_edit(m, win, m->name[0] ? 1 : 0);
    return;
  }
  ra_login(m->name, m->password);
  SDL_memset(m->password, 0, sizeof m->password);
}
