// Exercise the real rcheevos runtime with a local service fixture. No credentials or network.
#include "unit.h"
#include "platform/achievements.h"
#include "core/gb.h"
#include "sync/http.h"
#include <SDL3/SDL.h>

static SDL_AtomicInt awards, token_logins, disconnected, denied, delayed;
static int notices;
#if SDL_VERSION_ATLEAST(3, 4, 0)
static SDL_AtomicInt badge_downloads;
#endif

static void notify(const char *message, uint32_t badge) {
  if (strstr(message, "Earned")) {
    ASSERT_EQ(badge, 7);
    notices++;
  } else ASSERT_EQ(badge, 0);
}

bool http_request(const char *method, const char *url, const char *headers,
                  const uint8_t *body, size_t size, HttpResponse *response) {
  const char *form = (const char *)body;
  ASSERT(strstr(headers, "User-Agent: Oracles-Decomp/"));
#if SDL_VERSION_ATLEAST(3, 4, 0)
  if (!strcmp(method, "GET")) {
    ASSERT(!body && strstr(url, "/Badge/00007.png"));
    SDL_AddAtomicInt(&badge_downloads, 1);
    SDL_Surface *png = SDL_CreateSurface(8, 8, SDL_PIXELFORMAT_ARGB8888);
    ASSERT(png && SDL_FillSurfaceRect(png, NULL, 0xffff3000));
    SDL_IOStream *io = SDL_IOFromDynamicMem();
    ASSERT(io && SDL_SavePNG_IO(png, io, false));
    response->size = SDL_GetIOSize(io);
    response->body = malloc(response->size);
    ASSERT(response->body && SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) == 0);
    ASSERT_EQ(SDL_ReadIO(io, response->body, response->size), response->size);
    SDL_CloseIO(io);
    SDL_DestroySurface(png);
    response->status = 200;
    return true;
  }
#endif
  ASSERT(strstr(url, "https://retroachievements.org/"));
  ASSERT(!strcmp(method, "POST") && form && !strstr(form, "&h=1"));
  if (SDL_GetAtomicInt(&disconnected)) return false;
  const char *json = "{\"Success\":true}";
  if (SDL_GetAtomicInt(&denied)) {
    json = "{\"Success\":false,\"Error\":\"Invalid token\"}";
  } else if (strstr(form, "r=login2")) {
    if (strstr(form, "&t=SessionToken")) SDL_AddAtomicInt(&token_logins, 1);
    else ASSERT(strstr(form, "&p=TestPassword"));
    json = "{\"Success\":true,\"User\":\"Player\",\"Token\":\"SessionToken\",\"Score\":0,\"Messages\":0}";
  } else if (strstr(form, "r=achievementsets")) {
    ASSERT(strstr(form, "&m=900150983cd24fb0d6963f7d28e17f72"));
    json = "{\"Success\":true,\"GameId\":1234,\"Title\":\"Test Game\",\"ConsoleId\":6,"
           "\"ImageIconUrl\":\"https://example.org/game.png\",\"RichPresenceGameId\":1234,\"RichPresencePatch\":\"\","
           "\"Sets\":[{\"AchievementSetId\":1,\"GameId\":1234,\"Title\":null,\"Type\":\"core\","
           "\"ImageIconUrl\":\"https://example.org/game.png\",\"Achievements\":[{"
           "\"ID\":7,\"Title\":\"Across banks\",\"Description\":\"Read fixed and extended memory.\","
           "\"Flags\":3,\"Points\":5,\"MemAddr\":\"0xHc001=1_0xHd002=2_0xH10003=3_0xH16004=4_0xHff85=5\","
           "\"Author\":\"Tester\",\"BadgeName\":\"00007\",\"Created\":1367266583,\"Modified\":1376929305}],"
           "\"Leaderboards\":[]}]}";
  } else if (strstr(form, "r=awardachievement")) {
    ASSERT(strstr(form, "&h=0"));
    ASSERT(strstr(form, "&u=Player&") && strstr(form, "&t=SessionToken&"));
    ASSERT(strstr(form, "&a=7&") && strstr(form, "&m=900150983cd24fb0d6963f7d28e17f72"));
    if (strstr(form, "&o=")) SDL_AddAtomicInt(&delayed, 1);
    SDL_AddAtomicInt(&awards, 1);
    json = "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":5,\"AchievementID\":7,\"AchievementsRemaining\":0}";
  } else ASSERT(strstr(form, "r=startsession") || strstr(form, "r=ping"));
  response->status = 200;
  response->size = strlen(json);
  response->body = malloc(response->size+1);
  memcpy(response->body, json, response->size+1);
  return true;
}

