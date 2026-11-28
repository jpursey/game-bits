## Copyright (c) 2020 John Pursey
##
## Use of this source code is governed by an MIT-style License that can be found
## in the LICENSE file or at https://opensource.org/licenses/MIT.

cmake_minimum_required (VERSION 3.15)

################################################################################
## Set project configuration
################################################################################

project(BlockWorld C CXX)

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
## Game Source
################################################################################

# Extra warnings and errors for example code
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Werror)
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  add_compile_options(/WX)
endif()

# Picks the implementation of block_world_backend.h for the platform's render
# backend (webgpu_ on the web, vulkan_ elsewhere), and its libraries.
if (EMSCRIPTEN)
  set(block_world_backend_SOURCE
    webgpu_block_world_backend.cc
  )
  set(block_world_backend_DEPS
    gb_render_webgpu
  )
else()
  set(block_world_backend_SOURCE
    vulkan_block_world_backend.cc
  )
  set(block_world_backend_DEPS
    gb_render_vulkan
    gb_render_vulkan_sdl
  )
endif()

set(block_world_SOURCE
  base_state.cc base_state.h
  block.h
  block_world.cc block_world.h
  block_world_backend.h
  ${block_world_backend_SOURCE}
  camera.cc camera.h
  chunk.cc chunk.h
  cube.h
  game_types.h
  gui_fonts.h
  main.cc
  play_state.cc play_state.h
  scene_types.h
  states.cc states.h
  title_state.cc title_state.h
  world.cc world.h
  world_resources.cc world_resources.h
)

set(block_world_DEPS
  absl::check
  absl::log
  absl::statusor
  absl::strings
  gb_base
  gb_cli
  gb_file
  gb_game
  gb_image
  gb_imgui
  gb_imgui_sdl
  gb_message
  gb_pilot
  gb_pilot_script
  gb_pilot_sdl
  gb_render
  gb_resource
  sdl2
  sdl2_main
  stb_perlin
  ${block_world_backend_DEPS}
)

gb_add_win_executable(block_world)

# The files the game reads at run time, from Game Bits' assets folder, and the
# fonts' licenses. A web build packs them into block_world.data, beside the
# page.
gb_pack_assets(block_world "${GB_DIR}/assets"
  "fonts/chunk_five/ChunkFive-Regular.otf"
  "fonts/chunk_five/SIL Open Font License.txt"
  "fonts/komika_text/KOMTXT__.ttf"
  "fonts/komika_text/Apostrophic Labs License.txt"
  "fonts/source_code_pro/SourceCodePro-Medium.otf"
  "fonts/source_code_pro/SIL Open Font License.txt"
  "textures/block.png"
)

gb_embed_shader(block_world shaders/block.vert shaders/block_vert.h
  kBlockVertexShader)
gb_embed_shader(block_world shaders/block.frag shaders/block_frag.h
  kBlockFragmentShader)
gb_embed_shader(block_world shaders/block_pool.vert shaders/block_pool_vert.h
  kBlockPoolVertexShader)

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT block_world)
