// Teardown ordering and failure cleanup for the native window embedder.
//
// The real platform adapters need a display and a GPU, so these tests use the
// private fake-platform seam. The first test drives the same ordering helper
// NativeWindow::Close uses with fake Tgfx resources and a fake platform; the
// rest check that NativeWindow releases the platform window on every Create
// failure path and that Close stays idempotent. A render-ready fake also lets
// BeginFrame reach the window-thread hook used for surface creation without a
// GPU, so the tests record that hook.
#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "embedder/native_window_teardown.h"
#include "embedder/platform_window_test_seam.h"

import std;
import lume;

namespace {

struct OrderRecorder {
  std::vector<std::string> events;
};

// Fake Tgfx resources. Each method appends the step name so the test can check
// the exact release order.
struct FakeResources {
  OrderRecorder* recorder = nullptr;

  void ClearCanvas() {
    recorder->events.emplace_back("canvas");
  }

  void ReleaseSurface() {
    recorder->events.emplace_back("surface");
  }

  void ClearTextBlobs() {
    recorder->events.emplace_back("text_blobs");
  }

  void ReleaseTypefaces() {
    recorder->events.emplace_back("typefaces");
  }

  void ReleaseContext() {
    recorder->events.emplace_back("context");
  }

  void ReleaseDevice() {
    recorder->events.emplace_back("device");
  }

  void ReleaseTgfxWindow() {
    recorder->events.emplace_back("tgfx_window");
  }
};

struct FakePlatformCloser {
  OrderRecorder* recorder = nullptr;

  void ClosePlatform() {
    recorder->events.emplace_back("platform");
  }
};

struct FakeWindowState {
  bool create_result = false;
  int create_count = 0;
  int close_count = 0;
  std::thread::id close_thread;
  int run_on_window_thread_calls = 0;
  int window_thread_tasks_run = 0;
  bool render_ready = false;
  // This file exercises the surface-hook path, so its render-ready fake opts
  // out of headless frame replay and keeps the original BeginFrame behavior.
  bool replay_frames = false;
  bool forward_window_thread_task = true;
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

  void RunOnWindowThread(const std::function<void()>& task) override {
    bool forward = true;
    if (g_fake_state != nullptr) {
      ++g_fake_state->run_on_window_thread_calls;
      forward = g_fake_state->forward_window_thread_task;
      if (forward) {
        ++g_fake_state->window_thread_tasks_run;
      }
    }
    if (forward) {
      task();
    }
  }

  [[nodiscard]] auto IsRenderReady() const -> bool override {
    return g_fake_state != nullptr && g_fake_state->render_ready;
  }

