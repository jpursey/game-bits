// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/pilot/sdl/pilot_sdl.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "gb/pilot/fake_pilot.h"
#include "gb/pilot/pilot.h"
#include "gb/test/log_error_guard.h"
#include "gb/test/log_recorder.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace gb {
namespace {

using ::testing::ElementsAre;
using ::testing::Field;
using ::testing::HasSubstr;
using ::testing::IsEmpty;

auto LogTextHas(std::string_view text) {
  return Field(&LogRecorder::Message::text, HasSubstr(std::string(text)));
}

// Counts the events it sees, and keeps those `keep` says to.
struct CountingFilter {
  static bool SDLCALL Filter(void* userdata, SDL_Event* event) {
    auto* self = static_cast<CountingFilter*>(userdata);
    ++self->count;
    return self->keep;
  }

  int count = 0;
  bool keep = true;
};

SDL_Event MakeEvent(Uint32 type) {
  SDL_Event event = {};
  event.type = type;
  return event;
}

class PilotSdlTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_EVENTS)) << SDL_GetError();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
  }

  void TearDown() override {
    if (window_ != nullptr) {
      SDL_DestroyWindow(window_);
    }
    if (video_initialized_) {
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    SDL_SetEventFilter(nullptr, nullptr);
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
  }

  // Initializes SDL's video and creates a hidden window, which are both ended
  // with the test. Returns false if there is no video.
  bool CreateWindow() {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
      return false;
    }
    video_initialized_ = true;
    window_ = SDL_CreateWindow("PilotSdlTest", 320, 200, SDL_WINDOW_HIDDEN);
    if (window_ == nullptr) {
      return false;
    }
    SDL_PumpEvents();
    TakeEvents();
    return true;
  }

  // Runs a frame with the input, pumping SDL's events as a program's loop
  // does, and returns the events queued during it.
  std::vector<SDL_Event> RunFrame(std::vector<PilotInput> input) {
    pilot_.SetNextFrameInput(std::move(input));
    pilot_.BeginFrame();
    SDL_PumpEvents();
    std::vector<SDL_Event> events = TakeEvents();
    pilot_.EndFrame();
    return events;
  }

  // Returns the queued events, removing them.
  static std::vector<SDL_Event> TakeEvents() {
    std::vector<SDL_Event> events;
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST,
                          SDL_EVENT_LAST) == 1) {
      events.push_back(event);
    }
    return events;
  }

  // Sets SDL's state for a key, as SDL does before filtering a real key event.
  static void SetSdlKey(SDL_Scancode scancode, bool down) {
    const_cast<bool*>(SDL_GetKeyboardState(nullptr))[scancode] = down;
  }

  static bool IsSdlKeyDown(SDL_Scancode scancode) {
    return SDL_GetKeyboardState(nullptr)[scancode];
  }

  LogErrorGuard log_error_guard_;
  FakePilot pilot_;
  bool video_initialized_ = false;
  SDL_Window* window_ = nullptr;
};

//------------------------------------------------------------------------------
// Create
//------------------------------------------------------------------------------

TEST_F(PilotSdlTest, CreatesWithKnownKeyNames) {
  pilot_.SetKeyNames({"A", "Left Shift", "return", "F12"});
  EXPECT_NE(PilotSdl::Create(&pilot_, nullptr), nullptr);
}

TEST_F(PilotSdlTest, UnknownKeyNameFailsCreate) {
  pilot_.SetKeyNames({"A", "Nope", "", "Return"});
  EXPECT_EQ(PilotSdl::Create(&pilot_, nullptr), nullptr);
  EXPECT_THAT(log_error_guard_.TakeMessages(),
              ElementsAre(LogTextHas("\"Nope\""), LogTextHas("\"\"")));

  // Nothing is filtered.
  SDL_Event event = MakeEvent(SDL_EVENT_KEY_DOWN);
  EXPECT_TRUE(SDL_PushEvent(&event));
}

TEST_F(PilotSdlTest, NoInputIsAddedOnceDestroyed) {
  PilotSdl::Create(&pilot_, nullptr).reset();
  EXPECT_THAT(RunFrame({PilotTextEvent{.text = "a"}}), IsEmpty());
}

