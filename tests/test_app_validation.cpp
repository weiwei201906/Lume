// Application validation and presentation-deadline behavior.
//
// The slow-renderer tests use the private fake-platform seam with a
// render-ready fake: Create succeeds without a GPU, BeginFrame reaches the
// RunOnWindowThread surface hook, and the second frame is slow because the hook
// sleeps. That lets the real Application loop, RenderThread, and frame wait run
// headlessly while standing in for a slow software-GL or CI renderer.
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <thread>

#include "embedder/platform_window_test_seam.h"
#include "test_support.h"

import std;
import lume;

namespace {

struct FakeWindowState {
  bool create_result = true;
  bool render_ready = true;
  int create_count = 0;
  int close_count = 0;
  int width = 0;
  int height = 0;
  std::chrono::milliseconds surface_delay{0};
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
    }
  }

  [[nodiscard]] auto Width() const -> int override {
    return g_fake_state == nullptr ? 0 : g_fake_state->width;
  }

  [[nodiscard]] auto Height() const -> int override {
    return g_fake_state == nullptr ? 0 : g_fake_state->height;
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    // Stands in for a slow surface creation or driver submission on the render
    // thread. It runs after the frame has been consumed, so a deadline miss
    // here is the "began frame, did not finish replay" case.
    if (g_fake_state != nullptr &&
        g_fake_state->surface_delay > std::chrono::milliseconds::zero()) {
      std::this_thread::sleep_for(g_fake_state->surface_delay);
    }
    task();
  }

  [[nodiscard]] auto IsRenderReady() const -> bool override {
    return g_fake_state != nullptr && g_fake_state->render_ready;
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

auto MakeConfig(std::uint32_t present_timeout_ms) -> std::shared_ptr<lume::Config> {
  auto config = std::make_shared<lume::Config>();
  config->window_width = 320;
  config->window_height = 200;
  config->window_title = "Lume timeout test";
  config->max_frames = 1;
  config->present_timeout_ms = present_timeout_ms;
  return config;
}

auto MakeRoot() -> std::shared_ptr<lume::Widget> {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(320.0F);
  root->SetHeight(200.0F);
  root->SetBackground(lume::Color::FromRgba8(20, 30, 40));
  return root;
}

LUME_TEST(invalid_config_is_rejected_before_window_creation) {
  lume::Config invalid;
  invalid.window_width = 0;
  auto config = std::make_shared<const lume::Config>(invalid);
  lume::Application app(config);
  auto root = std::make_shared<lume::Widget>();
  LUME_CHECK_EQ(app.Run(root), 1);
}

LUME_TEST(null_root_is_rejected) {
  auto config = std::make_shared<const lume::Config>();
  lume::Application app(config);
  LUME_CHECK_EQ(app.Run(nullptr), 1);
}

LUME_TEST(valid_config_passes_validation) {
  lume::Config config;
  LUME_CHECK(lume::ValidateConfig(config));
  config.window_width = 0;
  LUME_CHECK(!lume::ValidateConfig(config));
}

// A renderer slower than the old fixed 256 ms deadline (32 x 8 ms) must not be
// declared stalled under the default 5000 ms deadline. The 320 ms delay would
// have failed the old loop with exit code 1; now the frame completes and the
// application exits cleanly after max_frames.
LUME_TEST(slow_renderer_within_default_timeout_completes) {
  FakeWindowState state;
  state.surface_delay = std::chrono::milliseconds(320);
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(lume::Config::kDefaultPresentTimeoutMs));
  const auto root = MakeRoot();
  const auto started = std::chrono::steady_clock::now();
  LUME_CHECK_EQ(app.Run(root), 0);
  const auto elapsed = std::chrono::steady_clock::now() - started;
  LUME_CHECK(elapsed >= std::chrono::milliseconds(300));
  // 100% scaling keeps the pre-DIP behavior: the 320x200 logical viewport maps
  // one-to-one to the physical client area.
  LUME_CHECK(app.DpiScale() == 1.0F);
  LUME_CHECK_EQ(root->Bounds().Width(), 320.0F);
  LUME_CHECK_EQ(root->Bounds().Height(), 200.0F);
  LUME_CHECK_EQ(app.SubmittedFrames(), std::uint64_t{1});
  LUME_CHECK_EQ(app.DroppedCommands(), std::uint64_t{0});
  LUME_CHECK_EQ(app.DroppedTextBytes(), std::uint64_t{0});
  LUME_CHECK_EQ(state.create_count, 1);
  LUME_CHECK_EQ(state.close_count, 1);
}

// A zero timeout removes the deadline entirely: the wait still observes render
// thread progress and completes normally once the slow frame finishes.
LUME_TEST(zero_timeout_waits_for_slow_renderer_without_deadline) {
  FakeWindowState state;
  state.surface_delay = std::chrono::milliseconds(120);
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(0));
  LUME_CHECK_EQ(app.Run(MakeRoot()), 0);
  LUME_CHECK_EQ(app.SubmittedFrames(), std::uint64_t{1});
  LUME_CHECK_EQ(state.close_count, 1);
}

// A real stall still fails closed: with a configured 25 ms deadline and a
// 250 ms surface hook, the wait times out, the loop stops, and Run returns 1.
// The stalled frame stays in flight and teardown joins the render thread only
// after its configured slow work returns.
LUME_TEST(stalled_renderer_fails_closed_at_configured_timeout) {
  FakeWindowState state;
  state.surface_delay = std::chrono::milliseconds(250);
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(25));
  LUME_CHECK_EQ(app.Run(MakeRoot()), 1);
  LUME_CHECK_EQ(app.SubmittedFrames(), std::uint64_t{1});
  LUME_CHECK_EQ(state.create_count, 1);
  LUME_CHECK_EQ(state.close_count, 1);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
