#pragma once
#include <stdbool.h>

struct GB;
typedef enum {
  CHEAT_HEALTH, CHEAT_RUPEES, CHEAT_BOMBS, CHEAT_SEEDS,
  CHEAT_DANCE, CHEAT_HARP, CHEAT_LONG_HOOK, CHEAT_SEASONS, CHEAT_ORE, CHEAT_CAPE
} Cheat;
enum { CHEAT_ROWS = 7, HARP_TUNES = 3 };
typedef struct {
  const char *label, *value;
  bool available;
  int toggle; // 0 for an action, 1 for On, 2 for Off
} CheatRow;

extern const char *const cheat_tunes[HARP_TUNES];
Cheat cheat_for_row(bool seasons, int row);
CheatRow cheat_row(struct GB *gb, Cheat cheat);
bool cheat_enabled(Cheat cheat);
void cheats_reset(void);
void cheats_frame(struct GB *gb);
// Tune numbers are 1..3. Other actions ignore tune.
void cheat_apply(struct GB *gb, Cheat cheat, int tune);
