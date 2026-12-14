// Exercise the pause presets against all four supported game layouts and their native hooks.
#include "unit.h"
#include "assets/assets.h"
#include "game/game.h"
#include "game/gen.h"
#include "game/cheats.h"
#include "hooks/hooks.h"
#include "platform/setup.h"

static void own(GB *gb, unsigned treasure) {
  uint16_t addr = wObtainedTreasureFlags + treasure / 8;
  mem_wr(gb, addr, mem_rd(gb, addr) | (1u << (treasure % 8)));
}

static void resources(GB *gb, bool seasons) {
  mem_wr(gb, wThreadStateBuffer + 14, 2);
  W8(wMaxBombs) = 0x30;
  W8(wSeedSatchelLevel) = 2;
  cheat_apply(gb, CHEAT_RUPEES, 0);
  cheat_apply(gb, CHEAT_BOMBS, 0);
  cheat_apply(gb, CHEAT_SEEDS, 0);
  if (seasons) {
    cheat_apply(gb, CHEAT_ORE, 0);
    W8(wDisplayedMoneyAddress) = (uint8_t)wNumOreChunks;
  }
  cheats_frame(gb);
  ASSERT_EQ(W8(wNumRupees), 0); // no resource writes in file selection or cutscenes
  mem_wr(gb, wThreadStateBuffer + 15, 1);
  cheats_frame(gb);
  ASSERT_EQ(W8(wNumRupees), 0x99);
  ASSERT_EQ(mem_rd(gb, wNumRupees + 1), 9);
  ASSERT_EQ(W8(wNumBombs), 0);
  ASSERT_EQ(W8(wNumEmberSeeds), 0);
  own(gb, 3);
  own(gb, 0x20);
  own(gb, 0x24);
  cheats_frame(gb);
  ASSERT_EQ(W8(wNumBombs), 0x30);
  ASSERT_EQ(W8(wNumEmberSeeds), 0x50);
  ASSERT_EQ(W8(wNumMysterySeeds), 0x50);
  ASSERT_EQ(W8(wNumGaleSeeds), 0);
  if (seasons) {
    ASSERT_EQ(W8(wNumOreChunks), 0x99);
    ASSERT_EQ(mem_rd(gb, wNumOreChunks + 1), 9);
  }
  cheat_apply(gb, CHEAT_RUPEES, 0);
  W8(wNumRupees) = 0x98;
  cheats_frame(gb);
  ASSERT_EQ(W8(wNumRupees), 0x98);
}

static void upgrades(GB *gb, bool seasons) {
  Cheat item = seasons ? CHEAT_CAPE : CHEAT_LONG_HOOK;
  uint16_t level = seasons ? wFeatherLevel : wSwitchHookLevel;
  ASSERT(!cheat_row(gb, item).available);
  cheat_apply(gb, item, 0);
  ASSERT_EQ(mem_rd(gb, level), 0);
  own(gb, seasons ? 0x17 : 0x0a);
  cheat_apply(gb, item, 0);
  ASSERT_EQ(mem_rd(gb, level), 2);
  ASSERT(!cheat_row(gb, item).available);
  if (seasons) {
    ASSERT(!cheat_row(gb, CHEAT_SEASONS).available);
    own(gb, 7);
    W8(wObtainedSeasons) = 0x82;
    cheat_apply(gb, CHEAT_SEASONS, 0);
    ASSERT_EQ(W8(wObtainedSeasons), 0x8f);
    ASSERT(!cheat_row(gb, CHEAT_SEASONS).available);
  } else {
    ASSERT(!cheat_row(gb, CHEAT_HARP).available);
    own(gb, 0x11);
    for (int tune = 3; tune > 0; tune--) {
      cheat_apply(gb, CHEAT_HARP, tune);
      ASSERT_EQ(W8(wSelectedHarpSong), tune);
      ASSERT_EQ(mem_rd(gb, wObtainedTreasureFlags + 4), 0xf1);
    }
  }
}

static void set_bank(GB *gb, uint8_t bank) {
  gb->sp = 0xcff0;
  mem_wr(gb, 0x2000, bank);
  mem_wr(gb, hRomBank, bank);
  mem_wr(gb, 0xff70, 1);
}

static void hit_link(GB *gb) {
  set_bank(gb, SYMBANK(linkApplyDamage_b06));
  D = 0xd0;
  W8(w1Link_damageToApply) = 0xf8;
  W8(w1Link_health) = 1;
  linkApplyDamage_b06_hook(gb);
  ASSERT(!gb->hung);
  ASSERT_EQ(W8(w1Link_damageToApply), 0);
}

static void dance_miss(GB *gb, bool assist) {
  set_bank(gb, SYMBANK(goronDance_checkLinkInput));
  D = 0xd1;
  mem_wr(gb, 0xd145, 1); // dance caller's interaction substate
  W8(wTmpcfc0_goronDance_beat) = 0;
  W8(wGameKeysJustPressed) = 3; // A+B is never the requested move
  goronDance_checkLinkInput_hook(gb);
  ASSERT(!gb->hung);
  if (assist) ASSERT_EQ(W8(wTmpcfc0_goronDance_beat), 1);
  else ASSERT_EQ(mem_rd(gb, 0xd145), 4);
}

static void check(const char *path, bool seasons, bool eu) {
  size_t size;
  uint8_t *rom = read_file(path, &size);
  if (!rom) SKIP("Oracle ROM missing");
  GB *gb = calloc(1, sizeof *gb);
  gb_init(gb);
  ASSERT(gb_load_rom(gb, rom, size));
  syms_select(seasons, eu);
  gb->cyctab = cyctab_alloc(rom, size);
  assets_zero_code(rom, size);
  gb_reset(gb);
  hooks_init();
  cheats_reset();
  resources(gb, seasons);
  upgrades(gb, seasons);
  W8(wLinkHealth) = W8(wLinkMaxHealth) = 12;
  W8(wActiveRing) = 0xff;
  hit_link(gb);
  ASSERT_EQ(W8(wLinkHealth), 8);
  cheat_apply(gb, CHEAT_HEALTH, 0);
  hit_link(gb);
  ASSERT_EQ(W8(wLinkHealth), 8);
  if (!seasons) {
    dance_miss(gb, false);
    cheat_apply(gb, CHEAT_DANCE, 0);
    dance_miss(gb, true);
  }
  cheats_reset();
  for (int i = 0; i < CHEAT_ROWS; i++) ASSERT(!cheat_enabled(cheat_for_row(seasons, i)));
  free((void *)gb->cyctab);
  free(rom);
  free(gb);
}

int main(void) {
  check(GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Ages (USA, Australia).gbc", false, false);
  check(GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Seasons (USA, Australia).gbc", true, false);
  check(GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Ages (Europe) (En,Fr,De,Es,It).gbc", false, true);
  check(GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Seasons (Europe) (En,Fr,De,Es,It).gbc", true, true);
  puts("Cheats passed for USA and EU Ages and Seasons");
}
