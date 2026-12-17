#include "ui/settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const filter_keys[FILTERS] = {"sharp", "scanlines", "lcd", "crt", "xbrz", "hqx"};

static const char *const theme_keys[COMPANION_THEMES] = {"parchment", "forest", "black", "custom"};

static const char *const item_hud_keys[ITEM_HUD_MODES] = {"off", "on", "top_four"};

ItemHudMode settings_item_hud(const Settings *s) {
  // Original width has no four-item status bar. Remember the widescreen preference.
  if (s->widescreen == WIDE_OFF && s->extra_item_hud == ITEM_HUD_TOP_FOUR) return ITEM_HUD_ALL;
  return s->extra_item_hud;
}

void settings_default(Settings *s) {
  s->volume = 10;
  s->low_health_beep = true;
  s->fullscreen = false;
  s->filter = FILTER_SHARP;
  s->fill = false;
  s->widescreen = WIDE_OFF;
  s->dim_sides = true;
  s->gbc_colours = false;
  s->fast_text = false;
  s->quick_swap = false;
  s->fast_menus = false;
  s->ff_speed = 3;
  s->holdable_items = 2;
  s->extra_item_hud = ITEM_HUD_ALL;
  s->split_item_hud = false;
  s->dual_screen = false;
  s->companion_theme = COMPANION_FOREST;
  s->companion_color = 0x283850;
  s->companion_inventory = s->companion_map = s->companion_achievements = true;
  s->swap_screens = false;
  s->haptics = true;
  s->essence_tracker = false;
  s->d1_randomizer = false;
  s->pad_style = STYLE_AUTO;
  s->portable = false;
  s->error_log = false;
  s->version[0] = s->update[0] = 0;
  bindings_default(&s->bindings);
}

void settings_parse(Settings *s, const char *text) {
  char key[32], value[256];
  for (const char *p = text; p && *p;) {
    const char *eol = strchr(p, '\n');
    size_t len = eol ? (size_t)(eol - p) : strlen(p);
    char line[300];
    snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line ? len : sizeof line - 1), p);
    if (sscanf(line, " %31[a-z0-9_] = %255s", key, value) == 2) {
      if (!strcmp(key, "volume")) { int v = atoi(value); if (v >= 0 && v <= 10) s->volume = v; }
      else if (!strcmp(key, "low_health_beep") && (!strcmp(value, "on") || !strcmp(value, "off"))) s->low_health_beep = !strcmp(value, "on");
      else if (!strcmp(key, "fullscreen")) s->fullscreen = !strcmp(value, "on");
      else if (!strcmp(key, "scale")) s->fill = !strcmp(value, "fill");
      else if (!strcmp(key, "widescreen")) s->widescreen = !strcmp(value, "16:10") ? WIDE_16_10 : !strcmp(value, "on") ? WIDE_16_9 : WIDE_OFF;
      else if (!strcmp(key, "dim_sides")) s->dim_sides = !strcmp(value, "on");
      else if (!strcmp(key, "gbc_colours")) s->gbc_colours = !strcmp(value, "on");
      else if (!strcmp(key, "fast_text")) s->fast_text = !strcmp(value, "on");
      else if (!strcmp(key, "quick_swap")) s->quick_swap = !strcmp(value, "on");
      else if (!strcmp(key, "fast_menus")) s->fast_menus = !strcmp(value, "on");
      else if (!strcmp(key, "fast_forward")) { int v = atoi(value); if (v >= FF_SPEED_MIN && v <= FF_SPEED_MAX) s->ff_speed = v; }
      else if (!strcmp(key, "four_slots")) s->holdable_items = !strcmp(value, "on") ? 4 : 2;
      else if (!strcmp(key, "holdable_items") && (!strcmp(value, "2") || !strcmp(value, "4") || !strcmp(value, "6"))) s->holdable_items = atoi(value);
      else if (!strcmp(key, "item_hud_layout") && (!strcmp(value, "bar") || !strcmp(value, "controller"))) s->split_item_hud = !strcmp(value, "bar");
      else if (!strcmp(key, "extra_item_hud")) {
        for (int i = 0; i < ITEM_HUD_MODES; i++) if (!strcmp(value, item_hud_keys[i])) s->extra_item_hud = (ItemHudMode)i;
      }
      else if (!strcmp(key, "d1_randomizer")) s->d1_randomizer = !strcmp(value, "on");
      else if (!strcmp(key, "essence_tracker")) s->essence_tracker = !strcmp(value, "on");
      else if (!strcmp(key, "swap_screens")) s->swap_screens = !strcmp(value, "on");
      else if (!strcmp(key, "dual_screen")) s->dual_screen = !strcmp(value, "on");
      else if (!strcmp(key, "companion_theme")) {
        for (int i = 0; i < COMPANION_THEMES; i++) if (!strcmp(value, theme_keys[i])) s->companion_theme = (CompanionTheme)i;
      }
      else if (!strcmp(key, "companion_color") && strlen(value) == 6 &&
               strspn(value, "0123456789abcdefABCDEF") == 6) s->companion_color = (unsigned)strtoul(value, NULL, 16);
      else if (!strcmp(key, "companion_inventory") && (!strcmp(value, "on") || !strcmp(value, "off"))) s->companion_inventory = !strcmp(value, "on");
      else if (!strcmp(key, "companion_achievements") && (!strcmp(value, "on") || !strcmp(value, "off"))) s->companion_achievements = !strcmp(value, "on");
      else if (!strcmp(key, "companion_map") && (!strcmp(value, "on") || !strcmp(value, "off"))) s->companion_map = !strcmp(value, "on");
      else if (!strcmp(key, "haptics")) s->haptics = !strcmp(value, "on");
      else if (!strcmp(key, "filter")) {
        for (int i = 0; i < FILTERS; i++) if (!strcmp(value, filter_keys[i])) s->filter = (ScreenFilter)i;
      }
      else if (!strcmp(key, "controller_style")) {
        for (int i = 0; i < STYLES; i++) if (!strcmp(value, pad_style_keys[i])) s->pad_style = (PadStyle)i;
      }
      else if (!strcmp(key, "keys") || !strcmp(key, "pads")) bindings_parse_line(&s->bindings, key, value);
    }
    p = eol ? eol + 1 : NULL;
  }
}

