// The desktop companion lives on the game thread. Each window owns its renderer
// and textures. An equip click is applied at the next game tick, like Android.
#include "platform/desktop_companion.h"
#include "platform/companion.h"
#include "game/features.h"
#include "game/game.h"
#include "wide/item.h"
#include <string.h>

enum { WIDTH = 320, HEIGHT = 320, TAB_INVENTORY = 1, TAB_MAP, TAB_SETTINGS, TOGGLE_INVENTORY, TOGGLE_MAP, THEME = 6, SLOT = 10, ITEM = 32, FLOOR = 70, CHANNEL = 80, SLIDER_X = 47 };
enum { INK = 0x19261f, PANEL = 0x304137, PAPER = 0xf5efda, GOLD = 0xefcf81 };
static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *icons, *map_texture;
static GB *game;
static bool seasons, playable, art_valid, map_valid;
static int tab = TAB_INVENTORY;
static Settings *prefs;
static void (*store_preferences)(void);
static const char *const theme_names[] = {"Parchment", "Forest", "Black", "Custom"};
static const int backgrounds[] = {0xf1e6be, INK, 0};
static unsigned drag_color;
static SDL_FingerID drag_finger;
static bool touch_drag;
static InventoryArt art;
static uint8_t icon_page[256], glyph[HUD_SLOTS];
static int selected, pending_item, pending_slot, pressed, selected_floor, flashed_slot;
static Uint64 next_frame, flash_end;
static OverworldMap world;
static DungeonMap dungeon;
static struct { SDL_FRect rect; int action; } buttons[32];
static int button_count;

static bool dragging_color(void) { return pressed >= CHANNEL && pressed < CHANNEL+3; }

static unsigned background(void) {
  if (prefs->companion_theme == COMPANION_CUSTOM)
    return dragging_color() ? drag_color : prefs->companion_color;
  return backgrounds[prefs->companion_theme];
}

static float linear_channel(unsigned value) {
  float c = (float)(value & 255) / 255;
  return c <= 0.04045f ? c / 12.92f : SDL_powf((c+0.055f)/1.055f, 2.4f);
}

static int page_text(void) {
  if (prefs->companion_theme != COMPANION_CUSTOM) return prefs->companion_theme == COMPANION_PARCHMENT ? INK : PAPER;
  unsigned rgb = background();
  float luminance = 0.2126f*linear_channel(rgb >> 16) + 0.7152f*linear_channel(rgb >> 8) + 0.0722f*linear_channel(rgb);
  return luminance > 0.179f ? 0 : 0xffffff;
}

static void color(int rgb) {
  SDL_SetRenderDrawColor(renderer, rgb >> 16, (rgb >> 8) & 255, rgb & 255, 255);
}

static void label(float x, float y, const char *s, int rgb) {
  color(rgb);
  SDL_RenderDebugText(renderer, x, y, s);
}

static SDL_FRect button(int action, float x, float y, float w, float h, bool active) {
  SDL_FRect rect = {x, y, w, h};
  color(active ? GOLD : PANEL);
  SDL_RenderFillRect(renderer, &rect);
  if (action && button_count < (int)SDL_arraysize(buttons)) {
    buttons[button_count].action = action;
    buttons[button_count++].rect = rect;
  }
  return rect;
}

static bool loaded(void) {
  return game && !memcmp(game->wram[0] + 0x5b2, seasons ? "Z11216-0" : "Z21216-0", 8);
}

static bool can_equip(void) {
  return playable && loaded() && !game->wram[0][0xc04] && features_touch_available(game);
}