//------------------------------------------------------------------------------
// Keys
//------------------------------------------------------------------------------

TEST_F(PilotSdlTest, KeyEventsArriveInTheirFrame) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events =
      RunFrame({PilotKeyEvent{.key = "A", .down = true}});
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events[0].type, SDL_EVENT_KEY_DOWN);
  EXPECT_EQ(events[0].key.windowID, 0);
  EXPECT_TRUE(events[0].key.down);
  EXPECT_FALSE(events[0].key.repeat);
  EXPECT_EQ(events[0].key.scancode, SDL_SCANCODE_A);
  EXPECT_EQ(events[0].key.key, SDLK_A);
  EXPECT_EQ(events[0].key.mod, SDL_KMOD_NONE);
  EXPECT_TRUE(IsSdlKeyDown(SDL_SCANCODE_A));

  EXPECT_THAT(RunFrame({}), IsEmpty());
  EXPECT_TRUE(IsSdlKeyDown(SDL_SCANCODE_A));

  events = RunFrame({PilotKeyEvent{.key = "a", .down = true},
                     PilotKeyEvent{.key = "A", .down = false}});
  ASSERT_EQ(events.size(), 2);
  EXPECT_EQ(events[0].type, SDL_EVENT_KEY_DOWN);
  EXPECT_TRUE(events[0].key.repeat);
  EXPECT_EQ(events[1].type, SDL_EVENT_KEY_UP);
  EXPECT_FALSE(events[1].key.down);
  EXPECT_FALSE(events[1].key.repeat);
  EXPECT_EQ(events[1].key.scancode, SDL_SCANCODE_A);
  EXPECT_FALSE(IsSdlKeyDown(SDL_SCANCODE_A));
}

TEST_F(PilotSdlTest, ModifierKeysSetModState) {
  SDL_SetModState(SDL_KMOD_CAPS | SDL_KMOD_NUM | SDL_KMOD_RALT);
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events =
      RunFrame({PilotKeyEvent{.key = "Left Shift", .down = true},
                PilotKeyEvent{.key = "Right Ctrl", .down = true},
                PilotKeyEvent{.key = "B", .down = true}});
  ASSERT_EQ(events.size(), 3);
  EXPECT_EQ(events[0].key.mod, SDL_KMOD_LSHIFT);
  EXPECT_EQ(events[1].key.mod, SDL_KMOD_LSHIFT | SDL_KMOD_RCTRL);
  EXPECT_EQ(events[2].key.mod, SDL_KMOD_LSHIFT | SDL_KMOD_RCTRL);
  EXPECT_EQ(SDL_GetModState(), SDL_KMOD_LSHIFT | SDL_KMOD_RCTRL);
  EXPECT_TRUE(IsSdlKeyDown(SDL_SCANCODE_LSHIFT));
  EXPECT_TRUE(IsSdlKeyDown(SDL_SCANCODE_RCTRL));
  EXPECT_TRUE(IsSdlKeyDown(SDL_SCANCODE_B));

  events = RunFrame({PilotKeyEvent{.key = "Left Shift", .down = false}});
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events[0].key.mod, SDL_KMOD_RCTRL);
  EXPECT_EQ(SDL_GetModState(), SDL_KMOD_RCTRL);
  EXPECT_FALSE(IsSdlKeyDown(SDL_SCANCODE_LSHIFT));
}

TEST_F(PilotSdlTest, KeyStateIsThePilotsFromTheFirstFrame) {
  SetSdlKey(SDL_SCANCODE_Z, true);
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  RunFrame({});
  EXPECT_FALSE(IsSdlKeyDown(SDL_SCANCODE_Z));
}

TEST_F(PilotSdlTest, HeldKeysAreReleasedWhenDestroyed) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  RunFrame({PilotKeyEvent{.key = "Left Shift", .down = true},
            PilotKeyEvent{.key = "D", .down = true}});
  pilot_sdl.reset();
  EXPECT_FALSE(IsSdlKeyDown(SDL_SCANCODE_LSHIFT));
  EXPECT_FALSE(IsSdlKeyDown(SDL_SCANCODE_D));
  EXPECT_EQ(SDL_GetModState(), SDL_KMOD_NONE);
}

