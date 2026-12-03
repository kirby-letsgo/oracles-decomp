#include "unit.h"
#include "core/gb.h"
#include "game/game.h"
#include "game/gen.h"
#include "game/features.h"
#include "hooks/hooks.h"
#include "platform/setup.h"
#include "assets/assets.h"
#include "wide/item.h"
#include "wide/wide.h"
#include "ui/ui.h"

static void check_counts(GB *gb, const uint8_t *rom, size_t size, bool seasons) {
  const uint8_t *page = &gb->wram[0][0x600];
  W8(wNumBombs) = 0x19;
  W8(wNumBombchus) = 0x07;
  ASSERT_EQ(wide_item_count(seasons, 3, page), 19);
  ASSERT_EQ(wide_item_count(seasons, 0x0d, page), 7);
  ASSERT_EQ(wide_item_count(seasons, 5, page), -1); // sword: no ammo
  ASSERT_EQ(wide_item_count(seasons, 0, page), -1);
  for (int seed = 0; seed < 5; seed++) mem_wr(gb, wNumEmberSeeds + seed, 0x11 * (seed + 1));
  for (int seed = 0; seed < 5; seed++) {
    W8(wSatchelSelectedSeeds) = seed;
    W8(wShooterSelectedSeeds) = 4 - seed;
    ASSERT_EQ(wide_item_count(seasons, 0x19, page), 11 * (seed + 1));
    ASSERT_EQ(wide_item_count(seasons, seasons ? 0x13 : 0x0f, page), 11 * (5 - seed));
  }
  W8(wSatchelSelectedSeeds) = 5;
  ASSERT_EQ(wide_item_count(seasons, 0x19, page), -1);
  W8(wSatchelSelectedSeeds) = 0;
  for (int count = 0; count <= 99; count++) {
    W8(wNumBombs) = (count / 10) * 16 + count % 10;
    ASSERT_EQ(wide_item_count(seasons, 3, page), count);
  }
  W8(wNumBombs) = 0xfa;
  ASSERT_EQ(wide_item_count(seasons, 3, page), -1);

  // The real ROM supplies the icons. Check visible digits in both side layouts and widescreen,
  // including an empty consumable, a live decrement and a replacement by a non-consumable.
  static GBSample s;
  static uint8_t picture[WIDE_W * FB_H * 3];
  memset(&s, 0, sizeof s);
  memcpy(s.wram[0], gb->wram[0], sizeof s.wram[0]);
  s.hram[seasons ? 0x19 : 0x1b] = 2;
  s.wram[0][0xd00] = 1;
  for (int y = 0; y < 16; y++) s.framebuffer[y * FB_W] = 0x7fff;
  WideOptions o = {.seasons = seasons, .rom = rom, .rom_size = size, .extra_slots = 2, .slot_item = {3, 0x19}};
  // Independently specified bitmaps for 0, 1, 8 and 9.
  const uint8_t zero[] = {7, 5, 5, 5, 7}, one[] = {2, 6, 2, 2, 7};
  const uint8_t eight[] = {7, 5, 7, 5, 7}, nine[] = {7, 5, 7, 1, 7};
  const int counts[] = {0x19, 0x18, 0, 0x99};
  const uint8_t *tens[] = {one, one, zero, nine}, *units[] = {nine, eight, zero, nine};
  for (int n = 0; n < 4; n++) {
    s.wram[0][wNumBombs & 0xfff] = counts[n];
    s.wram[0][wNumEmberSeeds & 0xfff] = counts[n];
    for (int slot = 0; slot < 2; slot++) for (int layout = 0; layout < 4; layout++) {
      int w = layout == 0 ? WIDE_STRIP_W : layout == 1 ? WIDE_BOX_W : layout == 2 ? WIDE_W : UI_W_16_10;
      int x0 = layout == 0 ? 4 : layout == 1 ? (slot ? 8 : 1) : 2 + slot * (layout == 3 ? 34 : 38);
      int y0 = layout == 0 ? 26 : 9;
      o.compact = layout == 3;
      if (layout < 2) ASSERT(wide_slot_strip(&s, &o, slot, layout == 1, picture));
      else wide_render(&s, &o, picture);
      for (int y = 0; y < 5; y++) for (int x = 0; x < 7; x++) {
        bool ink = x < 3 ? (tens[n][y] & (4 >> x)) : x > 3 && (units[n][y] & (4 >> (x - 4)));
        for (int c = 0; c < 3; c++) ASSERT_EQ(picture[((y0 + y) * w + x0 + x) * 3 + c], ink ? 0 : 255);
      }
    }
  }
  // X and Y keep their complete boxes. B, A, hearts and counters keep every
  // pixel of the native bar, including its right edge.
  static uint8_t full[WIDE_W * FB_H * 3];
  o.compact = false;
  wide_render(&s, &o, full);
  o.compact = true;
  wide_render(&s, &o, picture);
  for (int y = 0; y < 16; y++) {
    const uint8_t *a = full + y * WIDE_W * 3, *b = picture + y * UI_W_16_10 * 3;
    ASSERT(!memcmp(a + 2*3, b + 2*3, 30*3));
    ASSERT(!memcmp(a + 40*3, b + 36*3, 30*3));
    ASSERT(!memcmp(a + 78*3, b + 68*3, FB_W*3));
  }
  // Hiding the shoulders preserves the entire four-item bar, including ammo counts.
  // Below the bar every pixel should match the room with its item overlay switched off.
  for (int compact = 0; compact <= 1; compact++) {
    o.compact = compact;
    size_t row = (compact ? UI_W_16_10 : WIDE_W) * 3;
    o.extra_slots = 4;
    o.item_hud = WIDE_HUD_STATUS_BAR;
    wide_render(&s, &o, full);
    o.item_hud = WIDE_HUD_TOP_FOUR;
    wide_render(&s, &o, picture);
    ASSERT(!memcmp(picture, full, 16 * row));
    ASSERT(memcmp(picture + (FB_H - 16) * row, full + (FB_H - 16) * row, 16 * row));
    o.extra_slots = 0;
    wide_render(&s, &o, full);
    ASSERT(!memcmp(picture + 16 * row, full + 16 * row, (FB_H - 16) * row));
  }
  o.extra_slots = 2;
  o.compact = false;
  o.slot_item[0] = 5;
  ASSERT(wide_slot_strip(&s, &o, 0, false, picture));
  for (int i = 26 * WIDE_STRIP_W * 3; i < WIDE_STRIP_W * FB_H * 3; i++) ASSERT_EQ(picture[i], 0);
  o.extra_slots = 0;
  ASSERT(!wide_slot_strip(&s, &o, 0, false, picture));
  o.extra_slots = 2;
  s.hram[seasons ? 0x19 : 0x1b] = 0;
  ASSERT(!wide_slot_strip(&s, &o, 0, false, picture));
}

