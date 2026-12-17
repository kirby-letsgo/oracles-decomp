#include "platform/achievement_cache.h"
#include "sync/sha256.h"
#include <SDL3/SDL.h>
#include <rc_api_runtime.h>
#include <rc_api_user.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

// A single journal per account covers both games and all ROM revisions.
// ID 0 records that we have received a real session for this hash.
static RaUnlock entries[2048];
static int count;
static char prefix[1200];
static uint8_t key[32];
static bool active;

static bool write_file(const char *path, const void *data, size_t size) {
  char tmp[1350];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return false;
#ifndef _WIN32
  if (fchmod(fileno(f), 0600)) { fclose(f); SDL_RemovePath(tmp); return false; }
#endif
  bool ok = fwrite(data, 1, size, f) == size;
  ok = fclose(f) == 0 && ok && SDL_RenamePath(tmp, path);
  if (!ok) SDL_RemovePath(tmp);
  return ok;
}

// Authenticate the file name as well as the contents so a different ROM's
// definitions can't be substituted. This protects local data, not a hostile OS.
static bool mac(const char *name, const void *data, size_t size, uint8_t out[32]) {
  size_t n = strlen(name) + 1;
  uint8_t outer[96], *inner = malloc(64 + n + size);
  if (!inner) return false;
  for (int i = 0; i < 64; i++) {
    uint8_t k = i < 32 ? key[i] : 0;
    inner[i] = k ^ 0x36;
    outer[i] = k ^ 0x5c;
  }
  memcpy(inner + 64, name, n);
  memcpy(inner + 64 + n, data, size);
  sha256(inner, 64 + n + size, outer + 64);
  free(inner);
  sha256(outer, sizeof outer, out);
  return true;
}

static bool store(const char *name, const void *data, size_t size) {
  if (!active || size > 8*1024*1024) return false;
  char path[1300];
  snprintf(path, sizeof path, "%s.%s", prefix, name);
  uint8_t *buf = malloc(size + 32);
  if (!buf) return false;
  memcpy(buf + 32, data, size);
  bool ok = mac(name, data, size, buf) && write_file(path, buf, size + 32);
  free(buf);
  return ok;
}

static char *read_cache(const char *name) {
  char path[1300];
  snprintf(path, sizeof path, "%s.%s", prefix, name);
  SDL_PathInfo info;
  if (!active || !SDL_GetPathInfo(path, &info) || info.size < 32 || info.size > 8*1024*1024+32) return NULL;
  size_t size;
  char *buf = SDL_LoadFile(path, &size);
  uint8_t digest[32];
  if (!buf || size < 32 || !mac(name, buf+32, size-32, digest) || memcmp(buf, digest, 32)) {
    SDL_free(buf);
    return NULL;
  }
  return memmove(buf, buf+32, size-32+1);
}

void ra_cache_close(void) {
  active = false;
  count = 0;
  memset(key, 0, sizeof key);
}

bool ra_cache_open(const char *folder, const char *name, const char *token, bool online) {
  ra_cache_close();
  char user[65], path[1300], digest[65];
  sha256_hex((const uint8_t *)name, strlen(name), user);
  snprintf(prefix, sizeof prefix, "%sra-%s", folder, user);
  snprintf(path, sizeof path, "%s.key", prefix);
  // Keep the first login's derived local key across token rotation. Neither
  // credentials nor signed HTTP requests are written to the journal.
  size_t size;
  void *saved = SDL_LoadFile(path, &size);
  if (saved) {
    if (size == sizeof key) memcpy(key, saved, sizeof key);
    SDL_free(saved);
    if (size != sizeof key) return false;
  } else {
    if (!online || SDL_GetPathInfo(path, NULL)) return false;
    char seed[512];
    snprintf(seed, sizeof seed, "Oracles offline cache v1/%s/%s", name, token);
    sha256((uint8_t *)seed, strlen(seed), key);
    if (!write_file(path, key, sizeof key)) return false;
  }
  active = true;
  sha256_hex((const uint8_t *)token, strlen(token), digest);
  if (online) {
    if (!store("account", digest, 64)) { ra_cache_close(); return false; }
  } else {
    char *account = read_cache("account");
    bool match = account && !strcmp(account, digest);
    SDL_free(account);
    if (!match) { ra_cache_close(); return false; }
  }
  char *text = read_cache("unlocks");
  if (text) {
    for (char *p = text; p && *p && count < (int)SDL_arraysize(entries);) {
      RaUnlock *e = &entries[count];
      long long when;
      unsigned pending;
      if (sscanf(p, "%32[0-9a-f] %u %lld %u", e->hash, &e->id, &when, &pending) != 4 ||
          strlen(e->hash) != 32 || (pending && !e->id)) break;
      e->when = when;
      e->pending = pending != 0;
      e->rejected = false;
      count++;
      p = strchr(p, '\n');
      if (p) p++;
    }
    SDL_free(text);
  }
  return true;
}

