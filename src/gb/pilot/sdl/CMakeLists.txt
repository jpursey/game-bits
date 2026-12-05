## Copyright (c) 2026 John Pursey
##
## Use of this source code is governed by an MIT-style License that can be found
## in the LICENSE file or at https://opensource.org/licenses/MIT.

set(gb_pilot_sdl_SOURCE
  pilot_sdl.cc pilot_sdl.h
)

set(gb_pilot_sdl_TEST_SOURCE
  pilot_sdl_test.cc
)

set(gb_pilot_sdl_TEST_DEPS
  gb_test
)

set(gb_pilot_sdl_DEPS
  absl::algorithm_container
  absl::check
  absl::log
  absl::memory
  gb_pilot
  sdl3
)

gb_add_library(gb_pilot_sdl)
