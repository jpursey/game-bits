## Copyright (c) 2020 John Pursey
##
## Use of this source code is governed by an MIT-style License that can be found
## in the LICENSE file or at https://opensource.org/licenses/MIT.

if (EMSCRIPTEN)
  set(gb_sdl_internal_SOURCE web_sdl_window.cc)
  set(gb_sdl_internal_TEST_SOURCE web_sdl_window_test.cc)
else()
  set(gb_sdl_internal_SOURCE gen_sdl_window.cc)
  set(gb_sdl_internal_TEST_SOURCE gen_sdl_window_test.cc)
endif()

set(gb_sdl_SOURCE
  ${gb_sdl_internal_SOURCE}
  sdl_glog.cc sdl_glog.h
  sdl_window.h
)

set(gb_sdl_DEPS
  absl::check
  absl::log
  sdl3
)

set(gb_sdl_TEST_SOURCE
  ${gb_sdl_internal_TEST_SOURCE}
  sdl_glog_test.cc
)
set(gb_sdl_TEST_DEPS
  gb_test
)

gb_add_library(gb_sdl)
