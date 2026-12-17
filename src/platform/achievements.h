#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

struct GB;
typedef struct {
  uint32_t id;
  char title[128], description[384], progress[24];
  unsigned points;
  bool earned, unsupported, pending;
} Achievement;

typedef struct {
  char status[160];
  int count, earned;
  Achievement *items;
} AchievementList;

// All client callbacks and game reads run on the game thread.
void ra_init(const char *folder, void (*notify)(const char *, uint32_t));
void ra_shutdown(void);
bool ra_hash(char out[33], const uint8_t *rom, size_t size);
void ra_start(struct GB *gb, const char *dir);
void ra_end(void);
void ra_frame(void);
void ra_poll(void);
void ra_cheated(void);
void ra_save(const char *path);
void ra_restore(const char *path);
void ra_login(const char *name, const char *password);
void ra_logout(void);
void ra_retry(void);
const char *ra_username(void);
bool ra_busy(void);
bool ra_can_retry(void);
const AchievementList *ra_list(void);
enum { RA_BADGE_SIZE = 64 };
// Borrowed until game unload. Each renderer releases its textures before closing.
SDL_Surface *ra_badge(uint32_t id, bool earned);
SDL_Texture *ra_badge_texture(SDL_Renderer *renderer, uint32_t id, bool earned);
void ra_release_textures(SDL_Renderer *renderer);

typedef struct {
  char name[64], password[256];
  int editing;
} RaInput;

void ra_edit(RaInput *m, SDL_Window *win, int field);
bool ra_input(RaInput *m, SDL_Window *win, const SDL_Event *ev);
void ra_submit(RaInput *m, SDL_Window *win);
bool ra_login_failed(void);
