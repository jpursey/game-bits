set(sdl_template_SOURCE
  main.cc
)

set(sdl_template_DEPS
  absl::log
  absl::log_globals
  absl::statusor
  absl::strings
  absl::time
  gb_base
  gb_cli
  gb_file
  gb_game
  gb_pilot
  gb_pilot_script
  gb_pilot_sdl
  sdl2
  sdl2_main
)

gb_add_win_executable(sdl_template)

# The files the game reads at run time, from the template's assets folder. A
# web build packs them into sdl_template.data, beside the page.
gb_pack_assets(sdl_template "${CURRENT_DIR}/assets" welcome.txt)