TEST_F(PilotSdlTest, UnknownKeyLogsErrorAndIsSkipped) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events =
      RunFrame({PilotKeyEvent{.key = "Nope", .down = true},
                PilotKeyEvent{.key = "C", .down = true}});
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events[0].key.scancode, SDL_SCANCODE_C);
  EXPECT_THAT(log_error_guard_.TakeMessages(),
              ElementsAre(LogTextHas("\"Nope\"")));
}

//------------------------------------------------------------------------------
// Text
//------------------------------------------------------------------------------

TEST_F(PilotSdlTest, TextEventsArriveInTheirFrame) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events = RunFrame(
      {PilotTextEvent{.text = "hello"}, PilotTextEvent{.text = "world"}});
  ASSERT_EQ(events.size(), 2);
  EXPECT_EQ(events[0].type, SDL_EVENT_TEXT_INPUT);
  EXPECT_STREQ(events[0].text.text, "hello");
  EXPECT_STREQ(events[1].text.text, "world");
  EXPECT_THAT(RunFrame({}), IsEmpty());
}

TEST_F(PilotSdlTest, LongTextIsOneEvent) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  const std::string text = std::string(100, 'a') + "\xC3\xA9";
  std::vector<SDL_Event> events = RunFrame({PilotTextEvent{.text = text}});
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(std::string(events[0].text.text), text);
}

TEST_F(PilotSdlTest, EmptyTextAddsNoEvent) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  EXPECT_THAT(RunFrame({PilotTextEvent{.text = ""}}), IsEmpty());
}

TEST_F(PilotSdlTest, TextOutlivesItsFrame) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  pilot_.SetNextFrameInput({PilotTextEvent{.text = "first"}});
  pilot_.BeginFrame();
  pilot_.EndFrame();
  std::vector<SDL_Event> events = RunFrame({PilotTextEvent{.text = "second"}});
  ASSERT_EQ(events.size(), 2);
  EXPECT_STREQ(events[0].text.text, "first");
  EXPECT_STREQ(events[1].text.text, "second");
}

TEST_F(PilotSdlTest, DestroyingDropsItsQueuedTextEvents) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  pilot_.SetNextFrameInput({PilotTextEvent{.text = "a"},
                            PilotKeyEvent{.key = "A", .down = true},
                            PilotTextEvent{.text = "b"}});
  pilot_.BeginFrame();
  pilot_.EndFrame();
  SDL_Event user = MakeEvent(SDL_EVENT_USER);
  ASSERT_TRUE(SDL_PushEvent(&user));

  pilot_sdl.reset();
  EXPECT_THAT(TakeEvents(),
              ElementsAre(Field(&SDL_Event::type, Uint32{SDL_EVENT_KEY_DOWN}),
                          Field(&SDL_Event::type, Uint32{SDL_EVENT_USER})));
}

//------------------------------------------------------------------------------
// Mouse
//------------------------------------------------------------------------------

TEST_F(PilotSdlTest, MouseEventsArriveInTheirFrame) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events =
      RunFrame({PilotMouseMoveEvent{.position = {10, 20}},
                PilotMouseButtonEvent{.button = PilotMouseButton::kLeft,
                                      .down = true,
                                      .position = {10, 20}},
                PilotMouseMoveEvent{.position = {15, 18}}});
  ASSERT_EQ(events.size(), 3);
  EXPECT_EQ(events[0].type, SDL_EVENT_MOUSE_MOTION);
  EXPECT_EQ(events[0].motion.state, 0);
  EXPECT_EQ(events[0].motion.x, 10);
  EXPECT_EQ(events[0].motion.y, 20);
  EXPECT_EQ(events[0].motion.xrel, 10);
  EXPECT_EQ(events[0].motion.yrel, 20);
  EXPECT_EQ(events[1].type, SDL_EVENT_MOUSE_BUTTON_DOWN);
  EXPECT_EQ(events[1].button.button, SDL_BUTTON_LEFT);
  EXPECT_TRUE(events[1].button.down);
  EXPECT_EQ(events[1].button.clicks, 1);
  EXPECT_EQ(events[1].button.x, 10);
  EXPECT_EQ(events[1].button.y, 20);
  EXPECT_EQ(events[2].type, SDL_EVENT_MOUSE_MOTION);
  EXPECT_EQ(events[2].motion.state, SDL_BUTTON_LMASK);
  EXPECT_EQ(events[2].motion.xrel, 5);
  EXPECT_EQ(events[2].motion.yrel, -2);

  events = RunFrame({PilotMouseButtonEvent{.button = PilotMouseButton::kLeft,
                                           .down = false,
                                           .position = {15, 18}},
                     PilotMouseMoveEvent{.position = {16, 18}}});
  ASSERT_EQ(events.size(), 2);
  EXPECT_EQ(events[0].type, SDL_EVENT_MOUSE_BUTTON_UP);
  EXPECT_FALSE(events[0].button.down);
  EXPECT_EQ(events[0].button.x, 15);
  EXPECT_EQ(events[0].button.y, 18);
  EXPECT_EQ(events[1].motion.state, 0);
  EXPECT_EQ(events[1].motion.xrel, 1);
}

