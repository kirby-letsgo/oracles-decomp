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
  ASSERT(desktop_companion_enable(main, true));
  SDL_Window *other = other_window(main);
  ASSERT(other);
  ASSERT(desktop_companion_enable(main, true));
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
  click(other, 240, 20); // Map.
  click(other, 110, 140);
  click(other, 30, 80);
  companion_update(gb, true, true, glyphs);
  ASSERT_EQ(W8(wInventoryA), 5);
  click(other, 70, 20);  // Inventory again.
  click(other, 110, 140);
  click(other, 30, 80);
  companion_update(gb, true, true, glyphs);
  ASSERT_EQ(W8(wInventoryA), 3);

  SDL_Event event = {0};
  event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  event.window.windowID = SDL_GetWindowID(main);
  ASSERT(!desktop_companion_event(&event));
  event.window.windowID = SDL_GetWindowID(other);
  ASSERT(desktop_companion_event(&event));
  ASSERT(desktop_companion_enable(main, false));
  ASSERT(!other_window(main));
  ASSERT(desktop_companion_enable(main, true));
  ASSERT(other_window(main));
  companion_clear();
  desktop_companion_enable(main, false);
  SDL_DestroyWindow(main);
  SDL_Quit();
  free(rom);
  free(gb->samples);
  free(gb);
  return 0;
}
