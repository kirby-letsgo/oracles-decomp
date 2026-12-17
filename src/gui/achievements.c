#include "gui/widgets.h"
#include "platform/achievements.h"

static void badge(AchievementMenu *m, const Achievement *item, int size, UiColor fallback) {
  SDL_Texture *image = ra_badge_texture(m->renderer, item->id, item->earned);
  CLAY({.layout = {.sizing = {CLAY_SIZING_FIXED(gui_px(size)), CLAY_SIZING_FIXED(gui_px(size))},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}}}) {
    if (image) {
      CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .image = {.imageData = image}}) {}
    } else mark(item->earned, fallback);
  }
}

static void achievement_rows(AchievementMenu *m, const GuiTheme *t, const AchievementList *list) {
  m->sel = SDL_clamp(m->sel, 0, list->count - 1);
  const Achievement *item = &list->items[m->sel];
  CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0)}, .padding = CLAY_PADDING_ALL(gui_px(12)),
                   .childGap = gui_px(12), .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}}}) {
    badge(m, item, 48, t->accent);
    CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0)}, .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = gui_px(4)}}) {
      CLAY_TEXT(gui_str("%s   %u pts", list->status, item->points), text_line(SMALL, t->accent));
      CLAY_TEXT(gui_str("%s", item->description), gui_text(SMALL, t->paper));
    }
  }
  keep_visible(CLAY_ID("Awards"), CLAY_IDI("Award", m->sel));
  LIST("Awards") {
    for (int i = 0; i < list->count; i++) {
      const Achievement *a = &list->items[i];
      Clay_ElementId id = CLAY_IDI("Award", i);
      pick(id, true, &m->sel, i);
      bool selected = m->sel == i;
      ROW_(t, id, selected, ROW_H) {
        UiColor fg = row_fg(t, selected, true);
        badge(m, a, 32, selected ? fg : a->earned ? t->accent : t->muted);
        CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0)}}}) {
          CLAY_TEXT(gui_str("%s", a->title), gui_text(SMALL, fg));
        }
        label(a->pending ? "Pending" : a->earned ? "Earned" : a->unsupported ? "Unavailable" : a->progress[0] ? a->progress : "Locked", TAG, row_dim(t, selected));
      }
    }
  }
}

int gui_achievements(AchievementMenu *m, const GuiTheme *t, const GuiFrame *f) {
  gui_begin(page_scale(f));
  int tap = GUI_NONE;
  const char *user = ra_username();
  const AchievementList *list = ra_list();
  PAGE(t, f) {
    if (header(t, m->account || !user ? "RetroAchievements" : "Achievements", NULL)) tap = GUI_BACK;
    if (!m->account && list->count) {
      achievement_rows(m, t, list);
    } else {
      keep_visible(CLAY_ID("Account"), CLAY_IDI("AccountField", m->sel));
      LIST("Account") {
        if (user) {
          paragraph(gui_str("%s    Casual mode", user), TEXT, t->accent, 8, 8);
          paragraph(gui_str("%s", list->status), SMALL, t->paper, 0, 14);
          if (!ra_busy() && (m->account || ra_can_retry())) {
            m->sel = 0;
            if (list_row(t, (Row){.id = CLAY_IDI("AccountField", 0), .label = gui_str("%s", m->account ? "Sign out" : "Retry"),
                                  .enabled = true}, &m->sel, 0)) tap = 0;
          }
        } else if (ra_busy()) {
          paragraph(gui_str("%s", list->status), TEXT, t->paper, 8, 16);
        } else {
          const char *names[] = {"Username", "Password", "Sign in"};
          char mask[21] = {0};
          SDL_memset(mask, '*', SDL_min(20, SDL_strlen(m->input.password)));
          for (int i = 0; i < 3; i++) {
            const char *value = i == 0 ? m->input.name : i == 1 ? mask : "";
            if (SDL_strlen(value) > 20) value += SDL_strlen(value) - 20;
            Row row = {.id = CLAY_IDI("AccountField", i), .label = gui_str("%s", names[i]),
                       .value = gui_str("%s%s", value, m->input.editing == i ? "_" : ""), .enabled = true};
            if (list_row(t, row, &m->sel, i)) tap = i;
          }
          if (ra_login_failed())
            paragraph(gui_str("%s", list->status), SMALL, t->accent, 14, 0);
          paragraph(CLAY_STRING("Earn achievements in casual mode. Using a cheat pauses tracking for the rest of the session."), SMALL, t->muted, 16, 8);
        }
      }
    }
  }
  return tap;
}