static bool flush(void) {
  size_t size = (size_t)count*80+1, pos = 0;
  char *text = malloc(size);
  if (!text) return false;
  for (int i = 0; i < count; i++) {
    RaUnlock *e = &entries[i];
    pos += snprintf(text+pos, size-pos, "%s %u %lld %d\n", e->hash, e->id, (long long)e->when, e->pending);
  }
  bool ok = store("unlocks", text, pos);
  free(text);
  return ok;
}

static bool add(const char *hash, uint32_t id, int64_t when, bool pending) {
  if (count >= (int)SDL_arraysize(entries)) return false;
  RaUnlock *e = &entries[count++];
  SDL_strlcpy(e->hash, hash, sizeof e->hash);
  e->id = id;
  e->when = when;
  e->pending = pending;
  e->rejected = false;
  return true;
}

bool ra_cache_pending(uint32_t id) {
  for (int i = 0; i < count; i++)
    if (entries[i].pending && entries[i].id == id) return true;
  return false;
}

const RaUnlock *ra_cache_next(void) {
  for (int i = 0; i < count; i++)
    if (entries[i].pending && !entries[i].rejected) return &entries[i];
  return NULL;
}

bool ra_cache_record(const char *hash, uint32_t id, int64_t when) {
  if (ra_cache_pending(id)) return true;
  return add(hash, id, when, true) && flush();
}

// An explicit server refusal must not block later uploads. Keep the entry
// on disk, but wait until a new login before attempting it again.
void ra_cache_rejected(uint32_t id) {
  for (int i = 0; i < count; i++)
    if (entries[i].pending && entries[i].id == id) entries[i].rejected = true;
}

bool ra_cache_confirm(uint32_t id) {
  for (int i = 0; i < count; i++) {
    if (entries[i].pending && entries[i].id == id) {
      entries[i].pending = false;
      return flush();
    }
  }
  return true;
}

static bool replace(rc_api_server_response_t *r, char **owner, char *text) {
  if (!text) return false;
  *owner = text;
  *r = (rc_api_server_response_t){text, strlen(text), 200};
  return true;
}

bool ra_cache_sets(const char *hash, rc_api_server_response_t *response, bool offline, char **replacement) {
  if (offline) return replace(response, replacement, read_cache(hash));
  rc_api_fetch_game_sets_response_t sets;
  bool valid = rc_api_process_fetch_game_sets_server_response(&sets, response) == RC_OK &&
               sets.response.succeeded && sets.id && sets.num_sets;
  rc_api_destroy_fetch_game_sets_response(&sets);
  return !valid || store(hash, response->body, response->body_length);
}

// Merge outstanding local unlocks before rcheevos activates any triggers.
// For this casual-only client both types of server unlock count as earned.
bool ra_cache_session(const char *hash, rc_api_server_response_t *response, bool offline, char **replacement) {
  bool ok = true;
  if (!offline) {
    rc_api_start_session_response_t session;
    if (rc_api_process_start_session_server_response(&session, response) != RC_OK || !session.response.succeeded) {
      rc_api_destroy_start_session_response(&session);
      return true;
    }
    int kept = 0;
    for (int i = 0; i < count; i++)
      if (entries[i].pending || strcmp(hash, entries[i].hash)) entries[kept++] = entries[i];
    count = kept;
    ok = add(hash, 0, 0, false);
    for (int type = 0; type < 2; type++) {
      const rc_api_unlock_entry_t *items = type ? session.hardcore_unlocks : session.unlocks;
      uint32_t n = type ? session.num_hardcore_unlocks : session.num_unlocks;
      for (uint32_t i = 0; i < n; i++) {
        if (!ra_cache_pending(items[i].achievement_id))
          ok &= add(hash, items[i].achievement_id, items[i].when, false);
      }
    }
    rc_api_destroy_start_session_response(&session);
    ok &= flush();
    bool merge = false;
    for (int i = 0; i < count; i++)
      if (entries[i].pending && !strcmp(entries[i].hash, hash)) merge = true;
    if (!merge) return ok;
  }
  size_t size = (size_t)count*64 + 64;
  char *text = SDL_malloc(size);
  if (!text) return false;
  size_t pos = snprintf(text, size, "{\"Success\":true,\"Unlocks\":[");
  bool known = false, comma = false;
  for (int i = 0; i < count; i++) {
    RaUnlock *e = &entries[i];
    if (strcmp(e->hash, hash)) continue;
    if (!e->id) { known = true; continue; }
    pos += snprintf(text+pos, size-pos, "%s{\"ID\":%u,\"When\":%lld}", comma ? "," : "", e->id, (long long)e->when);
    comma = true;
  }
  if (!known) { SDL_free(text); return false; }
  snprintf(text+pos, size-pos, "]}");
  return replace(response, replacement, text) && ok;
}
