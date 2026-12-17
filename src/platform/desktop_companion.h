#pragma once
#include <SDL3/SDL.h>

#include "ui/settings.h"

bool desktop_companion_apply(SDL_Window *game_window, Settings *settings, void (*store)(void));
void desktop_companion_tick(void);
void desktop_companion_close(void);
// Companion pointer and window events stay out of the game's input queue.
bool desktop_companion_event(const SDL_Event *event);
