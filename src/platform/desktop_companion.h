#pragma once
#include <SDL3/SDL.h>

bool desktop_companion_enable(SDL_Window *game_window, bool enabled);
// Companion pointer and window events stay out of the game's input queue.
bool desktop_companion_event(const SDL_Event *event);
