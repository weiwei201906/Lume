// Logical-DIP coordinate layer on top of physical device pixels.
//
// Config dimensions, widget layout, pointer events as dispatched to widgets,
// and font sizes are logical DIPs (96 DPI units). The platform adapter owns the
// physical/logical factor (Windows: GetDpiForWindow()/96), reports physical
// client pixels, and the embedder converts pointer events, logical viewport
// reporting, and paint scaling. This test uses the private fake-platform seam
// to drive scale 1.0, 1.5, and 2.0 without a real window or GPU: the fake
// receives logical dimensions in Create(), reports a physical Width()/Height(),
// and injects raw physical pointer coordinates and DPI/size changes.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

#include "embedder/platform_window_test_seam.h"
#include "test_support.h"

import std;
import lume;

namespace {

struct FakePollChange {
  // 1-based PollEvents call on which the change takes effect. Mutating inside
  // PollEvents keeps all fake state writes on the render thread.
  int at_poll = 0;
  float dpi_scale = 1.0F;
  // Zero keeps the current dimension.
  int physical_width = 0;
  int physical_height = 0;
};

struct FakeWindowState {
  float dpi_scale = 1.0F;
  bool render_ready = true;
  bool create_result = true;
  int create_count = 0;
  int close_count = 0;
  // Logical DIPs received by Create().
  int logical_width = 0;
  int logical_height = 0;
  // Physical client pixels reported by Width()/Height().
  int physical_width = 0;
  int physical_height = 0;
  // Simulates the OS clamping or adjusting the physical window after Create.
  int physical_override_width = 0;
  int physical_override_height = 0;
  // Raw pointer events in physical client pixels, delivered on the next poll.
  std::vector<lume::detail::RawPointerEvent> pointer_events;
  std::vector<FakePollChange> changes;
  int poll_count = 0;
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
    g_fake_state->logical_width = width;
    g_fake_state->logical_height = height;
    const float scale = g_fake_state->dpi_scale;
    g_fake_state->physical_width = Physical(width, scale);
    g_fake_state->physical_height = Physical(height, scale);
    if (g_fake_state->physical_override_width > 0) {
      g_fake_state->physical_width = g_fake_state->physical_override_width;
    }
    if (g_fake_state->physical_override_height > 0) {
      g_fake_state->physical_height = g_fake_state->physical_override_height;
    }
    return true;
  }

  void Close() override {
    if (g_fake_state != nullptr) {
      ++g_fake_state->close_count;
    }
  }

  [[nodiscard]] auto Width() const -> int override {
    return g_fake_state == nullptr ? 0 : g_fake_state->physical_width;
  }

  [[nodiscard]] auto Height() const -> int override {
    return g_fake_state == nullptr ? 0 : g_fake_state->physical_height;
  }

  [[nodiscard]] auto DpiScale() const -> float override {
    return g_fake_state == nullptr ? 1.0F : g_fake_state->dpi_scale;
  }

  auto PollEvents(std::vector<lume::detail::RawPointerEvent>& events,
                  std::vector<lume::detail::RawKeyEvent>& /*keys*/) -> bool override {
    if (g_fake_state == nullptr) {
      return false;
    }
    ++g_fake_state->poll_count;
    for (const FakePollChange& change : g_fake_state->changes) {
      if (change.at_poll != g_fake_state->poll_count) {
        continue;
      }
      g_fake_state->dpi_scale = change.dpi_scale;
      if (change.physical_width > 0) {
        g_fake_state->physical_width = change.physical_width;
      }
      if (change.physical_height > 0) {
        g_fake_state->physical_height = change.physical_height;
      }
    }
    for (const lume::detail::RawPointerEvent& event : g_fake_state->pointer_events) {
      events.push_back(event);
    }
    g_fake_state->pointer_events.clear();
    return true;
  }

  [[nodiscard]] auto IsRenderReady() const -> bool override {
    return g_fake_state != nullptr && g_fake_state->render_ready;
  }

