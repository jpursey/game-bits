## Copyright (c) 2020 John Pursey
##
## Use of this source code is governed by an MIT-style License that can be found
## in the LICENSE file or at https://opensource.org/licenses/MIT.

if (WIN32)
  set(gb_file_internal_SOURCE
    win_platform_file.cc
  )
  set(gb_file_internal_DEPS
    absl::algorithm_container
    absl::no_destructor
    re2
  )
  set(gb_file_internal_TEST_SOURCE
    win_local_file_protocol_drive_test.cc
    win_local_file_protocol_test.cc
    win_local_file_system_test.cc
  )
else()
  if (EMSCRIPTEN)
    set(gb_file_internal_SOURCE
      gen_platform_file.cc
      web_platform_file.cc
    )
  else()
    set(gb_file_internal_SOURCE
      gen_platform_file.cc
      linux_platform_file.cc
    )
  endif()
  set(gb_file_internal_TEST_SOURCE
    gen_local_file_protocol_test.cc
  )
endif()

set(gb_file_SOURCE
  chunk_reader.cc chunk_reader.h
  chunk_types.h
  chunk_writer.cc chunk_writer.h
  file.cc file.h
  file_protocol.cc file_protocol.h
  file_system.cc file_system.h
  file_types.h
  folder_file_protocol.cc folder_file_protocol.h
  local_file_protocol.cc local_file_protocol.h
  memory_file_protocol.cc memory_file_protocol.h
  path.cc path.h
  platform_file.h
  raw_file.cc raw_file.h
  ${gb_file_internal_SOURCE}
)

set(gb_file_TEST_SOURCE
  chunk_file_test.cc
  common_protocol_test.cc common_protocol_test.h
  path_test.cc
  file_protocol_test.cc
  file_system_test.cc
  file_test.cc
  local_file_protocol_test.cc
  memory_file_protocol_test.cc
  test_protocol.cc test_protocol.h
  test_protocol_test.cc
  ${gb_file_internal_TEST_SOURCE}
)

set(gb_file_DEPS
  absl::check
  absl::flat_hash_map
  absl::log
  absl::synchronization
  absl::time
  gb_base
  ${gb_file_internal_DEPS}
)

set(gb_file_TEST_DEPS
  gb_test
)

gb_add_library(gb_file)