TEST_F(PilotSdlTest, MouseButtonsAreSdlButtons) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events = RunFrame(
      {PilotMouseButtonEvent{.button = PilotMouseButton::kMiddle, .down = true},
       PilotMouseButtonEvent{.button = PilotMouseButton::kRight, .down = true},
       PilotMouseMoveEvent{.position = {1, 1}}});
  ASSERT_EQ(events.size(), 3);
  EXPECT_EQ(events[0].button.button, SDL_BUTTON_MIDDLE);
  EXPECT_EQ(events[1].button.button, SDL_BUTTON_RIGHT);
  EXPECT_EQ(events[2].motion.state, SDL_BUTTON_MMASK | SDL_BUTTON_RMASK);
}

TEST_F(PilotSdlTest, MouseWheelEventsArriveInTheirFrame) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events = RunFrame(
      {PilotMouseWheelEvent{.amount = 2}, PilotMouseWheelEvent{.amount = -1}});
  ASSERT_EQ(events.size(), 2);
  EXPECT_EQ(events[0].type, SDL_EVENT_MOUSE_WHEEL);
  EXPECT_EQ(events[0].wheel.y, 2);
  EXPECT_EQ(events[0].wheel.integer_y, 2);
  EXPECT_EQ(events[0].wheel.direction, SDL_MOUSEWHEEL_NORMAL);
  EXPECT_EQ(events[1].wheel.y, -1);
  EXPECT_EQ(events[1].wheel.integer_y, -1);
}

TEST_F(PilotSdlTest, InputArrivesInOrder) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events =
      RunFrame({PilotMouseWheelEvent{.amount = 1}, PilotTextEvent{.text = "a"},
                PilotKeyEvent{.key = "A", .down = true},
                PilotMouseMoveEvent{.position = {1, 2}}});
  ASSERT_EQ(events.size(), 4);
  EXPECT_EQ(events[0].type, SDL_EVENT_MOUSE_WHEEL);
  EXPECT_EQ(events[1].type, SDL_EVENT_TEXT_INPUT);
  EXPECT_EQ(events[2].type, SDL_EVENT_KEY_DOWN);
  EXPECT_EQ(events[3].type, SDL_EVENT_MOUSE_MOTION);
}

//------------------------------------------------------------------------------
// Resizing
//------------------------------------------------------------------------------

TEST_F(PilotSdlTest, ResizesTheWindowAmongOtherInput) {
  if (!CreateWindow()) {
    GTEST_SKIP() << "No window: " << SDL_GetError();
  }
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, window_);
  std::vector<SDL_Event> events = RunFrame(
      {PilotTextEvent{.text = "a"}, PilotResizeEvent{.size = {400, 300}},
       PilotTextEvent{.text = "b"}});

  int width = 0;
  int height = 0;
  SDL_GetWindowSize(window_, &width, &height);
  EXPECT_EQ(width, 400);
  EXPECT_EQ(height, 300);

  // SDL sends the window's own events for the resize, between the text.
  ASSERT_GE(events.size(), 3);
  EXPECT_EQ(events.front().type, SDL_EVENT_TEXT_INPUT);
  EXPECT_STREQ(events.front().text.text, "a");
  EXPECT_EQ(events.back().type, SDL_EVENT_TEXT_INPUT);
  EXPECT_STREQ(events.back().text.text, "b");
  const auto size_changed = std::find_if(
      events.begin() + 1, events.end() - 1,
      [](const SDL_Event& e) { return e.type == SDL_EVENT_WINDOW_RESIZED; });
  ASSERT_NE(size_changed, events.end() - 1);
  EXPECT_EQ(size_changed->window.data1, 400);
  EXPECT_EQ(size_changed->window.data2, 300);
}

