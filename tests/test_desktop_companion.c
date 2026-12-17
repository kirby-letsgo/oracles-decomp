#include "unit.h"
#include "platform/companion.h"
#include "platform/desktop_companion.h"
#include "game/game.h"
#include "game/features.h"

// Send window-relative clicks at the same logical positions on high-DPI displays.
static void click(SDL_Window *window, float x, float y) {
  SDL_Event event = {0};
  event.button.windowID = SDL_GetWindowID(window);
  event.button.button = SDL_BUTTON_LEFT;
  ASSERT(SDL_RenderCoordinatesToWindow(SDL_GetRenderer(window), x, y, &event.button.x, &event.button.y));
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.down = true;
  ASSERT(desktop_companion_event(&event));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  event.button.down = false;
  ASSERT(desktop_companion_event(&event));
}

static SDL_Window *other_window(SDL_Window *main) {
  int count = 0;
  SDL_Window **windows = SDL_GetWindows(&count);
  SDL_Window *other = NULL;
  for (int i = 0; i < count; i++) if (windows[i] != main) other = windows[i];
  SDL_free(windows);
  return other;
}

static int writes;
static void stored(void) { writes++; }

int main(int argc, char **argv) {
  ASSERT_EQ(argc, 2);
  size_t size;
  uint8_t *rom = read_file(argv[1], &size);
  if (!rom) SKIP("Seasons ROM missing");
  GB *gb = calloc(1, sizeof *gb);
  ASSERT(gb);
  gb_init(gb);
  ASSERT(gb_load_rom(gb, rom, size));
  syms_select(true, false);
  gb_reset(gb);
  memcpy(&gb->wram[0][0x5b2], "Z11216-0", 8);
  W8(wInventoryA) = 5;
  W8(wInventoryStorage) = 3;
  features.extra_slots = 4;

  ASSERT(SDL_Init(SDL_INIT_VIDEO));
  SDL_Window *main = SDL_CreateWindow("Game", 640, 480, 0);
  ASSERT(main);
  Settings prefs = {.dual_screen = true, .companion_inventory = true, .companion_map = true, .companion_achievements = true, .companion_theme = COMPANION_FOREST};
  ASSERT(desktop_companion_apply(main, &prefs, stored));
  SDL_Window *other = other_window(main);
  ASSERT(other);
  ASSERT(desktop_companion_apply(main, &prefs, stored));
  ASSERT(other_window(main) == other);

  uint8_t glyphs[HUD_SLOTS] = {0};
  companion_update(gb, true, true, glyphs);
  click(other, 110, 140); // Bombs, second item.
  click(other, 134, 80);  // X, third slot of six.
  ASSERT(companion_update(gb, true, true, glyphs));
  ASSERT_EQ(features.slot_item[0], 3);
  click(other, 110, 140);
  click(other, 30, 80); // Reject the queued request if a cutscene starts.
  companion_update(gb, true, false, glyphs);
  ASSERT_EQ(W8(wInventoryA), 5);
  click(other, 110, 20); // Map.
  click(other, 110, 140);
  click(other, 30, 80);
  companion_update(gb, true, true, glyphs);
  ASSERT_EQ(W8(wInventoryA), 5);
  click(other, 70, 20);  // Inventory again.
  click(other, 110, 140);
  click(other, 30, 80);
  companion_update(gb, true, true, glyphs);
  ASSERT_EQ(W8(wInventoryA), 3);

  click(other, 180, 20); // Achievements.
  click(other, 55, 125); // Username focuses text entry only in this window.
  ASSERT(SDL_TextInputActive(other));
  click(other, 268, 20); // Settings.
  ASSERT(!SDL_TextInputActive(other));
  click(other, 266, 83); // Custom.
  click(other, 65, 136);  // Red = 0x12.
  click(other, 99, 163);  // Green = 0x34.
  click(other, 133, 190); // Blue = 0x56.
  ASSERT_EQ(prefs.companion_color, 0x123456);
  click(other, 200, 83); // Black.
  click(other, 266, 83); // Reopening Custom recalls the last color.
  ASSERT_EQ(prefs.companion_theme, COMPANION_CUSTOM);
  ASSERT_EQ(prefs.companion_color, 0x123456);
  click(other, 200, 83);
  click(other, 100, 160);
  click(other, 100, 200);
  click(other, 100, 240);
  ASSERT(!prefs.companion_achievements);
  ASSERT_EQ(writes, 10);
  ASSERT_EQ(prefs.companion_theme, COMPANION_BLACK);
  ASSERT(!prefs.companion_inventory && !prefs.companion_map);
  click(other, 156, 20); // Only Settings remains.
  click(other, 100, 160);
  ASSERT(prefs.companion_inventory);
  click(other, 75, 20);
  click(other, 110, 140);
  click(other, 30, 80);
  companion_update(gb, true, true, glyphs);
  ASSERT_EQ(W8(wInventoryA), 5);

  SDL_Event event = {0};
  event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  event.window.windowID = SDL_GetWindowID(main);
  ASSERT(!desktop_companion_event(&event));
  event.window.windowID = SDL_GetWindowID(other);
  ASSERT(desktop_companion_event(&event));
  desktop_companion_close();
  ASSERT(!other_window(main));
  ASSERT(desktop_companion_apply(main, &prefs, stored));
  ASSERT(other_window(main));
  companion_clear();
  desktop_companion_close();
  SDL_DestroyWindow(main);
  SDL_Quit();
  free(rom);
  free(gb->samples);
  free(gb);
  return 0;
}
