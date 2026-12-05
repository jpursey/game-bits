// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/pilot/sdl/pilot_sdl.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <variant>

#include "absl/algorithm/container.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/memory/memory.h"

namespace gb {

namespace {

// The modifier each modifier key sets while held.
struct ModKey {
  SDL_Scancode scancode;
  SDL_Keymod mod;
};
constexpr ModKey kModKeys[] = {
    {SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT},
    {SDL_SCANCODE_RSHIFT, SDL_KMOD_RSHIFT},
    {SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL},
    {SDL_SCANCODE_RCTRL, SDL_KMOD_RCTRL},
    {SDL_SCANCODE_LALT, SDL_KMOD_LALT},
    {SDL_SCANCODE_RALT, SDL_KMOD_RALT},
    {SDL_SCANCODE_LGUI, SDL_KMOD_LGUI},
    {SDL_SCANCODE_RGUI, SDL_KMOD_RGUI},
    {SDL_SCANCODE_MODE, SDL_KMOD_MODE},
};

// Returns the key's scancode, or logs an error and returns SDL_SCANCODE_UNKNOWN
// if SDL doesn't know it.
SDL_Scancode FindScancode(std::string_view key) {
  const SDL_Scancode scancode =
      SDL_GetScancodeFromName(std::string(key).c_str());
  if (scancode == SDL_SCANCODE_UNKNOWN) {
    LOG(ERROR) << "Pilot key \"" << key << "\" is not a key that SDL knows.";
  }
  return scancode;
}

Uint8 ToSdlButton(PilotMouseButton button) {
  switch (button) {
    case PilotMouseButton::kLeft:
      return SDL_BUTTON_LEFT;
    case PilotMouseButton::kMiddle:
      return SDL_BUTTON_MIDDLE;
    case PilotMouseButton::kRight:
      return SDL_BUTTON_RIGHT;
  }
  return SDL_BUTTON_LEFT;
}

// Returns whether the event is the user's keyboard, mouse, touch, pen, or text
// input, or a change of the window's keyboard or mouse focus.
bool IsUserInput(const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_EDITING:
    case SDL_EVENT_TEXT_EDITING_CANDIDATES:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
    case SDL_EVENT_PINCH_BEGIN:
    case SDL_EVENT_PINCH_UPDATE:
    case SDL_EVENT_PINCH_END:
    case SDL_EVENT_PEN_PROXIMITY_IN:
    case SDL_EVENT_PEN_PROXIMITY_OUT:
    case SDL_EVENT_PEN_DOWN:
    case SDL_EVENT_PEN_UP:
    case SDL_EVENT_PEN_BUTTON_DOWN:
    case SDL_EVENT_PEN_BUTTON_UP:
    case SDL_EVENT_PEN_MOTION:
    case SDL_EVENT_PEN_AXIS:
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      return true;
    default:
      return false;
  }
}

}  // namespace

std::unique_ptr<PilotSdl> PilotSdl::Create(Pilot* pilot, SDL_Window* window) {
  bool keys_known = true;
  for (const std::string& key : pilot->GetKeyNames()) {
    if (FindScancode(key) == SDL_SCANCODE_UNKNOWN) {
      keys_known = false;
    }
  }
  if (!keys_known) {
    return nullptr;
  }

  if (window != nullptr && pilot->IsWindowHidden()) {
    SDL_HideWindow(window);
  }
  return absl::WrapUnique(new PilotSdl(pilot, window));
}

PilotSdl::PilotSdl(Pilot* pilot, SDL_Window* window)
    : pilot_(pilot),
      window_(window),
      window_id_(window != nullptr ? SDL_GetWindowID(window) : 0) {
  SDL_GetEventFilter(&previous_filter_, &previous_userdata_);
  SetEventFilterKeepingEvents(&FilterEvent, this, Drop::kUserInput);
  frame_listener_ = pilot_->AddFrameListener([this] { AddInput(); });
}

