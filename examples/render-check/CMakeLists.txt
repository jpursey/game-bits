## Copyright (c) 2026 John Pursey
##
## Use of this source code is governed by an MIT-style License that can be found
## in the LICENSE file or at https://opensource.org/licenses/MIT.

cmake_minimum_required (VERSION 3.15)

################################################################################
## Set project configuration
################################################################################

project(RenderCheck C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

################################################################################
# Game Bits configuration
################################################################################

STRING(REGEX REPLACE "\\\\" "/" CURRENT_DIR ${CMAKE_CURRENT_LIST_DIR})
set(GB_DIR "${CURRENT_DIR}/../..")

add_subdirectory("${GB_DIR}" gb)
gb_config()
gb_external_libraries()

################################################################################
## Source
################################################################################

# Extra warnings and errors for example code
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Werror)
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  add_compile_options(/WX)
endif()

# Picks the implementation of render_check_backend.h for the platform's render
# backend (webgpu_ on the web, vulkan_ elsewhere), and its libraries.
if (EMSCRIPTEN)
  set(render_check_backend_SOURCE
    webgpu_render_check_backend.cc
  )
  set(render_check_backend_DEPS
    gb_render_webgpu
  )
else()
  set(render_check_backend_SOURCE
    vulkan_render_check_backend.cc
  )
  set(render_check_backend_DEPS
    gb_message
    gb_render_vulkan
    gb_render_vulkan_sdl
  )
endif()

set(render_check_SOURCE
  main.cc
  render_check.cc render_check.h
  render_check_backend.h
  ${render_check_backend_SOURCE}
)

set(render_check_DEPS
  absl::log
  absl::log_entry
  absl::log_sink
  absl::log_sink_registry
  absl::statusor
  absl::str_format
  absl::strings
  absl::synchronization
  absl::time
  gb_base
  gb_cli
  gb_file
  gb_game
  gb_imgui
  gb_imgui_sdl
  gb_pilot
  gb_pilot_script
  gb_pilot_sdl
  gb_render
  gb_resource
  sdl2
  sdl2_main
  ${render_check_backend_DEPS}
)

gb_add_win_executable(render_check)

gb_embed_shader(render_check shaders/pass.vert shaders/pass_vert.h
  kPassVertexShader)
gb_embed_shader(render_check shaders/pass_composite.frag
  shaders/pass_composite_frag.h kPassCompositeFragmentShader)
gb_embed_shader(render_check shaders/pass_depth.frag shaders/pass_depth_frag.h
  kPassDepthFragmentShader)
gb_embed_shader(render_check shaders/pass_depth_write.frag
  shaders/pass_depth_write_frag.h kPassDepthWriteFragmentShader)
gb_embed_shader(render_check shaders/pass_mist.frag shaders/pass_mist_frag.h
  kPassMistFragmentShader)
gb_embed_shader(render_check shaders/pass_water.frag shaders/pass_water_frag.h
  kPassWaterFragmentShader)
gb_embed_shader(render_check shaders/pool.vert shaders/pool_vert.h
  kPoolVertexShader)
gb_embed_shader(render_check shaders/quad.frag shaders/quad_frag.h
  kQuadFragmentShader)
gb_embed_shader(render_check shaders/quad.vert shaders/quad_vert.h
  kQuadVertexShader)
gb_embed_shader(render_check shaders/storage.frag shaders/storage_frag.h
  kStorageFragmentShader)
gb_embed_shader(render_check shaders/storage.vert shaders/storage_vert.h
  kStorageVertexShader)
gb_embed_shader(render_check shaders/unset.frag shaders/unset_frag.h
  kUnsetFragmentShader)
gb_embed_shader(render_check shaders/volume.frag shaders/volume_frag.h
  kVolumeFragmentShader)
gb_embed_shader(render_check shaders/volume.vert shaders/volume_vert.h
  kVolumeVertexShader)

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT render_check)