int settings_format(const Settings *s, char *out, size_t size) {
  int n = snprintf(out, size, "volume=%d\nlow_health_beep=%s\nfullscreen=%s\nfilter=%s\nscale=%s\nwidescreen=%s\ndim_sides=%s\ngbc_colours=%s\nfast_text=%s\nfast_menus=%s\nfast_forward=%d\nquick_swap=%s\nholdable_items=%d\nextra_item_hud=%s\nhaptics=%s\ncontroller_style=%s\n",
                   s->volume, s->low_health_beep ? "on" : "off", s->fullscreen ? "on" : "off", filter_keys[s->filter], s->fill ? "fill" : "pixel", s->widescreen == WIDE_16_10 ? "16:10" : s->widescreen == WIDE_16_9 ? "on" : "off", s->dim_sides ? "on" : "off", s->gbc_colours ? "on" : "off",
                   s->fast_text ? "on" : "off", s->fast_menus ? "on" : "off", s->ff_speed, s->quick_swap ? "on" : "off", s->holdable_items, item_hud_keys[s->extra_item_hud],
                   s->haptics ? "on" : "off", pad_style_keys[s->pad_style < STYLES ? s->pad_style : STYLE_AUTO]);
  if (n < (int)size) n += snprintf(out + n, size - n, "item_hud_layout=%s\n", s->split_item_hud ? "bar" : "controller");
  if (n < (int)size) n += snprintf(out + n, size - n, "dual_screen=%s\nswap_screens=%s\n", s->dual_screen ? "on" : "off", s->swap_screens ? "on" : "off");
  if (n < (int)size) n += snprintf(out + n, size - n, "d1_randomizer=%s\n", s->d1_randomizer ? "on" : "off");
  if (n < (int)size) n += snprintf(out + n, size - n, "essence_tracker=%s\n", s->essence_tracker ? "on" : "off");
  if (n < (int)size) n += bindings_format(&s->bindings, out + n, size - n);
  if (n < (int)size) n += snprintf(out + n, size - n, "companion_theme=%s\ncompanion_color=%06X\ncompanion_inventory=%s\ncompanion_map=%s\ncompanion_achievements=%s\n",
      theme_keys[s->companion_theme], s->companion_color, s->companion_inventory ? "on" : "off", s->companion_map ? "on" : "off", s->companion_achievements ? "on" : "off");
  return n;
}

