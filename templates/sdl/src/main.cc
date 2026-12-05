#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "SDL3/SDL.h"
#include "SDL3/SDL_main.h"
#include "absl/log/globals.h"
#include "absl/log/log.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/time/time.h"
#include "gb/base/context_builder.h"
#include "gb/base/init_logging.h"
#include "gb/base/validated_context.h"
#include "gb/cli/cli.h"
#include "gb/cli/cli_command_line.h"
#include "gb/cli/cli_path.h"
#include "gb/cli/run_command_line.h"
#include "gb/file/file_system.h"
#include "gb/file/local_file_protocol.h"
#include "gb/game/game.h"
#include "gb/pilot/pilot.h"
#include "gb/pilot/script/cli_pilot.h"
#include "gb/pilot/sdl/pilot_sdl.h"
#include "gb/sdl/sdl_window.h"

namespace {

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 720;

// Returns the folder named `name` in `folder`, or in the nearest folder above
// it that has one, or an empty path if there is none.
std::filesystem::path FindFolderAbove(std::filesystem::path folder,
                                      std::string_view name) {
  std::error_code error;
  while (!std::filesystem::is_directory(folder / name, error)) {
    if (folder == folder.parent_path()) {
      return {};
    }
    folder = folder.parent_path();
  }
  return folder / name;
}

// A game with an SDL window, which closing it or pressing Escape quits. It
// reads a file from its assets folder as it starts, and logs the input it gets,
// to show where a game would load its assets and handle its input.
//
// Its assets are read through file_system_, which has the "asset" protocol. It
// isn't the FileSystem in its context, which main() made for the command
// line's paths. Game Bits systems that read files (such as gb_resource or
// gb_imgui) find a FileSystem in the context they are given, so a game gives
// them file_system_.
class SdlTemplate final : public gb::Game {
 protected:
  bool Init(const std::vector<std::string_view>& args) override;
  bool Update(absl::Duration delta_time) override;
  void CleanUp() override;

 private:
  // Finds the assets folder in or above the program's own folder (bin/, or "/"
  // in a browser page), so it is found whatever folder the program is run in.
  // Makes it the "asset" protocol of file_system_, and reads a file from it.
  bool InitAssets();

  // Returns the scale to draw the window and game at: the display's (1.5 on a
  // display scaled to 150%), or 1.0 with a pilot script, so its sizes and
  // positions are the window's pixels on any display.
  float GetContentScale();

  // Handles one event, returning false if the game should quit.
  bool HandleEvent(const SDL_Event& event);

  std::unique_ptr<gb::FileSystem> file_system_;
  SDL_Window* window_ = nullptr;
  std::unique_ptr<gb::PilotSdl> pilot_sdl_;
};

bool SdlTemplate::Init(const std::vector<std::string_view>& args) {
  if (!InitAssets()) {
    return false;
  }
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    LOG(ERROR) << "Unable to initialize SDL: " << SDL_GetError();
    return false;
  }

  // The window is sized for the display it opens on before it is shown.
  window_ = SDL_CreateWindow("SDL Template", kWindowWidth, kWindowHeight,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
  if (window_ == nullptr) {
    LOG(ERROR) << "Could not create SDL window: " << SDL_GetError();
    return false;
  }
  const float scale = GetContentScale();
  if (scale != 1.0f) {
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    SDL_SetWindowSize(window_,
                      static_cast<int>(std::lround(kWindowWidth * scale)),
                      static_cast<int>(std::lround(kWindowHeight * scale)));
    SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED_DISPLAY(display),
                          SDL_WINDOWPOS_CENTERED_DISPLAY(display));
  }

  // With a pilot script (--pilot), the pilot gives the game its input. A
  // pilot that hides the window keeps it off the desktop from the start.
  gb::Pilot* pilot = Context().GetPtr<gb::Pilot>();
  if (pilot == nullptr || !pilot->IsWindowHidden()) {
    SDL_ShowWindow(window_);
  }

  // Some systems size a window asynchronously.
  SDL_SyncWindow(window_);
  int width = 0;
  int height = 0;
  SDL_GetWindowSize(window_, &width, &height);
  LOG(INFO) << "Window size: " << width << "x" << height;