static void draw(GB *gb, bool full) {
  gb->sp = 0xcff0;
  mem_wr(gb, 0x2000, 2);
  mem_wr(gb, hRomBank, 2);
  mem_wr(gb, 0xff70, 4);
  if (full) {
    loadEquippedItemGfx_hook(gb);
    gb->sp = 0xcff0;
  }
  drawItemTilesOnStatusBar_hook(gb);
  ASSERT(!gb->hung);
}

static void check_sword_and_shield(GB *gb) {
  const int sword_slot = 1, shield_slot = 3;
  features = (Features){.extra_slots = 4, .slot_boxes = true};
  features.slot_item[sword_slot] = ITEM_SWORD;
  features.slot_item[shield_slot] = ITEM_SHIELD;
  W8(wInventoryA) = 3;
  W8(wInventoryB) = 0x19;
  W8(wInventoryStorage) = ITEM_SWORD;
  mem_wr(gb, wInventoryStorage + 1, ITEM_SHIELD);

  mem_wr(gb, 0xff70, 1);
  mem_wr(gb, 0x2000, SYMBANK(func_4553));
  W8(w1Link_animMode) = 0x10;
  W8(wForceLinkPushAnimation) = 0x80;
  // Only an owned shield assigned to an enabled slot selects the shield sprite.
  for (int enabled = 2; enabled <= 4; enabled += 2) {
    features.extra_slots = enabled;
    for (int level = 1; level <= 2; level++) {
      W8(wShieldLevel) = level;
      gb->sp = 0xcff0;
      func_4553_hook(gb);
      ASSERT_EQ(W8(w1Link_var34), enabled == 4 ? 4 * (4 + level) : 0);
    }
  }
  mem_wr(gb, wInventoryStorage + 1, 0);
  ASSERT(!features_extra_shield_equipped(gb));
  mem_wr(gb, wInventoryStorage + 1, ITEM_SHIELD);

  // Whichever button is pressed first, keep a native sword on B available
  // for a shield on R. Repeat with the sword and shield assignments reversed.
  for (int native_sword = 0; native_sword <= 1; native_sword++) {
    W8(wInventoryB) = native_sword ? ITEM_SWORD : ITEM_SHIELD;
    int extra = native_sword ? shield_slot : sword_slot;
    ASSERT_EQ(features_slot_press(gb, extra, 0), JOY_A);
    features_slot_release(gb, extra);
    ASSERT_EQ(features_slot_press(gb, extra, JOY_B), JOY_A);
    features_slot_release(gb, extra);
    ASSERT_EQ(W8(wInventoryA), 3);
  }
  W8(wInventoryB) = 0x19;

  for (int first_shield = 0; first_shield <= 1; first_shield++) {
    int first = first_shield ? shield_slot : sword_slot;
    int second = first_shield ? sword_slot : shield_slot;
    ASSERT_EQ(features_slot_press(gb, first, 0), JOY_B);
    ASSERT_EQ(features_slot_press(gb, second, 0), JOY_A);
    ASSERT_EQ(features_hud_item(gb, wInventoryA), 3);
    ASSERT_EQ(features_hud_item(gb, wInventoryB), 0x19);

    // Start with the sword charged. Release only its button and run the game's
    // real item dispatcher, including the sword and shield parent objects.
    uint8_t shield = first_shield ? JOY_B : JOY_A;
    W8(w1ParentItem2_enabled) = 0xe1;
    W8(w1ParentItem2_id) = ITEM_SWORD;
    W8(w1ParentItem2_var03) = first_shield ? JOY_A : JOY_B;
    W8(w1ParentItem2_state) = 3;
    W8(wGameKeysPressed) = JOY_A | JOY_B;
    gb->sp = 0xcff0;
    checkUseItems_b06_hook(gb);
    ASSERT_EQ(W8(w1ParentItem2_state), 3);
    ASSERT_EQ(W8(wUsingShield), 2);

    features_slot_release(gb, sword_slot);
    W8(wGameKeysPressed) = shield;
    gb->sp = 0xcff0;
    checkUseItems_b06_hook(gb);
    ASSERT_EQ(W8(w1ParentItem2_state), 4);
    ASSERT_EQ(W8(wUsingShield), 0); // the spin itself takes priority
    features_slot_release(gb, shield_slot);
    ASSERT_EQ(W8(wInventoryA), 3);
    ASSERT_EQ(W8(wInventoryB), 0x19);
    gb->sp = 0xcff0;
    clearAllParentItems_body_hook(gb);
    ASSERT(!gb->hung);
  }
}