PilotSdl::~PilotSdl() {
  SDL_EventFilter filter = nullptr;
  void* userdata = nullptr;
  SDL_GetEventFilter(&filter, &userdata);
  DCHECK(filter == &FilterEvent && userdata == this)
      << "SDL's event filter was changed while a PilotSdl exists.";
  SetEventFilterKeepingEvents(previous_filter_, previous_userdata_,
                              Drop::kOwnText);

  // Keys the pilot still holds are released, so they don't stay held.
  keys_.fill(false);
  RestoreKeys();
}

void PilotSdl::SetEventFilterKeepingEvents(SDL_EventFilter filter,
                                           void* userdata, Drop drop) {
  // The events are taken out and put back, as SDL runs a new filter on the
  // events already queued, and they have been filtered already. Events put
  // back skip the filter.
  std::vector<SDL_Event> events;
  SDL_Event event;
  while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST,
                        SDL_EVENT_LAST) == 1) {
    const bool dropped =
        drop == Drop::kUserInput ? IsUserInput(event) : IsOwnTextEvent(event);
    if (!dropped) {
      events.push_back(event);
    }
  }
  SDL_SetEventFilter(filter, userdata);
  if (!events.empty()) {
    SDL_PeepEvents(events.data(), static_cast<int>(events.size()), SDL_ADDEVENT,
                   SDL_EVENT_FIRST, SDL_EVENT_LAST);
  }
}

bool SDLCALL PilotSdl::FilterEvent(void* userdata, SDL_Event* event) {
  return static_cast<PilotSdl*>(userdata)->KeepEvent(event);
}

bool PilotSdl::KeepEvent(SDL_Event* event) {
  if (IsUserInput(*event)) {
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
      // SDL changes its keyboard state before it filters the event.
      RestoreKeys();
    }
    return false;
  }
  return previous_filter_ == nullptr ||
         previous_filter_(previous_userdata_, event);
}

void PilotSdl::AddInput() {
  std::vector<SDL_Event> events;
  for (const PilotInput& input : pilot_->GetInput()) {
    std::visit(
        [this, &events](const auto& alternative) {
          ApplyInput(alternative, &events);
        },
        input);
  }
  RestoreKeys();
  AddEvents(&events);
}

void PilotSdl::AddEvents(std::vector<SDL_Event>* events) {
  if (events->empty()) {
    return;
  }

  const Uint64 timestamp = SDL_GetTicksNS();
  for (SDL_Event& event : *events) {
    event.common.timestamp = timestamp;
  }

  // Added events skip the event filter.
  const int count = static_cast<int>(events->size());
  const int added = SDL_PeepEvents(events->data(), count, SDL_ADDEVENT,
                                   SDL_EVENT_FIRST, SDL_EVENT_LAST);
  if (added != count) {
    LOG(ERROR) << "SDL's event queue took " << std::max(added, 0) << " of "
               << count << " pilot input events: " << SDL_GetError();
  }
  events->clear();
}

void PilotSdl::ApplyInput(const PilotKeyEvent& input,
                          std::vector<SDL_Event>* events) {
  const SDL_Scancode scancode = FindScancode(input.key);
  if (scancode == SDL_SCANCODE_UNKNOWN) {
    return;
  }
  const bool repeat = input.down && keys_[scancode];
  keys_[scancode] = input.down;

  SDL_Event& event = events->emplace_back();
  event.type = input.down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  event.key.windowID = window_id_;
  event.key.scancode = scancode;
  event.key.mod = GetModState();
  event.key.key =
      SDL_GetKeyFromScancode(scancode, event.key.mod, /*key_event=*/true);
  event.key.down = input.down;
  event.key.repeat = repeat;
}

void PilotSdl::ApplyInput(const PilotTextEvent& input,
                          std::vector<SDL_Event>* events) {
  if (input.text.empty()) {
    return;
  }
  const std::string& text = texts_.emplace_back(input.text);
  SDL_Event& event = events->emplace_back();
  event.type = SDL_EVENT_TEXT_INPUT;
  event.text.windowID = window_id_;
  event.text.text = text.c_str();
}