  [[nodiscard]] auto SupportsFrameReplay() const -> bool override {
    return g_fake_state != nullptr && g_fake_state->render_ready && g_fake_state->replay_frames;
  }
};

auto MakeFakeWindow() -> std::unique_ptr<lume::detail::TestPlatformWindow> {
  return std::make_unique<FakeTestPlatformWindow>();
}

// Installs the fake factory for one test and restores the real adapter on exit.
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

auto TestTeardownOrder() -> bool {
  OrderRecorder recorder;
  FakeResources resources{&recorder};
  FakePlatformCloser platform{&recorder};
  lume::detail::CloseNativeWindowInOrder(resources, platform);

  const std::array<std::string_view, 8> expected = {
      "canvas",  "surface", "text_blobs",  "typefaces",
      "context", "device",  "tgfx_window", "platform",
  };
  if (recorder.events.size() != expected.size()) {
    return false;
  }
  for (std::size_t index = 0; index < expected.size(); ++index) {
    if (recorder.events.at(index) != expected.at(index)) {
      return false;
    }
  }
  // The platform window is the last thing closed; every Tgfx release preceded
  // it.
  return recorder.events.back() == "platform";
}

auto TestCreateFailureClosesPlatform() -> bool {
  FakeWindowState state;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  const bool created = window.Create(320, 200, "Lume", "");
  if (created || state.create_count != 1 || state.close_count != 1) {
    return false;
  }
  // A failed Create leaves no usable window, and Close is idempotent.
  if (window.Width() != 0 || window.Height() != 0) {
    return false;
  }
  window.Close();
  window.Close();
  return state.close_count == 1;
}

auto TestTgfxWindowFailureClosesPlatform() -> bool {
  FakeWindowState state;
  state.create_result = true;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  // The fake platform creates a window but never a Tgfx window, so Create
  // fails after platform creation and must still close the platform window.
  const bool created = window.Create(320, 200, "Lume", "");
  if (created || state.create_count != 1 || state.close_count != 1) {
    return false;
  }
  if (window.Width() != 0 || window.Height() != 0) {
    return false;
  }
  if (window.BeginFrame(lume::Color::FromRgba8(0, 0, 0))) {
    return false;
  }
  window.Close();
  return state.close_count == 1;
}

auto TestCreateRetriesAfterFailure() -> bool {
  FakeWindowState state;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  if (window.Create(320, 200, "Lume", "")) {
    return false;
  }
  state.create_result = true;
  // The second attempt gets a fresh fake platform window; the Tgfx window
  // still fails, so the count reaches two clean create/close pairs.
  if (window.Create(640, 480, "Lume", "")) {
    return false;
  }
  return state.create_count == 2 && state.close_count == 2;
}

auto TestCloseBeforeCreate() -> bool {
  FakeWindowState state;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  window.Close();
  window.Close();
  return window.Width() == 0 && state.create_count == 0 && state.close_count == 0;
}

// BeginFrame creates the surface inside PlatformWindow::RunOnWindowThread. A
// render-ready fake lets Create succeed without a GPU, so the hook records the
// call and forwards the task, which reaches Surface::MakeFrom with empty
// render state and safely produces no surface.
auto TestSurfaceCreationUsesWindowThread() -> bool {
  FakeWindowState state;
  state.create_result = true;
  state.render_ready = true;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  if (!window.Create(320, 200, "Lume", "")) {
    return false;
  }
  // Create only sets up the window; the hook runs when a frame needs a surface.
  if (state.run_on_window_thread_calls != 0) {
    return false;
  }
  if (window.BeginFrame(lume::Color::FromRgba8(0, 0, 0))) {
    return false;
  }
  if (state.run_on_window_thread_calls != 1 || state.window_thread_tasks_run != 1) {
    return false;
  }
  // The task produced no surface, so the next frame requests creation again
  // instead of reusing anything.
  if (window.BeginFrame(lume::Color::FromRgba8(0, 0, 0))) {
    return false;
  }
  if (state.run_on_window_thread_calls != 2 || state.window_thread_tasks_run != 2) {
    return false;
  }
  // The hook owns execution of the creation task: when it withholds the task
  // no surface is created, and BeginFrame still reports failure.
  state.forward_window_thread_task = false;
  if (window.BeginFrame(lume::Color::FromRgba8(0, 0, 0))) {
    return false;
  }
  if (state.run_on_window_thread_calls != 3 || state.window_thread_tasks_run != 2) {
    return false;
  }
  window.Close();
  return state.close_count == 1;
}

// Without a platform window (before Create, or after a failed Create closed
// it), BeginFrame returns false without invoking the window-thread hook.
auto TestBeginFrameWithoutPlatformSkipsHook() -> bool {
  FakeWindowState state;
  state.render_ready = true;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  if (window.BeginFrame(lume::Color::FromRgba8(0, 0, 0))) {
    return false;
  }
  if (state.run_on_window_thread_calls != 0) {
    return false;
  }
  state.create_result = true;
  state.render_ready = false;
  if (window.Create(320, 200, "Lume", "")) {
    return false;
  }
  // Create's bridge runs the (failing) Tgfx window creation through the
  // platform's window-thread hook once; BeginFrame itself must add no call.
  const int calls_after_create = state.run_on_window_thread_calls;
  if (calls_after_create != 1) {
    return false;
  }
  if (window.BeginFrame(lume::Color::FromRgba8(0, 0, 0))) {
    return false;
  }
  return state.run_on_window_thread_calls == calls_after_create && state.close_count == 1;
}

}  // namespace

auto main() -> int {
  const std::array<std::pair<const char*, bool (*)()>, 7> tests = {{
      {"teardown_order", &TestTeardownOrder},
      {"create_failure_closes_platform", &TestCreateFailureClosesPlatform},
      {"tgfx_window_failure_closes_platform", &TestTgfxWindowFailureClosesPlatform},
      {"create_retries_after_failure", &TestCreateRetriesAfterFailure},
      {"close_before_create", &TestCloseBeforeCreate},
      {"surface_creation_uses_window_thread", &TestSurfaceCreationUsesWindowThread},
      {"begin_frame_without_platform_skips_hook", &TestBeginFrameWithoutPlatformSkipsHook},
  }};
  bool ok = true;
  for (const auto& [name, test] : tests) {
    if (!test()) {
      std::println(stderr, "test_embedder_teardown: {} failed", name);
      ok = false;
    }
  }
  if (!ok) {
    return 1;
  }
  std::println("test_embedder_teardown: ok");
  return 0;
}