TEST_F(PilotSdlTest, ResizeToASizeTheWindowCantTakeLogsError) {
  if (!CreateWindow()) {
    GTEST_SKIP() << "No window: " << SDL_GetError();
  }
  SDL_SetWindowMinimumSize(window_, 300, 250);
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, window_);
  RunFrame({PilotResizeEvent{.size = {200, 100}}});
  EXPECT_THAT(log_error_guard_.TakeMessages(),
              ElementsAre(LogTextHas("to 200x100, but it is 300x250")));
}

TEST_F(PilotSdlTest, ResizeWithNoWindowLogsError) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  std::vector<SDL_Event> events = RunFrame(
      {PilotResizeEvent{.size = {400, 300}}, PilotTextEvent{.text = "a"}});
  ASSERT_EQ(events.size(), 1);
  EXPECT_EQ(events[0].type, SDL_EVENT_TEXT_INPUT);
  EXPECT_THAT(log_error_guard_.TakeMessages(),
              ElementsAre(LogTextHas("no window to resize")));
}

//------------------------------------------------------------------------------
// Event filter
//------------------------------------------------------------------------------

TEST_F(PilotSdlTest, RealInputIsDropped) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  const Uint32 kTypes[] = {
      SDL_EVENT_KEY_DOWN,
      SDL_EVENT_KEY_UP,
      SDL_EVENT_TEXT_EDITING,
      SDL_EVENT_TEXT_EDITING_CANDIDATES,
      SDL_EVENT_TEXT_INPUT,
      SDL_EVENT_MOUSE_MOTION,
      SDL_EVENT_MOUSE_BUTTON_DOWN,
      SDL_EVENT_MOUSE_BUTTON_UP,
      SDL_EVENT_MOUSE_WHEEL,
      SDL_EVENT_FINGER_DOWN,
      SDL_EVENT_FINGER_UP,
      SDL_EVENT_FINGER_MOTION,
      SDL_EVENT_FINGER_CANCELED,
      SDL_EVENT_PINCH_BEGIN,
      SDL_EVENT_PINCH_UPDATE,
      SDL_EVENT_PINCH_END,
      SDL_EVENT_PEN_PROXIMITY_IN,
      SDL_EVENT_PEN_PROXIMITY_OUT,
      SDL_EVENT_PEN_DOWN,
      SDL_EVENT_PEN_UP,
      SDL_EVENT_PEN_BUTTON_DOWN,
      SDL_EVENT_PEN_BUTTON_UP,
      SDL_EVENT_PEN_MOTION,
      SDL_EVENT_PEN_AXIS,
      SDL_EVENT_WINDOW_MOUSE_ENTER,
      SDL_EVENT_WINDOW_MOUSE_LEAVE,
      SDL_EVENT_WINDOW_FOCUS_GAINED,
      SDL_EVENT_WINDOW_FOCUS_LOST,
  };
  for (Uint32 type : kTypes) {
    SDL_Event event = MakeEvent(type);
    EXPECT_FALSE(SDL_PushEvent(&event)) << "Type " << type;
  }
  EXPECT_THAT(TakeEvents(), IsEmpty());
}

TEST_F(PilotSdlTest, QuitAndOtherEventsPass) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  SDL_Event quit = MakeEvent(SDL_EVENT_QUIT);
  EXPECT_TRUE(SDL_PushEvent(&quit));
  SDL_Event close = MakeEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
  EXPECT_TRUE(SDL_PushEvent(&close));
  SDL_Event resized = MakeEvent(SDL_EVENT_WINDOW_RESIZED);
  EXPECT_TRUE(SDL_PushEvent(&resized));
  SDL_Event user = MakeEvent(SDL_EVENT_USER);
  EXPECT_TRUE(SDL_PushEvent(&user));

  std::vector<SDL_Event> events = TakeEvents();
  ASSERT_EQ(events.size(), 4);
  EXPECT_EQ(events[0].type, SDL_EVENT_QUIT);
  EXPECT_EQ(events[1].type, SDL_EVENT_WINDOW_CLOSE_REQUESTED);
  EXPECT_EQ(events[2].type, SDL_EVENT_WINDOW_RESIZED);
  EXPECT_EQ(events[3].type, SDL_EVENT_USER);
}