static SDL_Texture *texture(int w, int h) {
  SDL_Texture *t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
  if (t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
  return t;
}

static void update_icons(void) {
  const uint8_t *page = game->wram[0] + 0x600;
  if (art_valid && icons && !memcmp(icon_page, page, sizeof icon_page)) return;
  if (!art_valid) inventory_load_art(game->rom, game->rom_size, seasons, &art);
  if (!icons) icons = texture(16, 32*16);
  if (!icons) return;
  uint32_t pixels[32][256] = {0};
  for (int id = 1; id < 32; id++)
    inventory_item_icon(game->rom, game->rom_size, seasons, id, page, &art, pixels[id]);
  SDL_UpdateTexture(icons, NULL, pixels, 16 * sizeof(uint32_t));
  SDL_SetTextureBlendMode(icons, SDL_BLENDMODE_BLEND);
  memcpy(icon_page, page, sizeof icon_page);
  art_valid = true;
}

static void icon(int id, SDL_FRect cell, int size) {
  if (!id || id >= 32 || !icons) return;
  SDL_FRect src = {0, id * 16, 16, 16};
  SDL_FRect dst = {cell.x + (int)(cell.w-size)/2, cell.y + (int)(cell.h-size)/2, size, size};
  SDL_RenderTexture(renderer, icons, &src, &dst);
}

static const char *slot_label(int slot, char buf[2]) {
  static const HudSlot order[] = {HUD_A, HUD_B, HUD_X, HUD_Y, HUD_L, HUD_R};
  static const char *const shapes[] = {"", "X", "O", "Sq", "Tri"};
  int code = glyph[order[slot]];
  if (code > 0 && code < (int)SDL_arraysize(shapes)) return shapes[code];
  buf[0] = code >= 32 ? code : "ABXYLR"[slot];
  buf[1] = 0;
  return buf;
}

static void inventory(void) {
  update_icons();
  int ids[18], count = 0;
  bool owned[32] = {false};
  int assigned[6] = {features_hud_item(game, wInventoryA), features_hud_item(game, wInventoryB)};
  for (int i = 0; i < 4; i++) assigned[2+i] = features.slot_item[i];
  for (int i = 0; i < 18; i++) {
    int id = i < 2 ? assigned[i] : mem_rd(game, wInventoryStorage + i - 2);
    if (id > 0 && id < 32 && !owned[id]) {
      owned[id] = true;
      ids[count++] = id;
    }
  }
  bool equip = can_equip();
  if (!owned[selected] || !equip) selected = 0;
  label(12, 46, "Equipped", page_text());
  int slots = 2 + features.extra_slots;
  int step = 296 / slots;
  // Biggoron's Sword occupies both hands. A full inventory cannot stow both
  // displaced items, although an extra-slot assignment is still possible.
  bool room_for_sword = !assigned[0] || !assigned[1] || assigned[0] == 12 || assigned[1] == 12 ||
                        memchr(game->wram[0] + (wInventoryStorage - 0xc000), 0, 16) != NULL;
  for (int i = 0; i < slots; i++) {
    bool eligible = selected && (selected != 12 || i >= 2 || room_for_sword);
    bool flash = i == flashed_slot && SDL_GetTicks() < flash_end;
    SDL_FRect cell = button(eligible ? SLOT+i : 0, 12+i*step, 60, step-3, 40, flash);
    if (eligible) { color(GOLD); SDL_RenderRect(renderer, &cell); }
    char buf[2];
    label(cell.x+3, cell.y+3, slot_label(i, buf), flash ? INK : PAPER);
    icon(assigned[i], cell, 24);
  }
  label(12, 112, equip ? "Items" : "Items (equip during play)", page_text());
  for (int i = 0; i < count; i++) {
    int id = ids[i];
    SDL_FRect cell = button(equip ? ITEM+id : 0, 12+(i%4)*75, 126+(i/4)*38, 71, 35, selected == id);
    icon(id, cell, 32);
    int ammo = wide_item_count(seasons, id, game->wram[0]+0x600);
    if (ammo >= 0) {
      char s[8];
      SDL_snprintf(s, sizeof s, "%d", ammo);
      label(cell.x + cell.w - strlen(s)*8 - 2, cell.y + cell.h-10, s, selected == id ? INK : PAPER);
    }
  }
  if (!count) label(12, 128, "No items yet", page_text());
}

static void update_map(void) {
  OverworldMap next = {0};
  DungeonMap floors = {0};
  overworld_map_state(seasons, game->wram[0], &next);
  if (next.plane == 2)
    dungeon_map_state(seasons, game->rom, game->rom_size, game->wram[0], game->wram[2], &floors);
  if (map_valid && !memcmp(&next, &world, sizeof next) && !memcmp(&floors, &dungeon, sizeof floors)) return;
  if (!map_valid || world.plane != next.plane || dungeon.index != floors.index ||
      dungeon.link_floor != floors.link_floor || !(floors.visible & (1 << selected_floor))) {
    selected_floor = floors.link_floor < floors.floors ? floors.link_floor : 0;
    if (floors.visible && !(floors.visible & (1 << selected_floor))) {
      selected_floor = 0;
      while (selected_floor < 7 && !(floors.visible & (1 << selected_floor))) selected_floor++;
    }
  }
  world = next;
  dungeon = floors;
  map_valid = true;
  SDL_DestroyTexture(map_texture);
  map_texture = NULL;
  static uint32_t pixels[DUNGEON_MAX_FLOORS * DUNGEON_FLOOR_PIXELS];
  int w, h;
  if (world.plane == 2) {
    if (!dungeon.visible) return;
    dungeon_map_pixels(seasons, game->rom, game->rom_size, &dungeon, pixels);
    w = 64; h = 64 * dungeon.floors;
  } else {
    w = overworld_map_width(&world); h = overworld_map_height(&world);
    if (!w || !h) return;
    overworld_map_pixels(game->rom, game->rom_size, &world, pixels);
  }
  map_texture = texture(w, h);
  if (map_texture) SDL_UpdateTexture(map_texture, NULL, pixels, w * sizeof(uint32_t));
}

static void map(void) {
  update_map();
  bool inside = world.plane == 2;
  if (!map_texture) {
    label(12, 48, inside ? "No mapped floors yet" : "Map unavailable", page_text());
    return;
  }
  int room = inside ? dungeon.link_cell : world.room;
  int cols = inside ? 8 : 16;
  int w = inside ? 64 : overworld_map_width(&world);
  int h = inside ? 64 : overworld_map_height(&world);
  int scale = inside ? 3 : 2;
  SDL_FRect src = {0, inside ? selected_floor * h : 0, w, h};
  SDL_FRect dst = {(WIDTH-w*scale)/2, 60+(256-h*scale)/2, w*scale, h*scale};
  if (inside) {
    label(12, 48, "Dungeon map", page_text());
    int x = 12;
    for (int i = 0; i < dungeon.floors; i++) {
      if (!(dungeon.visible & (1 << i))) continue;
      bool active = selected_floor == i;
      button(FLOOR+i, x, 63, 34, 21, active);
      char name[8];
      int floor = dungeon.base_floor+i;
      SDL_snprintf(name, sizeof name, floor < 3 ? "B%d" : "%dF", floor < 3 ? 3-floor : floor-2);
      label(x+8, 70, name, active ? INK : PAPER);
      x += 37;
    }
  } else {
    label(12, 46, seasons ? (world.plane ? "Subrosia" : "Holodrum") :
                              (world.plane ? "Labrynna - Past" : "Labrynna - Present"), page_text());
  }
  SDL_RenderTexture(renderer, map_texture, &src, &dst);
  int x = (room % cols)*8+3, y = (room / cols)*8+3;
  if ((!inside || selected_floor == dungeon.link_floor) && x < w && y < h) {
    for (int dy = -3; dy <= 3; dy++) {
      int radius = 3 - SDL_abs(dy);
      SDL_FRect line = {dst.x+(x-radius)*scale, dst.y+(y+dy)*scale, (2*radius+1)*scale, scale};
      color(INK); SDL_RenderFillRect(renderer, &line);
      if (radius) {
        line.x += scale; line.w -= 2*scale;
        color(GOLD); SDL_RenderFillRect(renderer, &line);
      }
    }
  }
}

static void color_sliders(void) {
  const char *names[] = {"R", "G", "B"};
  const int tints[] = {0xff9791, 0x9dde9b, 0x9abaff};
  unsigned rgb = background();
  char hex[8];
  SDL_snprintf(hex, sizeof hex, "#%06X", rgb);
  label(252, 110, hex, page_text());
  for (int i = 0; i < 3; i++) {
    int y = 124+i*27;
    button(CHANNEL+i, 12, y, 296, 24, false);
    label(22, y+8, names[i], PAPER);
    int value = (rgb >> (16-8*i)) & 255;
    SDL_FRect track = {SLIDER_X, y+10, 256, 4};
    color(INK); SDL_RenderFillRect(renderer, &track);
    track.w = value;
    color(tints[i]); SDL_RenderFillRect(renderer, &track);
    SDL_FRect thumb = {SLIDER_X+value-2, y+4, 5, 16};
    color(PAPER); SDL_RenderFillRect(renderer, &thumb);
  }
}

static void settings_page(void) {
  label(12, 54, "Background", page_text());
  for (int i = 0; i < COMPANION_THEMES; i++) {
    bool active = i == (int)prefs->companion_theme;
    SDL_FRect r = button(THEME+i, 12+i*75, 70, 73, 32, active);
    label(r.x+(r.w-strlen(theme_names[i])*8)/2, r.y+12, theme_names[i], active ? INK : PAPER);
  }
  int top = 126;
  if (prefs->companion_theme == COMPANION_CUSTOM) {
    color_sliders();
    top = 216;
  }
  label(12, top, "Visible tabs", page_text());
  for (int i = 0; i < 2; i++) {
    bool shown = i ? prefs->companion_map : prefs->companion_inventory;
    SDL_FRect r = button(TOGGLE_INVENTORY+i, 12, top+16+i*40, 296, 36, false);
    label(22, r.y+14, i ? "Map" : "Inventory", PAPER);
    label(272, r.y+14, shown ? "On" : "Off", shown ? GOLD : PAPER);
  }
}

static void draw(void) {
  if (!renderer) return;
  button_count = 0;
  color(background());
  SDL_RenderClear(renderer);
  const char *names[] = {"Inventory", "Map", "Settings"};
  int step = 300 / (1 + prefs->companion_inventory + prefs->companion_map);
  int x = 12;
  for (int id = TAB_INVENTORY; id <= TAB_SETTINGS; id++) {
    if ((id == TAB_INVENTORY && !prefs->companion_inventory) || (id == TAB_MAP && !prefs->companion_map)) continue;
    bool active = tab == id;
    const char *name = names[id-TAB_INVENTORY];
    SDL_FRect cell = button(id, x, 8, step-4, 28, active);
    label(cell.x + (cell.w-strlen(name)*8)/2, cell.y+10, name, active ? INK : PAPER);
    x += step;
  }
  if (tab == TAB_SETTINGS) settings_page();
  else if (!loaded()) label(12, 64, tab == TAB_MAP ? "Open a save to see your map." : "Open a save to see your items.", page_text());
  else if (tab == TAB_MAP) map();
  else inventory();
  SDL_RenderPresent(renderer);
}

void companion_clear(void) {
  game = NULL;
  selected = pending_item = pressed = 0;
  playable = art_valid = map_valid = false;
  flash_end = next_frame = 0;
  draw();
}

bool companion_update(GB *gb, bool is_seasons, bool playing, const uint8_t glyphs[HUD_SLOTS]) {
  game = gb;
  seasons = is_seasons;
  playable = playing;
  memcpy(glyph, glyphs, sizeof glyph);
  if (!window) return false;
  bool saved_extra = false;
  if (pending_item) {
    if (can_equip() && features_touch_equip(gb, pending_slot, pending_item)) {
      flashed_slot = pending_slot;
      flash_end = SDL_GetTicks()+300;
      selected = 0;
      saved_extra = pending_slot >= 2;
    }
    pending_item = 0;
    next_frame = 0;
  }
  Uint64 now = SDL_GetTicks();
  if (now >= next_frame) { draw(); next_frame = now+80; }
  return saved_extra;
}

static void place_window(SDL_Window *game_window) {
  SDL_DisplayID primary = SDL_GetDisplayForWindow(game_window), target = primary;
  int count;
  SDL_DisplayID *displays = SDL_GetDisplays(&count);
  for (int i = 0; displays && i < count; i++) {
    if (displays[i] != primary) { target = displays[i]; break; }
  }
  SDL_free(displays);
  SDL_Rect bounds;
  if (!SDL_GetDisplayUsableBounds(target, &bounds)) return;
  int w, h, x, y, game_w;
  SDL_GetWindowSize(window, &w, &h);
  SDL_GetWindowPosition(game_window, &x, &y);
  SDL_GetWindowSize(game_window, &game_w, NULL);
  if (target == primary) {
    x = x+game_w+8+w <= bounds.x+bounds.w ? x+game_w+8 : x-w-8;
  } else {
    x = bounds.x + (bounds.w-w)/2;
    y = bounds.y + (bounds.h-h)/2;
  }
  SDL_SetWindowPosition(window, SDL_clamp(x, bounds.x, bounds.x+SDL_max(0,bounds.w-w)),
                        SDL_clamp(y, bounds.y+24, bounds.y+SDL_max(24,bounds.h-h)));
}

void desktop_companion_close(void) {
  if (!window) return;
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  renderer = NULL; window = NULL; icons = map_texture = NULL;
  selected = pending_item = pressed = 0;
  art_valid = map_valid = false;
}

bool desktop_companion_apply(SDL_Window *game_window, Settings *settings, void (*store)(void)) {
  prefs = settings;
  store_preferences = store;
  if (!prefs->dual_screen) { desktop_companion_close(); return true; }
  if ((tab == TAB_INVENTORY && !prefs->companion_inventory) || (tab == TAB_MAP && !prefs->companion_map))
    tab = prefs->companion_inventory ? TAB_INVENTORY : prefs->companion_map ? TAB_MAP : TAB_SETTINGS;
  if (window) { draw(); return true; }
  if (!SDL_CreateWindowAndRenderer("Oracles - Companion", 440, 440,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN, &window, &renderer)) return false;
  SDL_SetWindowMinimumSize(window, WIDTH, HEIGHT);
  SDL_SetRenderLogicalPresentation(renderer, WIDTH, HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
  place_window(game_window);
  SDL_ShowWindow(window);
  SDL_RaiseWindow(game_window);
  draw();
  return true;
}

static int hit(float x, float y) {
  SDL_FPoint point = {x, y};
  for (int i = 0; i < button_count; i++)
    if (SDL_PointInRectFloat(&point, &buttons[i].rect)) return buttons[i].action;
  return 0;
}

bool desktop_companion_event(const SDL_Event *ev) {
  if (!window || SDL_GetWindowFromEvent(ev) != window) return false;
  // Keyboard shortcuts and controller input still operate the game from either window.
  if (ev->type == SDL_EVENT_KEY_DOWN || ev->type == SDL_EVENT_KEY_UP) return false;
  if (ev->type == SDL_EVENT_WINDOW_EXPOSED || ev->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) draw();
  float x, y;
  bool down = false, motion = false;
  bool finger = ev->type == SDL_EVENT_FINGER_DOWN || ev->type == SDL_EVENT_FINGER_UP || ev->type == SDL_EVENT_FINGER_MOTION;
  if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev->type == SDL_EVENT_MOUSE_BUTTON_UP) {
    if (ev->button.which == SDL_TOUCH_MOUSEID || ev->button.button != SDL_BUTTON_LEFT) return true;
    x = ev->button.x; y = ev->button.y;
    down = ev->button.down;
  } else if (ev->type == SDL_EVENT_MOUSE_MOTION) {
    if (!dragging_color() || ev->motion.which == SDL_TOUCH_MOUSEID) return true;
    x = ev->motion.x; y = ev->motion.y;
    motion = true;
  } else if (finger) {
    motion = ev->type == SDL_EVENT_FINGER_MOTION;
    if (ev->tfinger.touchID == SDL_MOUSE_TOUCHID || (motion && !dragging_color())) return true;
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    x = ev->tfinger.x*w; y = ev->tfinger.y*h;
    down = ev->type == SDL_EVENT_FINGER_DOWN;
  } else {
    if (ev->type == SDL_EVENT_WINDOW_FOCUS_LOST || (ev->type == SDL_EVENT_FINGER_CANCELED &&
        (!dragging_color() || (touch_drag && ev->tfinger.fingerID == drag_finger)))) {
      pressed = 0;
      draw();
    }
    return true;
  }
  if (dragging_color() && (finger != touch_drag || (finger && ev->tfinger.fingerID != drag_finger))) return true;
  float lx, ly;
  if (!SDL_RenderCoordinatesFromWindow(renderer, x, y, &lx, &ly)) return true;
  int action = hit(lx, ly);
  if (down) {
    pressed = action;
    if (!dragging_color()) return true;
    touch_drag = finger;
    if (finger) drag_finger = ev->tfinger.fingerID;
    drag_color = prefs->companion_color;
  }
  if (dragging_color()) {
    int shift = (2 - (pressed-CHANNEL)) * 8;
    unsigned value = (unsigned)SDL_clamp(SDL_roundf(lx-SLIDER_X), 0, 255);
    drag_color = (drag_color & ~(255u << shift)) | (value << shift);
    if (!down && !motion) {
      prefs->companion_color = drag_color;
      pressed = 0;
      store_preferences();
    }
    draw();
    return true;
  }
  if (action && action == pressed) {
    if (action <= TAB_SETTINGS) { tab = action; selected = 0; }
    else if (action == TOGGLE_INVENTORY || action == TOGGLE_MAP || (action >= THEME && action < THEME+COMPANION_THEMES)) {
      if (action == TOGGLE_INVENTORY) prefs->companion_inventory = !prefs->companion_inventory;
      else if (action == TOGGLE_MAP) prefs->companion_map = !prefs->companion_map;
      else prefs->companion_theme = (CompanionTheme)(action-THEME);
      store_preferences();
    }
    else if (action >= FLOOR) selected_floor = action-FLOOR;
    else if (action >= ITEM) selected = selected == action-ITEM ? 0 : action-ITEM;
    else { pending_item = selected; pending_slot = action-SLOT; }
    draw();
  }
  pressed = 0;
  return true;
}
