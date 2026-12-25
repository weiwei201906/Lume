// BackendStatus contract and backend-failure propagation.
//
// #79: EndFrame() used to return void, so a failed replay/submit was silently
// counted as a completed frame. These tests use the private fake-platform seam
// to stand in for the whole backend: BeginFrame/EndFrame report success or
// failure without a GPU. They cover the BackendStatus returned by EndFrame, the
// RenderThread counters (FramesCompleted/FramesFailed), the kError event, and
// the fail-closed Application exit path.
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "embedder/platform_window_test_seam.h"
#include "test_support.h"

import std;
import lume;

namespace {

struct FakeBackendState {
  bool create_result = true;
  bool begin_ok = true;
  bool end_ok = true;
  std::string end_message = "injected submit failure";
  int create_count = 0;
  int close_count = 0;
  int begin_count = 0;
  int end_count = 0;
  int width = 320;
  int height = 200;
  // When true, Create keeps the state's width/height instead of the requested
  // logical size. Setting both to 0 models a minimized, zero-area client.
  bool override_size = false;
};

FakeBackendState* g_state = nullptr;

class FakeBackendWindow final : public lume::detail::TestPlatformWindow {
 public:
  auto Create(int width, int height, std::string_view /*title*/) -> bool override {
    if (g_state == nullptr) {
      return false;
    }
    ++g_state->create_count;
    if (!g_state->create_result) {
      return false;
    }
    if (!g_state->override_size) {
      g_state->width = width;
      g_state->height = height;
    }
    return true;
  }

  void Close() override {
    if (g_state != nullptr) {
      ++g_state->close_count;
    }
  }

  [[nodiscard]] auto Width() const -> int override {
    return g_state == nullptr ? 0 : g_state->width;
  }

  [[nodiscard]] auto Height() const -> int override {
    return g_state == nullptr ? 0 : g_state->height;
  }

  [[nodiscard]] auto IsRenderReady() const -> bool override {
    return g_state != nullptr;
  }

  [[nodiscard]] auto SupportsFrameReplay() const -> bool override {
    return g_state != nullptr;
  }

  auto BeginFrame() -> lume::detail::TestFrameResult override {
    if (g_state == nullptr) {
      return lume::detail::TestFrameResult{false, "fake state is missing"};
    }
    ++g_state->begin_count;
    if (!g_state->begin_ok) {
      return lume::detail::TestFrameResult{false, "injected begin failure"};
    }
    return {};
  }

  auto EndFrame() -> lume::detail::TestFrameResult override {
    if (g_state == nullptr) {
      return lume::detail::TestFrameResult{false, "fake state is missing"};
    }
    ++g_state->end_count;
    if (!g_state->end_ok) {
      return lume::detail::TestFrameResult{false, g_state->end_message};
    }
    return {};
  }
};

auto MakeFakeWindow() -> std::unique_ptr<lume::detail::TestPlatformWindow> {
  return std::make_unique<FakeBackendWindow>();
}

// Installs the fake backend factory for one test and restores the real adapter.
class SeamGuard {
 public:
  explicit SeamGuard(FakeBackendState* state) {
    g_state = state;
    lume::detail::SetTestPlatformWindowFactory(&MakeFakeWindow);
  }

  ~SeamGuard() {
    lume::detail::SetTestPlatformWindowFactory(nullptr);
    g_state = nullptr;
  }

