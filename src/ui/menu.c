#include "ui/menu.h"

bool pause_enabled(const PauseMenu *m, PauseItem i) {
  return (i != PAUSE_SAVE || m->can_save) && (i != PAUSE_LOAD || m->can_load);
}

void pause_open(PauseMenu *m, bool can_save, bool can_load) {
  m->sel = PAUSE_RESUME;
  m->can_save = can_save;
  m->can_load = can_load;
}

MenuAction pause_press(PauseMenu *m, UiButton b, PauseItem *picked) {
  switch (b) {
  case UI_UP: case UI_DOWN: {
    int dir = b == UI_UP ? -1 : 1;
    do m->sel = (PauseItem)((m->sel + dir + PAUSE_ITEMS) % PAUSE_ITEMS);
    while (!pause_enabled(m, m->sel));
    return MENU_NONE;
  }
  case UI_ACCEPT: *picked = m->sel; return MENU_PICK;
  case UI_BACK: return MENU_BACK;
  default: return MENU_NONE;
  }
}

int slots_count(const SlotsMenu *m) { return UI_SLOTS + (m->mode == SLOT_EXPORT && m->slots[UI_SLOTS].used); }

bool slot_enabled(const SlotsMenu *m, int slot) {
  return m->mode == SLOT_IMPORT || m->mode == SLOT_SAVE || m->slots[slot].used;
}

void slots_open(SlotsMenu *m, SlotMode mode) {
  m->mode = mode;
  m->sel = 0;
  for (int i = 0; i < slots_count(m); i++)
    if (slot_enabled(m, i)) { m->sel = i; break; }
}

MenuAction slots_press(SlotsMenu *m, UiButton b, int *slot) {
  switch (b) {
  case UI_UP: case UI_DOWN: {
    int dir = b == UI_UP ? -1 : 1, start = m->sel;
    do m->sel = (m->sel + dir + slots_count(m)) % slots_count(m);
    while (!slot_enabled(m, m->sel) && m->sel != start);
    return MENU_NONE;
  }
  case UI_ACCEPT:
    if (!slot_enabled(m, m->sel)) return MENU_NONE;
    *slot = m->sel;
    return MENU_PICK;
  case UI_BACK: return MENU_BACK;
  default: return MENU_NONE;
  }
}
