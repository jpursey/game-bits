// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/sdl/sdl_window.h"

namespace gb {

float GetWindowContentScale(SDL_Window* window) {
  // SDL returns 0 on failure.
  const float scale =
      SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(window));
  return scale > 0.0f ? scale : 1.0f;
}

}  // namespace gb