  if (pilot != nullptr) {
    pilot_sdl_ = gb::PilotSdl::Create(pilot, window_);
    if (pilot_sdl_ == nullptr) {
      return false;
    }
  }
  return true;
}

bool SdlTemplate::InitAssets() {
  // SDL owns the path.
  const char* base_path = SDL_GetBasePath();
  if (base_path == nullptr) {
    LOG(ERROR) << "Could not find the program's folder: " << SDL_GetError();
    return false;
  }
  // SDL's paths are UTF-8, as are a program's narrow strings on every platform
  // Game Bits supports (see README.md).
  const std::string program_folder = base_path;
  const std::filesystem::path assets =
      FindFolderAbove(program_folder, "assets");
  if (assets.empty()) {
    LOG(ERROR) << "No assets folder in or above " << program_folder;
    return false;
  }
  file_system_ = std::make_unique<gb::FileSystem>();
  if (!file_system_->Register(gb::LocalFileProtocol::Create(assets), "asset")) {
    LOG(ERROR) << "Could not open the assets folder in or above "
               << program_folder;
    return false;
  }
  std::string welcome;
  if (!file_system_->ReadFile("asset:/welcome.txt", &welcome)) {
    LOG(ERROR) << "Could not read asset:/welcome.txt from the assets folder "
               << "in or above " << program_folder;
    return false;
  }
  LOG(INFO) << absl::StripTrailingAsciiWhitespace(welcome);
  return true;
}

float SdlTemplate::GetContentScale() {
  if (Context().GetPtr<gb::Pilot>() != nullptr) {
    return 1.0f;
  }
  return gb::GetWindowContentScale(window_);
}

void SdlTemplate::CleanUp() {
  pilot_sdl_.reset();
  if (window_ != nullptr) {
    SDL_DestroyWindow(window_);
  }
  SDL_Quit();
}

bool SdlTemplate::Update(absl::Duration delta_time) {
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (!HandleEvent(event)) {
      return false;
    }
  }

  // TODO: Update and draw the game.
  return true;
}

bool SdlTemplate::HandleEvent(const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_QUIT:
      return false;
    case SDL_EVENT_KEY_DOWN:
      // A held key repeats, which this skips, so each key down is one press.
      if (event.key.repeat) {
        break;
      }
      LOG(INFO) << "Key down: " << SDL_GetKeyName(event.key.key);
      if (event.key.key == SDLK_ESCAPE) {
        return false;
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      LOG(INFO) << "Mouse button " << static_cast<int>(event.button.button)
                << " down at " << event.button.x << "," << event.button.y;
      break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
      // The window moved to a display at another scale, or the display's
      // scale changed. The window keeps its size, which the user may have
      // chosen, and what the game draws follows the new scale.
      LOG(INFO) << "Content scale: " << GetContentScale();
      break;
    case SDL_EVENT_WINDOW_RESIZED:
      LOG(INFO) << "Window size: " << event.window.data1 << "x"
                << event.window.data2;
      break;
  }
  return true;
}

bool Run(gb::ValidatedContext& context,
         const gb::CliCommandLine& command_line) {
  absl::StatusOr<std::unique_ptr<gb::Pilot>> pilot =
      gb::CreateCliPilot(context, command_line);
  if (!pilot.ok()) {
    return false;
  }

  SdlTemplate game;
  return game.Run(gb::ContextBuilder()
                      .SetParent(context)
                      .SetOwned(*std::move(pilot))
                      .Build(),
                  {});
}

const gb::CliCommand kProgram = {
    .name = "sdl_template",
    .help = "A bare bones game with an SDL window. Escape quits it.",
    .flags = {&gb::kCliPilotScript, &gb::kCliPilotOutput},
    .run = Run,
};

}  // namespace

int main(int argc, char* argv[]) {
  gb::InitLogging();
  absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfo);

  return gb::RunCommandLine(
      gb::ContextBuilder().SetOwned(gb::CreateCliFileSystem()).Build(),
      &kProgram, gb::GetMainArgs(argc, argv));
}
