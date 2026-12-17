#pragma once
#include <rc_api_request.h>
#include <stdbool.h>
#include <stdint.h>

// Only the game thread touches this cache. The account is selected after login.
typedef struct {
  char hash[33];
  uint32_t id;
  int64_t when;
  bool pending, rejected;
} RaUnlock;

bool ra_cache_open(const char *folder, const char *name, const char *token, bool online);
void ra_cache_close(void);
bool ra_cache_sets(const char *hash, rc_api_server_response_t *response, bool offline, char **replacement);
bool ra_cache_session(const char *hash, rc_api_server_response_t *response, bool offline, char **replacement);
bool ra_cache_record(const char *hash, uint32_t id, int64_t when);
void ra_cache_rejected(uint32_t id);
bool ra_cache_confirm(uint32_t id);
bool ra_cache_pending(uint32_t id);
const RaUnlock *ra_cache_next(void);