  SeamGuard(const SeamGuard&) = delete;
  SeamGuard& operator=(const SeamGuard&) = delete;
};

auto MakeConfig() -> std::shared_ptr<lume::Config> {
  auto config = std::make_shared<lume::Config>();
  config->window_width = 320;
  config->window_height = 200;
  config->window_title = "Lume backend status test";
  config->replay_timeout_ms = 2000;
  return config;
}

auto MakeFrame(std::uint64_t number) -> std::shared_ptr<lume::Frame> {
  auto frame = std::make_shared<lume::Frame>();
  frame->BeginPass(64);
  frame->number = number;
  frame->MarkInFlight();
  return frame;
}

auto DrainEvents(lume::RenderThread& thread) -> std::vector<lume::EngineEvent> {
  std::vector<lume::EngineEvent> events;
  lume::EngineEvent event;
  while (thread.TryPopEvent(event)) {
    events.push_back(std::move(event));
  }
  return events;
}

auto FindEvent(const std::vector<lume::EngineEvent>& events, lume::EngineEventType type)
    -> const lume::EngineEvent* {
  const auto found = std::ranges::find_if(
      events, [type](const lume::EngineEvent& event) { return event.type == type; });
  return found == events.end() ? nullptr : &*found;
}

// NativeWindow::EndFrame reports success, a missing frame, and an injected
// submit failure through BackendStatus, and a failure leaves the window usable
// for a later frame.
LUME_TEST(native_window_end_frame_status_contract) {
  FakeBackendState state;
  const SeamGuard guard(&state);
  lume::NativeWindow window;
  const lume::Color clear = lume::Color::FromRgba8(0, 0, 0);

  // No begun frame yet: EndFrame must not pretend to submit one.
  const lume::BackendStatus unstarted = window.EndFrame();
  LUME_CHECK(!unstarted.Ok());
  LUME_CHECK(unstarted.ErrorCode() == lume::BackendErrorCode::kNotReady);
  LUME_CHECK(!unstarted.Message().empty());
  LUME_CHECK(!static_cast<bool>(unstarted));
  LUME_CHECK_EQ(state.end_count, 0);

  LUME_CHECK(window.Create(320, 200, "Lume", ""));
  LUME_CHECK(window.BeginFrame(clear));
  const lume::BackendStatus success = window.EndFrame();
  LUME_CHECK(success.Ok());
  LUME_CHECK(success.ErrorCode() == lume::BackendErrorCode::kOk);
  LUME_CHECK(success.Message().empty());
  LUME_CHECK(static_cast<bool>(success));
  LUME_CHECK_EQ(state.begin_count, 1);
  LUME_CHECK_EQ(state.end_count, 1);

  // EndFrame completes exactly one frame; a second call has nothing to submit.
  LUME_CHECK(window.EndFrame().ErrorCode() == lume::BackendErrorCode::kNotReady);
  LUME_CHECK_EQ(state.end_count, 1);

  // A backend submit failure becomes a kSubmitFailed status carrying the
  // backend's message, and does not poison later frames.
  state.end_ok = false;
  LUME_CHECK(window.BeginFrame(clear));
  const lume::BackendStatus failed = window.EndFrame();
  LUME_CHECK(!failed.Ok());
  LUME_CHECK(failed.ErrorCode() == lume::BackendErrorCode::kSubmitFailed);
  LUME_CHECK(failed.Message() == "injected submit failure");
  LUME_CHECK(!static_cast<bool>(failed));
  LUME_CHECK_EQ(state.begin_count, 2);
  LUME_CHECK_EQ(state.end_count, 2);

  // An empty backend message still yields a non-empty diagnostic.
  state.end_message.clear();
  LUME_CHECK(window.BeginFrame(clear));
  const lume::BackendStatus unnamed = window.EndFrame();
  LUME_CHECK(unnamed.ErrorCode() == lume::BackendErrorCode::kSubmitFailed);
  LUME_CHECK(!unnamed.Message().empty());

  state.end_ok = true;
  LUME_CHECK(window.BeginFrame(clear));
  LUME_CHECK(window.EndFrame().Ok());

  // A failed BeginFrame means EndFrame has no frame to submit.
  state.begin_ok = false;
  const int end_count_before = state.end_count;
  LUME_CHECK(!window.BeginFrame(clear));
  LUME_CHECK(window.EndFrame().ErrorCode() == lume::BackendErrorCode::kNotReady);
  LUME_CHECK_EQ(state.end_count, end_count_before);

  window.Close();
  const lume::BackendStatus closed = window.EndFrame();
  LUME_CHECK(closed.ErrorCode() == lume::BackendErrorCode::kNotReady);
  LUME_CHECK_EQ(state.close_count, 1);
}

// The unchanged success path: a submitted frame completes, increments
// FramesCompleted, publishes kFramePresented, and produces no error.
LUME_TEST(render_thread_success_path_counts_completed_frame) {
  FakeBackendState state;
  const SeamGuard guard(&state);
  lume::RenderThread thread(MakeConfig());
  LUME_CHECK(thread.Start());
  LUME_CHECK(thread.Running());
  LUME_CHECK_EQ(thread.FramesCompleted(), std::uint64_t{0});
  LUME_CHECK_EQ(thread.FramesFailed(), std::uint64_t{0});

  LUME_CHECK(thread.Submit(MakeFrame(1)));
  LUME_CHECK(thread.WaitFrame(std::chrono::milliseconds(2000)));
  LUME_CHECK_EQ(thread.FramesCompleted(), std::uint64_t{1});
  LUME_CHECK_EQ(thread.FramesFailed(), std::uint64_t{0});

  thread.Stop();
  thread.Wait();
  LUME_CHECK(!thread.Running());
  const std::vector<lume::EngineEvent> events = DrainEvents(thread);
  LUME_CHECK(FindEvent(events, lume::EngineEventType::kError) == nullptr);
  const lume::EngineEvent* presented = FindEvent(events, lume::EngineEventType::kFramePresented);
  LUME_CHECK(presented != nullptr);
  if (presented != nullptr) {
    LUME_CHECK_EQ(presented->frame_number, std::uint64_t{1});
  }
  const lume::EngineEvent* stopped = FindEvent(events, lume::EngineEventType::kStopped);
  LUME_CHECK(stopped != nullptr);
  if (stopped != nullptr) {
    LUME_CHECK_EQ(stopped->frame_number, std::uint64_t{1});
  }
  LUME_CHECK_EQ(state.begin_count, 1);
  LUME_CHECK_EQ(state.end_count, 1);
  LUME_CHECK_EQ(state.close_count, 1);
}

// A failed EndFrame submit is observable and fails closed: the frame is not
// counted as completed, FramesFailed increments, kError carries the frame
// number and backend message, the engine stops, and later submits are refused.
LUME_TEST(render_thread_surfaces_submit_failure) {
  FakeBackendState state;
  state.end_ok = false;
  state.end_message = "injected submit failure";
  const SeamGuard guard(&state);
  lume::RenderThread thread(MakeConfig());
  LUME_CHECK(thread.Start());
  LUME_CHECK(thread.Submit(MakeFrame(7)));

  // The wait reports no completed frame; the render thread stops instead of
  // pretending the frame reached the screen.
  LUME_CHECK(!thread.WaitFrame(std::chrono::milliseconds(2000)));
  LUME_CHECK_EQ(thread.FramesCompleted(), std::uint64_t{0});
  LUME_CHECK_EQ(thread.FramesFailed(), std::uint64_t{1});
  LUME_CHECK_EQ(state.begin_count, 1);
  LUME_CHECK_EQ(state.end_count, 1);
  // The engine is failed and stopping: no new frame can enter the queue.
  LUME_CHECK(!thread.Submit(MakeFrame(8)));

  thread.Stop();
  thread.Wait();
  LUME_CHECK(!thread.Running());
  const std::vector<lume::EngineEvent> events = DrainEvents(thread);
  LUME_CHECK(FindEvent(events, lume::EngineEventType::kFramePresented) == nullptr);
  const lume::EngineEvent* error = FindEvent(events, lume::EngineEventType::kError);
  LUME_CHECK(error != nullptr);
  if (error != nullptr) {
    LUME_CHECK_EQ(error->frame_number, std::uint64_t{7});
    LUME_CHECK(error->message.contains("injected submit failure"));
    LUME_CHECK(error->message.contains("submit_failed"));
    LUME_CHECK(error->message.contains("frame 7"));
  }
  const lume::EngineEvent* stopped = FindEvent(events, lume::EngineEventType::kStopped);
  LUME_CHECK(stopped != nullptr);
  if (stopped != nullptr) {
    // No frame completed, so the terminal event's completed count is zero.
    LUME_CHECK_EQ(stopped->frame_number, std::uint64_t{0});
  }
  LUME_CHECK_EQ(thread.FramesCompleted(), std::uint64_t{0});
  LUME_CHECK_EQ(thread.FramesFailed(), std::uint64_t{1});
  LUME_CHECK_EQ(state.close_count, 1);
}

// A BeginFrame that cannot produce a render target for a non-empty client is a
// replay failure, not a silently presented frame.
LUME_TEST(render_thread_surfaces_begin_failure) {
  FakeBackendState state;
  state.begin_ok = false;
  const SeamGuard guard(&state);
  lume::RenderThread thread(MakeConfig());
  LUME_CHECK(thread.Start());
  LUME_CHECK(thread.Submit(MakeFrame(3)));

  LUME_CHECK(!thread.WaitFrame(std::chrono::milliseconds(2000)));
  LUME_CHECK_EQ(thread.FramesCompleted(), std::uint64_t{0});
  LUME_CHECK_EQ(thread.FramesFailed(), std::uint64_t{1});
  LUME_CHECK_EQ(state.begin_count, 1);
  LUME_CHECK_EQ(state.end_count, 0);

  thread.Stop();
  thread.Wait();
  const std::vector<lume::EngineEvent> events = DrainEvents(thread);
  LUME_CHECK(FindEvent(events, lume::EngineEventType::kFramePresented) == nullptr);
  const lume::EngineEvent* error = FindEvent(events, lume::EngineEventType::kError);
  LUME_CHECK(error != nullptr);
  if (error != nullptr) {
    LUME_CHECK_EQ(error->frame_number, std::uint64_t{3});
    LUME_CHECK(error->message.contains("replay_failed"));
    LUME_CHECK(error->message.contains("could not begin frame"));
  }
  LUME_CHECK(FindEvent(events, lume::EngineEventType::kStopped) != nullptr);
  LUME_CHECK_EQ(state.close_count, 1);
}

// A zero-area client (a minimized window) has nothing to replay or submit. It
// is a skipped frame, not a backend failure: no error and no failed counter.
LUME_TEST(render_thread_skips_zero_area_frame) {
  FakeBackendState state;
  state.override_size = true;
  state.width = 0;
  state.height = 0;
  state.begin_ok = false;
  const SeamGuard guard(&state);
  lume::RenderThread thread(MakeConfig());
  LUME_CHECK(thread.Start());
  LUME_CHECK(thread.Submit(MakeFrame(2)));

  LUME_CHECK(thread.WaitFrame(std::chrono::milliseconds(2000)));
  LUME_CHECK_EQ(thread.FramesCompleted(), std::uint64_t{1});
  LUME_CHECK_EQ(thread.FramesFailed(), std::uint64_t{0});
  LUME_CHECK_EQ(state.begin_count, 1);
  LUME_CHECK_EQ(state.end_count, 0);

  thread.Stop();
  thread.Wait();
  const std::vector<lume::EngineEvent> events = DrainEvents(thread);
  LUME_CHECK(FindEvent(events, lume::EngineEventType::kError) == nullptr);
  LUME_CHECK(FindEvent(events, lume::EngineEventType::kFramePresented) != nullptr);
  LUME_CHECK_EQ(state.close_count, 1);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
