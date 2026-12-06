// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_SDL_SDL_WINDOW_H_
#define GB_SDL_SDL_WINDOW_H_

#include "SDL3/SDL.h"

namespace gb {

// Returns the scale `window`'s content should be drawn at: 1.0 at 100%, 1.5
// on a display scaled to 150%. This is the content scale of the display the
// window is on, which changes when the window moves to another display or the
// user changes the display's scale
// (SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED). Always 1.0 in a web build, where
// the browser scales the page itself. Returns 1.0 if SDL can't tell.
float GetWindowContentScale(SDL_Window* window);

}  // namespace gb

#endif  // GB_SDL_SDL_WINDOW_H_