static void wait_for_client(void) {
  for (int i = 0; i < 3000 && ra_busy(); i++) {
    ra_poll();
    SDL_Delay(1);
  }
  ASSERT(!ra_busy());
}

static void check_badge(void) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
  for (int i = 0; i < 3000 && !ra_badge(7, false); i++) { ra_poll(); SDL_Delay(1); }
  SDL_Surface *locked = ra_badge(7, false), *earned = ra_badge(7, true);
  ASSERT(locked && earned && !ra_badge(8, true));
  ASSERT_EQ(earned->w, RA_BADGE_SIZE);
  ASSERT_EQ(*(Uint32 *)earned->pixels, 0xffff3000);
  Uint32 gray = *(Uint32 *)locked->pixels;
  ASSERT_EQ(gray & 255, (gray>>8) & 255);
  ASSERT_EQ(gray & 255, (gray>>16) & 255);
  ASSERT_EQ(SDL_GetAtomicInt(&badge_downloads), 1);
#endif
}

static void clear_test_cache(void) {
  int count;
  char **files = SDL_GlobDirectory("ra-test", "ra-*", 0, &count);
  for (int i = 0; files && i < count; i++) {
    char path[256];
    snprintf(path, sizeof path, "ra-test/%s", files[i]);
    SDL_RemovePath(path);
  }
  SDL_free(files);
}