 private:
  static auto Physical(int logical, float scale) -> int {
    if (logical <= 0) {
      return 0;
    }
    return static_cast<int>(std::lround(static_cast<double>(logical) * static_cast<double>(scale)));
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

auto Near(float actual, float expected, float epsilon = 0.001F) -> bool {
  return std::fabs(actual - expected) <= epsilon;
}

auto MakeRawPointer(int action, int button, float x, float y) -> lume::detail::RawPointerEvent {
  lume::detail::RawPointerEvent event;
  event.action = action;
  event.button = button;
  event.x = x;
  event.y = y;
  return event;
}

auto MakeConfig(std::uint32_t width, std::uint32_t height, std::uint32_t max_frames)
    -> std::shared_ptr<lume::Config> {
  auto config = std::make_shared<lume::Config>();
  config->window_width = width;
  config->window_height = height;
  config->window_title = "Lume DPI test";
  config->max_frames = max_frames;
  return config;
}

template <typename Predicate>
auto WaitForEvent(lume::RenderThread& thread, Predicate predicate,
                  std::chrono::milliseconds timeout) -> std::optional<lume::EngineEvent> {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    lume::EngineEvent event;
    while (thread.TryPopEvent(event)) {
      if (predicate(event)) {
        return event;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return std::nullopt;
}

// Create() receives logical DIPs; Width()/Height() report physical pixels and
// the logical viewport is physical / DpiScale.
LUME_TEST(create_maps_logical_size_to_physical_client_area) {
  const float scales[] = {1.0F, 1.5F, 2.0F};
  for (const float scale : scales) {
    FakeWindowState state;
    state.dpi_scale = scale;
    const SeamGuard guard(&state);
    lume::NativeWindow window;
    LUME_CHECK(window.Create(640, 400, "Lume DPI", ""));
    LUME_CHECK_EQ(state.logical_width, 640);
    LUME_CHECK_EQ(state.logical_height, 400);
    const int expected_width = static_cast<int>(std::lround(640.0 * scale));
    const int expected_height = static_cast<int>(std::lround(400.0 * scale));
    LUME_CHECK_EQ(state.physical_width, expected_width);
    LUME_CHECK_EQ(state.physical_height, expected_height);
    LUME_CHECK_EQ(window.Width(), expected_width);
    LUME_CHECK_EQ(window.Height(), expected_height);
    LUME_CHECK(Near(window.DpiScale(), scale));
    LUME_CHECK(Near(window.LogicalWidth(), 640.0F));
    LUME_CHECK(Near(window.LogicalHeight(), 400.0F));
    window.Close();
    LUME_CHECK_EQ(state.close_count, 1);
  }
}

// Platform adapters report pointer coordinates in physical client pixels; the
// embedder divides by DpiScale so widgets receive logical DIPs.
LUME_TEST(pointer_events_are_converted_to_logical_dips) {
  const float scales[] = {1.0F, 1.5F, 2.0F};
  for (const float scale : scales) {
    FakeWindowState state;
    state.dpi_scale = scale;
    state.pointer_events.push_back(MakeRawPointer(0, 1, 300.0F, 150.0F));
    // The physical bottom-right client corner is (640 * scale, 400 * scale).
    state.pointer_events.push_back(MakeRawPointer(2, 0, 640.0F * scale, 400.0F * scale));
    state.pointer_events.push_back(MakeRawPointer(1, 1, 150.0F, 75.0F));
    const SeamGuard guard(&state);
    lume::NativeWindow window;
    LUME_CHECK(window.Create(640, 400, "Lume DPI", ""));

    std::vector<lume::PointerEvent> events;
    std::vector<lume::KeyEvent> keys;
    LUME_CHECK(window.PollEvents(events, keys));
    LUME_CHECK(keys.empty());
    LUME_CHECK_EQ(events.size(), std::size_t{3});
    if (events.size() != 3) {
      continue;
    }
    // Physical (300, 150) -> logical (300/scale, 150/scale).
    LUME_CHECK(events.at(0).action == lume::PointerAction::kDown);
    LUME_CHECK(events.at(0).button == lume::PointerButton::kLeft);
    LUME_CHECK(Near(events.at(0).x, 300.0F / scale));
    LUME_CHECK(Near(events.at(0).y, 150.0F / scale));
    // The physical bottom-right client corner maps to the logical viewport
    // corner, so a widget at the logical edge is reachable at every scale.
    LUME_CHECK(events.at(1).action == lume::PointerAction::kMove);
    LUME_CHECK(Near(events.at(1).x, 640.0F));
    LUME_CHECK(Near(events.at(1).y, 400.0F));
    // Physical (150, 75) -> logical (100, 50) at 1.5, (75, 37.5) at 2.0.
    LUME_CHECK(events.at(2).action == lume::PointerAction::kUp);
    LUME_CHECK(Near(events.at(2).x, 150.0F / scale));
    LUME_CHECK(Near(events.at(2).y, 75.0F / scale));
    window.Close();
  }
}

// A live scale/size change (the WM_DPICHANGED case) is observed on the next
// read: DpiScale and the logical viewport follow the new physical client area.
LUME_TEST(native_window_follows_runtime_dpi_and_size_changes) {
  FakeWindowState state;
  state.dpi_scale = 1.0F;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  LUME_CHECK(window.Create(640, 400, "Lume DPI", ""));
  LUME_CHECK_EQ(window.Width(), 640);
  LUME_CHECK(Near(window.DpiScale(), 1.0F));

  // 100% 640x400 -> 150% 960x600: the logical viewport is unchanged.
  state.dpi_scale = 1.5F;
  state.physical_width = 960;
  state.physical_height = 600;
  LUME_CHECK_EQ(window.Width(), 960);
  LUME_CHECK_EQ(window.Height(), 600);
  LUME_CHECK(Near(window.DpiScale(), 1.5F));
  LUME_CHECK(Near(window.LogicalWidth(), 640.0F));
  LUME_CHECK(Near(window.LogicalHeight(), 400.0F));

  // New physical size at the new scale: 150% 960x600 -> 200% 1000x500 is a
  // 500x250 logical viewport, and pointer conversion uses the 2.0 factor.
  state.dpi_scale = 2.0F;
  state.physical_width = 1000;
  state.physical_height = 500;
  state.pointer_events.push_back(MakeRawPointer(0, 1, 300.0F, 150.0F));
  std::vector<lume::PointerEvent> events;
  std::vector<lume::KeyEvent> keys;
  LUME_CHECK(window.PollEvents(events, keys));
  LUME_CHECK_EQ(events.size(), std::size_t{1});
  if (events.size() == 1) {
    LUME_CHECK(Near(events.at(0).x, 150.0F));
    LUME_CHECK(Near(events.at(0).y, 75.0F));
  }
  LUME_CHECK(Near(window.DpiScale(), 2.0F));
  LUME_CHECK(Near(window.LogicalWidth(), 500.0F));
  LUME_CHECK(Near(window.LogicalHeight(), 250.0F));
  window.Close();
}

// RenderThread publishes the logical viewport and DPI scale after Start(), and
// a kResize event carries logical DIPs plus the scale that produced them.
LUME_TEST(render_thread_publishes_logical_viewport_and_scale) {
  FakeWindowState state;
  state.dpi_scale = 1.5F;
  state.pointer_events.push_back(MakeRawPointer(0, 1, 300.0F, 150.0F));
  // On the third poll the fake moves the window to a 200% monitor with a
  // larger physical client area: logical 960x600 -> 1600x1000 at 2.0 = 800x500.
  state.changes.push_back(FakePollChange{3, 2.0F, 1600, 1000});
  const SeamGuard guard(&state);
  lume::RenderThread thread(MakeConfig(640, 400, 0));
  LUME_CHECK(thread.Start());
  if (!thread.Running()) {
    return;
  }
  // The fake receives the requested logical size, not physical pixels.
  LUME_CHECK_EQ(state.logical_width, 640);
  LUME_CHECK_EQ(state.logical_height, 400);
  LUME_CHECK_EQ(state.physical_width, 960);
  LUME_CHECK_EQ(state.physical_height, 600);
  LUME_CHECK(Near(thread.DpiScale(), 1.5F));
  LUME_CHECK(Near(thread.ViewportWidth(), 640.0F));
  LUME_CHECK(Near(thread.ViewportHeight(), 400.0F));

  const auto pointer = WaitForEvent(
      thread,
      [](const lume::EngineEvent& event) { return event.type == lume::EngineEventType::kPointer; },
      std::chrono::milliseconds(3000));
  LUME_CHECK(pointer.has_value());
  if (pointer.has_value()) {
    LUME_CHECK(pointer->pointer.action == lume::PointerAction::kDown);
    LUME_CHECK(Near(pointer->pointer.x, 200.0F));
    LUME_CHECK(Near(pointer->pointer.y, 100.0F));
  }

  const auto resize = WaitForEvent(
      thread,
      [](const lume::EngineEvent& event) { return event.type == lume::EngineEventType::kResize; },
      std::chrono::milliseconds(3000));
  LUME_CHECK(resize.has_value());
  if (resize.has_value()) {
    LUME_CHECK(Near(resize->width, 800.0F));
    LUME_CHECK(Near(resize->height, 500.0F));
    LUME_CHECK(Near(resize->dpi_scale, 2.0F));
  }
  LUME_CHECK(Near(thread.DpiScale(), 2.0F));
  LUME_CHECK(Near(thread.ViewportWidth(), 800.0F));
  LUME_CHECK(Near(thread.ViewportHeight(), 500.0F));

  thread.Stop();
  thread.Wait();
  LUME_CHECK_EQ(state.close_count, 1);
}

// Application lays out in logical DIPs at every scale: the same 640x400
// logical widget tree fills the 960x600 / 1280x800 physical client areas.
LUME_TEST(application_lays_out_in_logical_dips_at_each_scale) {
  const float scales[] = {1.0F, 1.5F, 2.0F};
  for (const float scale : scales) {
    FakeWindowState state;
    state.dpi_scale = scale;
    const SeamGuard guard(&state);
    lume::Application app(MakeConfig(640, 400, 1));
    const auto root = std::make_shared<lume::Widget>();
    const auto child = std::make_shared<lume::Widget>();
    child->SetWidth(320.0F);
    child->SetHeight(200.0F);
    root->AddChild(child);
    LUME_CHECK_EQ(app.Run(root), 0);
    LUME_CHECK(Near(app.DpiScale(), scale));
    LUME_CHECK_EQ(state.logical_width, 640);
    LUME_CHECK_EQ(state.logical_height, 400);
    LUME_CHECK(Near(root->Bounds().Width(), 640.0F));
    LUME_CHECK(Near(root->Bounds().Height(), 400.0F));
    LUME_CHECK(Near(child->Bounds().Width(), 320.0F));
    LUME_CHECK(Near(child->Bounds().Height(), 200.0F));
    LUME_CHECK_EQ(state.close_count, 1);
  }
}

// When the OS clamps the physical window smaller than the requested logical
// size, the first layout follows the actual (logical) client area reported by
// the render thread instead of Config::window_width/height.
LUME_TEST(application_uses_actual_logical_viewport_when_os_clamps) {
  FakeWindowState state;
  state.dpi_scale = 1.5F;
  state.physical_override_width = 720;
  state.physical_override_height = 450;
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(640, 400, 1));
  const auto root = std::make_shared<lume::Widget>();
  LUME_CHECK_EQ(app.Run(root), 0);
  LUME_CHECK_EQ(state.logical_width, 640);
  LUME_CHECK_EQ(state.physical_width, 720);
  LUME_CHECK_EQ(state.physical_height, 450);
  LUME_CHECK(Near(app.DpiScale(), 1.5F));
  // 720x450 physical at 1.5 is 480x300 logical, not the requested 640x400.
  LUME_CHECK(Near(root->Bounds().Width(), 480.0F));
  LUME_CHECK(Near(root->Bounds().Height(), 300.0F));
  LUME_CHECK_EQ(state.close_count, 1);
}

// A physical resize that also changes scale relayouts the widget tree in the
// new logical viewport and updates Application::DpiScale().
LUME_TEST(application_relayouts_on_resize_and_dpi_change) {
  FakeWindowState state;
  state.dpi_scale = 1.5F;
  // 150% 960x600 -> 200% 1600x1000: logical 640x400 -> 800x500.
  state.changes.push_back(FakePollChange{3, 2.0F, 1600, 1000});
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(640, 400, 12));
  const auto root = std::make_shared<lume::Widget>();
  const auto child = std::make_shared<lume::Widget>();
  child->SetWidth(200.0F);
  child->SetHeight(100.0F);
  root->AddChild(child);
  LUME_CHECK_EQ(app.Run(root), 0);
  LUME_CHECK(Near(app.DpiScale(), 2.0F));
  LUME_CHECK(Near(root->Bounds().Width(), 800.0F));
  LUME_CHECK(Near(root->Bounds().Height(), 500.0F));
  LUME_CHECK(Near(child->Bounds().Width(), 200.0F));
  LUME_CHECK(Near(child->Bounds().Height(), 100.0F));
  LUME_CHECK_EQ(state.close_count, 1);
}

// A DPI change that preserves the logical size (100% 640x400 -> 200% 1280x800)
// still reports the new scale and forces a repaint; layout stays 640x400.
LUME_TEST(application_repaints_on_dpi_change_with_same_logical_size) {
  FakeWindowState state;
  state.dpi_scale = 1.0F;
  state.changes.push_back(FakePollChange{3, 2.0F, 1280, 800});
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(640, 400, 12));
  const auto root = std::make_shared<lume::Widget>();
  root->SetBackground(lume::Color::FromRgba8(30, 40, 50));
  LUME_CHECK_EQ(app.Run(root), 0);
  LUME_CHECK(Near(app.DpiScale(), 2.0F));
  LUME_CHECK(Near(root->Bounds().Width(), 640.0F));
  LUME_CHECK(Near(root->Bounds().Height(), 400.0F));
  LUME_CHECK(app.SubmittedFrames() >= std::uint64_t{2});
  LUME_CHECK_EQ(state.close_count, 1);
}

// End to end: a click at physical (200, 100) on a 200% window is dispatched as
// logical (100, 50) and hits a child whose logical bounds are [0, 150) x [0, 80).
// Treating the physical point as logical would miss the child.
LUME_TEST(application_dispatches_scaled_pointer_in_logical_dips) {
  FakeWindowState state;
  state.dpi_scale = 2.0F;
  state.pointer_events.push_back(MakeRawPointer(0, 1, 200.0F, 100.0F));
  state.pointer_events.push_back(MakeRawPointer(1, 1, 200.0F, 100.0F));
  const SeamGuard guard(&state);
  lume::Application app(MakeConfig(640, 400, 10));
  const auto root = std::make_shared<lume::Widget>();
  root->SetBackground(lume::Color::FromRgba8(20, 20, 20));
  const auto target = std::make_shared<lume::Widget>();
  target->SetWidth(150.0F);
  target->SetHeight(80.0F);
  target->SetBackground(lume::Color::FromRgba8(80, 90, 100));
  int clicks = 0;
  target->SetOnClick([&clicks] { ++clicks; });
  root->AddChild(target);
  LUME_CHECK_EQ(app.Run(root), 0);
  LUME_CHECK(Near(root->Bounds().Width(), 640.0F));
  LUME_CHECK(Near(root->Bounds().Height(), 400.0F));
  LUME_CHECK_EQ(clicks, 1);
  LUME_CHECK_EQ(state.close_count, 1);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
