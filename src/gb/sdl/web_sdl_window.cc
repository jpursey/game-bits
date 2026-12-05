// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/sdl/sdl_window.h"

namespace gb {

// A page's canvas is in CSS pixels, which the browser already scales.
float GetWindowContentScale(SDL_Window* window) { return 1.0f; }

}  // namespace gb
