#include "game/cheats.h"
#include "game/game.h"

// Only the playable session owns cheats. Widescreen preview rooms run on a separate thread.
static _Thread_local unsigned active;
const char *const cheat_tunes[HARP_TUNES] = {"Tune of Echoes", "Tune of Currents", "Tune of Ages"};

Cheat cheat_for_row(bool seasons, int row) {
  static const Cheat choices[][CHEAT_ROWS] = {
    {CHEAT_HEALTH, CHEAT_RUPEES, CHEAT_BOMBS, CHEAT_SEEDS, CHEAT_DANCE, CHEAT_HARP, CHEAT_LONG_HOOK},
    {CHEAT_HEALTH, CHEAT_RUPEES, CHEAT_BOMBS, CHEAT_SEEDS, CHEAT_SEASONS, CHEAT_ORE, CHEAT_CAPE}
  };
  return choices[seasons][row];
}

bool cheat_enabled(Cheat cheat) { return (active & (1u << cheat)) != 0; }
void cheats_reset(void) { active = 0; }

static bool in_game(GB *gb) {
  // The main thread is in standard gameplay and the current room has finished loading.
  return mem_rd(gb, wThreadStateBuffer + 14) == 2 && mem_rd(gb, wThreadStateBuffer + 15) == 1;
}

static bool obtained(GB *gb, unsigned treasure) {
  return (mem_rd(gb, wObtainedTreasureFlags + treasure / 8) & (1u << (treasure % 8))) != 0;
}

CheatRow cheat_row(GB *gb, Cheat cheat) {
  static const char *const names[] = {
    "Take no damage", "Infinite rupees", "Infinite bombs", "Infinite seeds",
    "Goron Dance assist", "Choose Harp tune", "Upgrade to Long Hook",
    "Unlock all four seasons", "Infinite Ore Chunks", "Upgrade to Roc's Cape"
  };
  const char *value = NULL;
  switch (cheat) {
  case CHEAT_HARP:      if (!obtained(gb, 0x11)) value = "Need Harp"; break;
  case CHEAT_LONG_HOOK: if (!obtained(gb, 0x0a)) value = "Need Switch Hook";
                        else if (W8(wSwitchHookLevel) >= 2) value = "Upgraded";
                        break;
  case CHEAT_SEASONS:   if (!obtained(gb, 0x07)) value = "Need Rod";
                        else if ((W8(wObtainedSeasons) & 15) == 15) value = "Unlocked";
                        break;
  case CHEAT_CAPE:      if (!obtained(gb, 0x17)) value = "Need Feather";
                        else if (W8(wFeatherLevel) >= 2) value = "Upgraded";
                        break;
  default: {
    bool on = cheat_enabled(cheat);
    return (CheatRow){names[cheat], on ? "On" : "Off", true, on ? 1 : 2};
  }
  }
  if (!in_game(gb)) value = "In game only";
  if (value) return (CheatRow){names[cheat], value, false, 0};
  if (cheat == CHEAT_HARP) {
    unsigned song = W8(wSelectedHarpSong);
    value = song && song <= HARP_TUNES ? cheat_tunes[song - 1] : "Choose";
  } else value = "Apply";
  return (CheatRow){names[cheat], value, true, 0};
}

void cheat_apply(GB *gb, Cheat cheat, int tune) {
  CheatRow row = cheat_row(gb, cheat);
  if (!row.available) return;
  if (row.toggle) { active ^= 1u << cheat; return; }
  switch (cheat) {
  case CHEAT_HARP: {
    if (tune < 1 || tune > HARP_TUNES) return;
    // The inventory indexes tunes consecutively. Learn preceding tunes as well,
    // and preserve all five seed ownership bits in the same byte.
    uint16_t flags = wObtainedTreasureFlags + 4;
    mem_wr(gb, flags, mem_rd(gb, flags) | (((1u << tune) - 1) << 5));
    W8(wSelectedHarpSong) = tune;
    break;
  }
  case CHEAT_LONG_HOOK: W8(wSwitchHookLevel) = 2; break;
  case CHEAT_SEASONS: W8(wObtainedSeasons) |= 0x0f; break;
  case CHEAT_CAPE: W8(wFeatherLevel) = 2; break;
  default: return;
  }
  W8(wStatusBarNeedsRefresh) |= 1;
}

static void fill_wallet(GB *gb, uint16_t addr) {
  if (mem_rd(gb, addr) == 0x99 && mem_rd(gb, addr + 1) == 9) return;
  mem_wr(gb, addr, 0x99);
  mem_wr(gb, addr + 1, 9);
  if (!game_seasons || W8(wDisplayedMoneyAddress) == (uint8_t)addr) {
    mem_wr(gb, wDisplayedRupees, 0x99);
    mem_wr(gb, wDisplayedRupees + 1, 9);
    W8(wStatusBarNeedsRefresh) |= 8;
  }
}

static void refill(GB *gb, uint16_t addr, uint8_t capacity) {
  if (mem_rd(gb, addr) == capacity) return;
  mem_wr(gb, addr, capacity);
  W8(wStatusBarNeedsRefresh) |= 2;
}

void cheats_frame(GB *gb) {
  if (!active || !in_game(gb)) return;
  if (cheat_enabled(CHEAT_RUPEES)) fill_wallet(gb, wNumRupees);
  if (game_seasons && cheat_enabled(CHEAT_ORE)) fill_wallet(gb, wNumOreChunks);
  if (cheat_enabled(CHEAT_BOMBS) && obtained(gb, 3)) refill(gb, wNumBombs, W8(wMaxBombs));
  if (cheat_enabled(CHEAT_SEEDS)) {
    static const uint8_t capacities[] = {0, 0x20, 0x50, 0x99};
    unsigned level = W8(wSeedSatchelLevel);
    if (level > 0 && level < sizeof capacities)
      for (int i = 0; i < 5; i++)
        if (obtained(gb, 0x20 + i)) refill(gb, wNumEmberSeeds + i, capacities[level]);
  }
}