int main(void) {
  static GB gb;
  gb.eram_size = sizeof gb.eram;
  char hash[33];
  ASSERT(ra_hash(hash, (const uint8_t *)"abc", 3));
  ASSERT(!strcmp(hash, "900150983cd24fb0d6963f7d28e17f72"));
  ASSERT(SDL_CreateDirectory("ra-test"));
  clear_test_cache();
  SDL_RemovePath("ra-test/retroachievements.token");
  FILE *f = fopen("ra-test/manifest.txt", "w");
  ASSERT(f);
  fprintf(f, "ra_hash %s\n", hash);
  fclose(f);
  ra_init("ra-test/", notify);
  ra_login("Player", "TestPassword");
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT(ra_username() && !strcmp(ra_username(), "Player"));
  ASSERT_EQ(ra_list()->count, 1);
  check_badge();
  ra_frame();
  gb.io[R_SVBK] = 5;
  gb.wram[0][1] = 1;
  gb.wram[1][2] = 2;
  gb.wram[2][3] = 3;
  gb.eram[0x2004] = 4;
  gb.hram[5] = 5;
  ra_frame();
  ra_poll();
  ASSERT_EQ(notices, 1);
  ASSERT_EQ(ra_list()->earned, 1);
  ASSERT(SDL_SaveFile("ra-test/state", "one", 3));
  ra_save("ra-test/state");
  ASSERT(SDL_GetPathInfo("ra-test/state.ra", NULL));
  ra_restore("ra-test/state");
  ASSERT(SDL_SaveFile("ra-test/state", "two", 3));
  ra_restore("ra-test/state");
  SDL_RemovePath("ra-test/state");
  SDL_RemovePath("ra-test/state.ra");
  ra_end();
  ra_shutdown();
  ASSERT_EQ(SDL_GetAtomicInt(&awards), 1);
  ra_init("ra-test/", notify);
  wait_for_client();
  ASSERT_EQ(SDL_GetAtomicInt(&token_logins), 1);
  ra_start(&gb, "ra-test");
  wait_for_client();
  ra_cheated();
  ASSERT_EQ(ra_list()->count, 0);
  ra_end();
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT_EQ(ra_list()->count, 1);
  ra_end();
  ra_shutdown();

  // Boot without a connection. The set, prior session and token must be local.
  SDL_SetAtomicInt(&disconnected, 1);
  ra_init("ra-test/", notify);
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT_EQ(ra_list()->count, 1);
  ASSERT(strstr(ra_list()->status, "Offline"));
  check_badge();
  gb.wram[0][1] = 0;
  ra_frame();
  gb.wram[0][1] = 1;
  ra_frame();
  ra_poll();
  ASSERT_EQ(ra_list()->earned, 1);
  ASSERT(ra_list()->items[0].pending);
  ra_shutdown();
  ASSERT_EQ(SDL_GetAtomicInt(&awards), 1);

  // Relaunch offline. The unlock must stay visible and never fire twice.
  ra_init("ra-test/", notify);
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT_EQ(ra_list()->earned, 1);
  ASSERT(ra_list()->items[0].pending);
  gb.wram[0][1] = 0;
  ra_frame();
  gb.wram[0][1] = 1;
  ra_frame();
  ASSERT_EQ(notices, 2);
  SDL_Delay(1100);
  SDL_SetAtomicInt(&disconnected, 0);
  for (int i = 0; i < 4000 && ra_list()->items[0].pending; i++) { ra_poll(); SDL_Delay(1); }
  ASSERT(!ra_list()->items[0].pending);
  ASSERT_EQ(SDL_GetAtomicInt(&awards), 2);
  ASSERT_EQ(SDL_GetAtomicInt(&delayed), 1);
  ra_shutdown();

  SDL_SetAtomicInt(&disconnected, 1);
  ra_init("ra-test/", notify);
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT_EQ(ra_list()->earned, 1);
  ASSERT(!ra_list()->items[0].pending);
  ra_shutdown();

  // A different account cannot borrow the verified local token or set.
  const char other[] = "OtherPlayer\nSessionToken\n";
  ASSERT(SDL_SaveFile("ra-test/retroachievements.token", other, sizeof other-1));
  ra_init("ra-test/", notify);
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT(!ra_username());
  ASSERT_EQ(ra_list()->count, 0);
  ra_shutdown();
  const char original[] = "Player\nSessionToken\n";
  ASSERT(SDL_SaveFile("ra-test/retroachievements.token", original, sizeof original-1));

  // An altered definition file must never activate an offline trigger.
  int nfiles;
  char **sets = SDL_GlobDirectory("ra-test", "ra-*.900150983cd24fb0d6963f7d28e17f72", 0, &nfiles);
  ASSERT(sets && nfiles == 1);
  char path[256];
  snprintf(path, sizeof path, "ra-test/%s", sets[0]);
  SDL_free(sets);
  size_t size;
  char *bytes = SDL_LoadFile(path, &size);
  ASSERT(bytes && size > 32);
  bytes[0] ^= 1;
  ASSERT(SDL_SaveFile(path, bytes, size));
  SDL_free(bytes);
  ra_init("ra-test/", notify);
  ra_start(&gb, "ra-test");
  wait_for_client();
  ASSERT(ra_username());
  ASSERT_EQ(ra_list()->count, 0);
  ASSERT(ra_can_retry());
  ra_shutdown();

  // A refused token or a fresh password attempt must not use cached login.
  SDL_SetAtomicInt(&disconnected, 0);
  SDL_SetAtomicInt(&denied, 1);
  ra_init("ra-test/", notify);
  wait_for_client();
  ASSERT(!ra_username());
  SDL_SetAtomicInt(&disconnected, 1);
  ra_login("Player", "TestPassword");
  wait_for_client();
  ASSERT(!ra_username());
  ra_logout();
  ASSERT(!ra_username());
  ASSERT(!SDL_GetPathInfo("ra-test/retroachievements.token", NULL));
  ra_shutdown();
  SDL_RemovePath("ra-test/manifest.txt");
  clear_test_cache();
  SDL_RemovePath("ra-test");
  return 0;
}