TEST_F(PilotSdlTest, RealKeyDoesNotChangeKeyState) {
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  RunFrame({PilotKeyEvent{.key = "Left Shift", .down = true}});

  // SDL sets its state for a real key before it filters the key's event.
  SetSdlKey(SDL_SCANCODE_LSHIFT, false);
  SetSdlKey(SDL_SCANCODE_X, true);
  SDL_SetModState(SDL_KMOD_LALT);
  SDL_Event event = MakeEvent(SDL_EVENT_KEY_DOWN);
  event.key.scancode = SDL_SCANCODE_X;
  EXPECT_FALSE(SDL_PushEvent(&event));

  EXPECT_TRUE(IsSdlKeyDown(SDL_SCANCODE_LSHIFT));
  EXPECT_FALSE(IsSdlKeyDown(SDL_SCANCODE_X));
  EXPECT_EQ(SDL_GetModState(), SDL_KMOD_LSHIFT);
}

TEST_F(PilotSdlTest, PreviousFilterSeesEventsThatPassAndIsSetAgain) {
  CountingFilter previous;
  SDL_SetEventFilter(&CountingFilter::Filter, &previous);
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);

  SDL_Event key = MakeEvent(SDL_EVENT_KEY_DOWN);
  EXPECT_FALSE(SDL_PushEvent(&key));
  EXPECT_EQ(previous.count, 0);
  SDL_Event user = MakeEvent(SDL_EVENT_USER);
  EXPECT_TRUE(SDL_PushEvent(&user));
  EXPECT_EQ(previous.count, 1);
  previous.keep = false;
  EXPECT_FALSE(SDL_PushEvent(&user));
  EXPECT_EQ(previous.count, 2);
  EXPECT_THAT(TakeEvents(),
              ElementsAre(Field(&SDL_Event::type, Uint32{SDL_EVENT_USER})));

  pilot_sdl.reset();
  SDL_EventFilter filter = nullptr;
  void* userdata = nullptr;
  ASSERT_TRUE(SDL_GetEventFilter(&filter, &userdata));
  EXPECT_EQ(filter, &CountingFilter::Filter);
  EXPECT_EQ(userdata, &previous);
}

TEST_F(PilotSdlTest, NoFilterIsSetAgainWhenThereWasNone) {
  PilotSdl::Create(&pilot_, nullptr).reset();
  EXPECT_FALSE(SDL_GetEventFilter(nullptr, nullptr));
  SDL_Event key = MakeEvent(SDL_EVENT_KEY_DOWN);
  EXPECT_TRUE(SDL_PushEvent(&key));
}

TEST_F(PilotSdlTest, QueuedEventsAreKeptWhenCreatedAndDestroyed) {
  SDL_Event before = MakeEvent(SDL_EVENT_USER);
  ASSERT_TRUE(SDL_PushEvent(&before));
  SDL_Event key = MakeEvent(SDL_EVENT_KEY_DOWN);
  ASSERT_TRUE(SDL_PushEvent(&key));
  SDL_Event focus = MakeEvent(SDL_EVENT_WINDOW_FOCUS_LOST);
  ASSERT_TRUE(SDL_PushEvent(&focus));

  // The user's input already queued is dropped.
  std::unique_ptr<PilotSdl> pilot_sdl = PilotSdl::Create(&pilot_, nullptr);
  EXPECT_THAT(TakeEvents(),
              ElementsAre(Field(&SDL_Event::type, Uint32{SDL_EVENT_USER})));

  SDL_Event during = MakeEvent(SDL_EVENT_USER + 1);
  ASSERT_TRUE(SDL_PushEvent(&during));
  pilot_sdl.reset();
  EXPECT_THAT(TakeEvents(),
              ElementsAre(Field(&SDL_Event::type, Uint32{SDL_EVENT_USER + 1})));
}

}  // namespace
}  // namespace gb
