// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/sdl/sdl_window.h"
#include "gtest/gtest.h"

namespace gb {
namespace {

TEST(WebSdlWindowTest, ContentScaleIsOne) {
  ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_VIDEO)) << SDL_GetError();
  SDL_Window* window =
      SDL_CreateWindow("WebSdlWindowTest", 320, 200, SDL_WINDOW_HIDDEN);
  ASSERT_NE(window, nullptr) << SDL_GetError();
  EXPECT_EQ(GetWindowContentScale(window), 1.0f);
  SDL_DestroyWindow(window);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

}  // namespace
}  // namespace gb