static void check(const char *path, bool seasons, bool eu, int item, bool underwater, int slot) {
  size_t size;
  uint8_t *rom = oracles_read_file(path, &size);
  if (!rom) SKIP("ROM missing");
  GB *gb = calloc(1, sizeof *gb);
  gb_init(gb);
  ASSERT(gb_load_rom(gb, rom, size));
  syms_select(seasons, eu);
  gb->cyctab = cyctab_alloc(rom, size);
  assets_zero_code(rom, size);
  gb_reset(gb);
  hooks_init();
  W8(wInventoryB) = 5; // sword
  W8(wInventoryA) = 1; // shield
  W8(wSwordLevel) = 1;
  W8(wShieldLevel) = 1;
  W8(wSeedSatchelLevel) = 1;
  W8(wNumBombs) = 0x19;
  W8(wNumEmberSeeds) = 0x19;
  W8(wObtainedTreasureFlags) = 0xff;
  mem_wr(gb, wObtainedTreasureFlags + 1, 0xff);
  W8(wTilesetFlags) = underwater ? 0x40 : 0;
  mem_wr(gb, wInventoryStorage, item);
  features = (Features){.extra_slots = 4, .slot_boxes = true, .slot_item = {0, 0}};
  features.extra_slots = 2;
  ASSERT(!features_touch_equip(gb, 4, item));
  ASSERT_EQ(features_slot_press(gb, 3, 0), 0);
  features.extra_slots = 4;
  W8(wOpenedMenuType) = 1;
  W8(wInventorySubmenu) = W8(wInventorySubmenu0CursorPos) = 0;
  ASSERT(features_assign_slot(gb, (slot + 1) % 4));
  ASSERT(features_assign_slot(gb, slot));
  ASSERT_EQ(features.slot_item[(slot + 1) % 4], 0);
  W8(wOpenedMenuType) = 0;
  ASSERT(features_touch_equip(gb, slot + 2, item));
  ASSERT_EQ(features.slot_item[slot], item);
  ASSERT(features_touch_equip(gb, 0, item));
  ASSERT_EQ(W8(wInventoryA), item);
  ASSERT_EQ(W8(wInventoryStorage), 1);
  ASSERT(features_touch_equip(gb, 0, 1));
  ASSERT_EQ(W8(wInventoryStorage), item);
  draw(gb, true);
  uint8_t expected[0x1000];
  memcpy(expected, gb->wram[4], sizeof expected);
  uint8_t battr = W8(wBItemSpriteAttribute1), aattr = W8(wAItemSpriteAttribute1);
  ASSERT_EQ(features_slot_press(gb, slot, 0), underwater ? JOY_A : JOY_B);
  ASSERT_EQ(underwater ? W8(wInventoryA) : W8(wInventoryB), item);
  // Consumption requests this exact count/palette redraw, without loading new icon graphics.
  W8(wNumBombs) = 0x18;
  W8(wNumEmberSeeds) = 0x18;
  draw(gb, false);
  ASSERT_EQ(memcmp(expected, gb->wram[4], sizeof expected), 0);
  ASSERT_EQ(W8(wBItemSpriteAttribute1), battr);
  ASSERT_EQ(W8(wAItemSpriteAttribute1), aattr);
  ASSERT_EQ(underwater ? W8(wInventoryA) : W8(wInventoryB), item);
  // A full redraw during the press must also retain the original icon graphics.
  draw(gb, true);
  ASSERT_EQ(memcmp(expected, gb->wram[4], sizeof expected), 0);
  features_slot_release(gb, slot);
  ASSERT_EQ(W8(wInventoryB), 5);
  ASSERT_EQ(W8(wInventoryA), 1);
  draw(gb, false);
  ASSERT_EQ(memcmp(expected, gb->wram[4], sizeof expected), 0);
  // Without separate X/Y boxes, the existing behavior intentionally shows the borrowed item.
  features.slot_boxes = false;
  ASSERT_EQ(features_slot_press(gb, slot, 0), underwater ? JOY_A : JOY_B);
  ASSERT_EQ(features_hud_item(gb, underwater ? wInventoryA : wInventoryB), item);
  draw(gb, true);
  ASSERT(memcmp(expected, gb->wram[4], sizeof expected) != 0);
  features_slot_release(gb, slot);
  draw(gb, true);
  ASSERT_EQ(memcmp(expected, gb->wram[4], sizeof expected), 0);
  if (slot == 0 && item == 3 && !underwater) {
    check_counts(gb, rom, size, seasons);
    check_sword_and_shield(gb);
  }
  free((void *)gb->cyctab); free(gb); free(rom);
}
int main(void) {
  const char *paths[] = {
    GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Ages (USA, Australia).gbc",
    GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Seasons (USA, Australia).gbc",
    GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Ages (Europe) (En,Fr,De,Es,It).gbc",
    GAME_ROM_DIR "/Legend of Zelda, The - Oracle of Seasons (Europe) (En,Fr,De,Es,It).gbc"};
  for (int variant = 0; variant < 4; variant++)
    for (int slot = 0; slot < 4; slot++)
      for (int item = 3; item <= 0x19; item += 0x16) {
        check(paths[variant], variant % 2, variant >= 2, item, false, slot);
        if (!(variant % 2)) check(paths[variant], false, variant >= 2, item, true, slot);
      }
  puts("slot HUD: all four extra slots, bombs and satchel, USA/EU Ages/Seasons, underwater A, with/without boxes and sword/shield input passed");
}