void settings_menu_open(SettingsMenu *m, bool phone) {
  m->sel = SET_VOLUME;
  m->phone = phone;
}

bool settings_row_shown(const SettingsMenu *m, const Settings *s, SettingsRow r) {
  if (r == SET_ITEM_HUD_LAYOUT) return s->holdable_items == 6 && s->extra_item_hud == ITEM_HUD_ALL && s->widescreen != WIDE_OFF;
  if (r == SET_EXTRA_ITEM_HUD) return s->holdable_items == 6;
  if (r == SET_MODS) return false; // Deferred until the mods release.
  if (r == SET_SWAP_SCREENS) return m->phone && s->dual_screen;
  if (r == SET_HAPTICS) return m->phone;
  if (r == SET_FULLSCREEN || r == SET_PORTABLE) return !m->phone;
  return true;
}

static void step(SettingsMenu *m, const Settings *s, int dir) {
  do m->sel = (SettingsRow)((m->sel + dir + SET_ROWS) % SET_ROWS);
  while (!settings_row_shown(m, s, m->sel));
}

MenuAction settings_press(SettingsMenu *m, Settings *s, UiButton b, SettingsRow *picked) {
  int dir = b == UI_LEFT ? -1 : b == UI_RIGHT ? 1 : 0;
  switch (b) {
  case UI_UP: step(m, s, -1); return MENU_NONE;
  case UI_DOWN: step(m, s, 1); return MENU_NONE;
  case UI_BACK: return MENU_BACK;
  case UI_ACCEPT:
    if (m->sel == SET_MODS || m->sel == SET_CONTROLS || m->sel == SET_ACHIEVEMENTS || m->sel == SET_SYNC || (m->sel == SET_VERSION && s->update[0]) || (m->sel == SET_ERROR_LOG && s->error_log)) { *picked = m->sel; return MENU_PICK; }
    dir = 1;
    break;
  default: break;
  }
  switch (m->sel) {
  case SET_VOLUME: s->volume = s->volume + dir < 0 ? 0 : s->volume + dir > 10 ? 10 : s->volume + dir; break;
  case SET_LOW_HEALTH_BEEP: if (dir) s->low_health_beep = !s->low_health_beep; break;
  case SET_SCREEN: s->filter = (ScreenFilter)((s->filter + dir + FILTERS) % FILTERS); break;
  case SET_SWAP_SCREENS: if (dir) s->swap_screens = !s->swap_screens; break;
  case SET_DUAL_SCREEN: if (dir) s->dual_screen = !s->dual_screen; break;
  case SET_SCALE: if (dir) s->fill = !s->fill; break;
  case SET_WIDESCREEN: s->widescreen = (s->widescreen + dir + WIDE_MODES) % WIDE_MODES; break;
  case SET_DIM_SIDES: if (dir) s->dim_sides = !s->dim_sides; break;
  case SET_COLOURS: if (dir) s->gbc_colours = !s->gbc_colours; break;
  case SET_FULLSCREEN: if (dir) s->fullscreen = !s->fullscreen; break;
  case SET_FAST_TEXT: if (dir) s->fast_text = !s->fast_text; break;
  case SET_FAST_MENUS: if (dir) s->fast_menus = !s->fast_menus; break;
  case SET_FF_SPEED: s->ff_speed = FF_SPEED_MIN + (s->ff_speed - FF_SPEED_MIN + dir + FF_SPEEDS) % FF_SPEEDS; break;
  case SET_QUICK_SWAP: if (dir) s->quick_swap = !s->quick_swap; break;
  case SET_HOLDABLE_ITEMS: s->holdable_items = 2 + (s->holdable_items - 2 + 2 * dir + 6) % 6; break;
  case SET_ITEM_HUD_LAYOUT: if (dir) s->split_item_hud = !s->split_item_hud; break;
  case SET_EXTRA_ITEM_HUD: {
    int modes = s->widescreen == WIDE_OFF ? 2 : ITEM_HUD_MODES;
    if (dir) s->extra_item_hud = (settings_item_hud(s) + modes + dir) % modes;
    break;
  }
  case SET_HAPTICS: if (dir) s->haptics = !s->haptics; break;
  case SET_PAD_STYLE: s->pad_style = (PadStyle)((s->pad_style + dir + STYLES) % STYLES); break;
  case SET_PORTABLE: if (dir) s->portable = !s->portable; break;
  default: break;
  }
  return MENU_NONE;
}
