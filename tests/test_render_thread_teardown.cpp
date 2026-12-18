// Failure-path teardown for the render thread.
//
// With the private fake-platform seam, RenderThread::Start fails before a GPU
// device exists. The tests check that the native window is closed exactly once,
// on the render thread, before Start() returns, and that the failure is
// reported through the event channel. They also cover the destructor of a
// render thread that never started.
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "embedder/platform_window_test_seam.h"

import std;
import lume;

namespace {

struct FakeWindowState {
  bool create_result = false;
  int create_count = 0;
  int close_count = 0;
  std::thread::id close_thread;
  int width = 0;
  int height = 0;
};

FakeWindowState* g_fake_state = nullptr;

class FakeTestPlatformWindow final : public lume::detail::TestPlatformWindow {
 public:
  auto Create(int width, int height, std::string_view /*title*/) -> bool override {
    if (g_fake_state == nullptr) {
      return false;
    }
    ++g_fake_state->create_count;
    if (!g_fake_state->create_result) {
      return false;
    }
    g_fake_state->width = width;
    g_fake_state->height = height;
    return true;
  }

  void Close() override {
    if (g_fake_state != nullptr) {
      ++g_fake_state->close_count;
      g_fake_state->close_thread = std::this_thread::get_id();
    }
  }

  [[nodiscard]] auto Width() const -> int override {
    return g_fake_state == nullptr ? 0 : g_fake_state->width;
  }

  [[nodiscard]] auto Height() const -> int override {
    return g_fake_state == nullptr ? 0 : g_fake_state->height;
  }
};

auto MakeFakeWindow() -> std::unique_ptr<lume::detail::TestPlatformWindow> {
  return std::make_unique<FakeTestPlatformWindow>();
}

class SeamGuard {
 public:
  explicit SeamGuard(FakeWindowState* state) {
    g_fake_state = state;
    lume::detail::SetTestPlatformWindowFactory(&MakeFakeWindow);
  }

  ~SeamGuard() {
    lume::detail::SetTestPlatformWindowFactory(nullptr);
    g_fake_state = nullptr;
  }

  SeamGuard(const SeamGuard&) = delete;
  SeamGuard& operator=(const SeamGuard&) = delete;
};

auto MakeConfig() -> std::shared_ptr<const lume::Config> {
  auto config = std::make_shared<lume::Config>();
  config->window_width = 320;
  config->window_height = 200;
  config->window_title = "Lume teardown";
  return config;
}

auto DrainErrorEvents(lume::RenderThread& thread, std::string_view expected) -> bool {
  bool saw_error = false;
  lume::EngineEvent event;
  while (thread.TryPopEvent(event)) {
    if (event.type == lume::EngineEventType::kError && event.message == expected) {
      saw_error = true;
    }
  }
  return saw_error;
}

// Window creation failure: the render thread closes the platform window before
// Start() reports the failure to the UI thread, and it does so on its own
// thread rather than on the caller's.
auto TestCreationFailureClosesOnRenderThread() -> bool {
  FakeWindowState state;
  const SeamGuard guard(&state);
  const std::thread::id caller = std::this_thread::get_id();
  lume::RenderThread thread(MakeConfig());
  if (thread.Start()) {
    return false;
  }
  if (state.create_count != 1 || state.close_count != 1) {
    return false;
  }
  if (state.close_thread == caller || state.close_thread == std::thread::id{}) {
    return false;
  }
  if (thread.Running()) {
    return false;
  }
  return DrainErrorEvents(thread, "native window creation failed");
}

// The platform window exists but Tgfx window creation fails. Create cleans up
// the platform window, and the render thread's failure path still closes it
// exactly once and publishes the error.
auto TestTgfxWindowFailureClosesOnRenderThread() -> bool {
  FakeWindowState state;
  state.create_result = true;
  const SeamGuard guard(&state);
  const std::thread::id caller = std::this_thread::get_id();
  lume::RenderThread thread(MakeConfig());
  if (thread.Start()) {
    return false;
  }
  if (state.create_count != 1 || state.close_count != 1) {
    return false;
  }
  if (state.close_thread == caller || state.close_thread == std::thread::id{}) {
    return false;
  }
  return DrainErrorEvents(thread, "native window creation failed");
}

// Destroying a RenderThread that was stopped before Start never creates or
// closes a window and never joins a thread.
auto TestStopBeforeStart() -> bool {
  FakeWindowState state;
  const SeamGuard guard(&state);
  lume::RenderThread thread(MakeConfig());
  thread.Stop();
  return state.create_count == 0 && state.close_count == 0 && !thread.Running() &&
         thread.DroppedEvents() == 0;
}

// The destructor of a failed Start only joins: the window was already closed by
// the render thread, so no second close happens.
auto TestFailedStartDestructorOnlyJoins() -> bool {
  FakeWindowState state;
  const SeamGuard guard(&state);
  {
    lume::RenderThread thread(MakeConfig());
    if (thread.Start()) {
      return false;
    }
  }
  return state.create_count == 1 && state.close_count == 1;
}

}  // namespace

auto main() -> int {
  const bool ok = TestCreationFailureClosesOnRenderThread() &&
                  TestTgfxWindowFailureClosesOnRenderThread() && TestStopBeforeStart() &&
                  TestFailedStartDestructorOnlyJoins();
  if (!ok) {
    return 1;
  }
  std::println("test_render_thread_teardown: ok");
  return 0;
}
