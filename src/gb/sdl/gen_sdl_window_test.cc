// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/sdl/sdl_window.h"
#include "gtest/gtest.h"

namespace gb {
namespace {

TEST(GenSdlWindowTest, ContentScaleOfNoWindowIsOne) {
  EXPECT_EQ(GetWindowContentScale(nullptr), 1.0f);
}

TEST(GenSdlWindowTest, ContentScaleIsDisplays) {
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    GTEST_SKIP() << "No video: " << SDL_GetError();
  }
  SDL_Window* window =
      SDL_CreateWindow("GenSdlWindowTest", 320, 200, SDL_WINDOW_HIDDEN);
  ASSERT_NE(window, nullptr) << SDL_GetError();
  const float display_scale =
      SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(window));
  EXPECT_GT(display_scale, 0.0f);
  EXPECT_EQ(GetWindowContentScale(window), display_scale);
  SDL_DestroyWindow(window);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

}  // namespace
}  // namespace gb