void PilotSdl::ApplyInput(const PilotMouseMoveEvent& input,
                          std::vector<SDL_Event>* events) {
  SDL_Event& event = events->emplace_back();
  event.type = SDL_EVENT_MOUSE_MOTION;
  event.motion.windowID = window_id_;
  event.motion.state = mouse_buttons_;
  event.motion.x = static_cast<float>(input.position.x);
  event.motion.y = static_cast<float>(input.position.y);
  event.motion.xrel = static_cast<float>(input.position.x - mouse_position_.x);
  event.motion.yrel = static_cast<float>(input.position.y - mouse_position_.y);
  mouse_position_ = input.position;
}

void PilotSdl::ApplyInput(const PilotMouseButtonEvent& input,
                          std::vector<SDL_Event>* events) {
  const Uint8 button = ToSdlButton(input.button);
  if (input.down) {
    mouse_buttons_ |= SDL_BUTTON_MASK(button);
  } else {
    mouse_buttons_ &= ~SDL_BUTTON_MASK(button);
  }
  mouse_position_ = input.position;

  SDL_Event& event = events->emplace_back();
  event.type =
      input.down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
  event.button.windowID = window_id_;
  event.button.button = button;
  event.button.down = input.down;
  event.button.clicks = 1;
  event.button.x = static_cast<float>(input.position.x);
  event.button.y = static_cast<float>(input.position.y);
}

void PilotSdl::ApplyInput(const PilotMouseWheelEvent& input,
                          std::vector<SDL_Event>* events) {
  SDL_Event& event = events->emplace_back();
  event.type = SDL_EVENT_MOUSE_WHEEL;
  event.wheel.windowID = window_id_;
  event.wheel.y = static_cast<float>(input.amount);
  event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
  event.wheel.mouse_x = static_cast<float>(mouse_position_.x);
  event.wheel.mouse_y = static_cast<float>(mouse_position_.y);
  event.wheel.integer_y = input.amount;
}

void PilotSdl::ApplyInput(const PilotResizeEvent& input,
                          std::vector<SDL_Event>* events) {
  if (window_ == nullptr) {
    LOG(ERROR) << "The pilot has no window to resize.";
    return;
  }
  AddEvents(events);

  // Some systems resize the window asynchronously, so this waits for it. SDL
  // leaves a fullscreen window's size alone, and keeps a window within its
  // minimum and maximum sizes, which the check below reports.
  SDL_SetWindowSize(window_, input.size.width, input.size.height);
  const bool synced = SDL_SyncWindow(window_);
  PilotSize size;
  SDL_GetWindowSize(window_, &size.width, &size.height);
  if (size != input.size) {
    LOG(ERROR) << "The pilot resized the window to " << input.size.width << "x"
               << input.size.height << ", but it is " << size.width << "x"
               << size.height
               << (synced ? "." : ", as it didn't settle in time.");
  }
}

SDL_Keymod PilotSdl::GetModState() const {
  SDL_Keymod mod = SDL_KMOD_NONE;
  for (const ModKey& mod_key : kModKeys) {
    if (keys_[mod_key.scancode]) {
      mod |= mod_key.mod;
    }
  }
  return mod;
}

bool PilotSdl::IsOwnTextEvent(const SDL_Event& event) const {
  if (event.type != SDL_EVENT_TEXT_INPUT) {
    return false;
  }
  return absl::c_any_of(texts_, [&event](const std::string& text) {
    return text.c_str() == event.text.text;
  });
}

void PilotSdl::RestoreKeys() {
  // SDL only reads the array it returns, which is in writable memory.
  bool* state = const_cast<bool*>(SDL_GetKeyboardState(nullptr));
  std::copy(keys_.begin(), keys_.end(), state);
  SDL_SetModState(GetModState());
}

}  // namespace gb
