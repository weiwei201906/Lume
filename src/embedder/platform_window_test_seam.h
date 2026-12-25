// Private test seam for the native platform window adapter.
//
// NativeWindow normally creates its adapter with detail::CreatePlatformWindow().
// Tests install a fake TestPlatformWindow to exercise failure cleanup and
// teardown ordering without a display or a GPU. The embedder wraps the fake in
// an adapter whose CreateTgfxWindow() always fails, so a fake window reaches the
// pre-GPU paths of NativeWindow::Create. A fake that reports itself as
// render-ready instead lets Create succeed without a GPU, so a test can stand
// in for the whole backend: NativeWindow::BeginFrame and EndFrame drive the
// TestPlatformWindow frame hooks below, which lets a test replay frames and
// inject begin/submit failures headlessly. A fake that overrides
// SupportsFrameReplay() to false instead keeps the surface-hook path and can
// observe the RunOnWindowThread surface-creation hook in BeginFrame. The seam
// is private to Lume and is not part of the public embedding API.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "platform_events.h"
#include "platform_surface.h"

namespace lume::detail {

// Result of one headless backend frame step. `ok` is success; a failure may
// carry a message, which NativeWindow::EndFrame reports through its
// BackendStatus and RenderThread forwards into the engine kError event.
struct TestFrameResult {
  bool ok = true;
  std::string message;
};

// The subset of the platform adapter that a fake needs to implement.
class TestPlatformWindow {
 public:
  virtual ~TestPlatformWindow() = default;

  virtual auto Create(int width, int height, std::string_view title) -> bool = 0;
  virtual void Close() = 0;
  // The fake's physical client size. Mirrors PlatformWindow::Width()/Height().
  [[nodiscard]] virtual auto Width() const -> int = 0;
  [[nodiscard]] virtual auto Height() const -> int = 0;

  // Mirrors PlatformWindow::DpiScale: physical pixels per logical DIP. A fake
  // that models a scaled display reports 1.5F, 2.0F, and so on. Create()
  // receives logical DIPs and Width()/Height() report physical pixels, just
  // like a real adapter, so a scaled fake computes its physical size itself.
  [[nodiscard]] virtual auto DpiScale() const -> float {
    return 1.0F;
  }

  // Mirrors PlatformWindow::NativeSurface: the opaque handle a backend bridge
  // would receive. The default reports no surface, so the real bridge fails
  // closed; a bridge-seam test overrides this to model the platform it wants.
  [[nodiscard]] virtual auto NativeSurface() const -> PlatformNativeSurface {
    return {};
  }

  // Mirrors PlatformWindow::PollEvents so a fake can inject raw (physical
  // pixel) pointer and key events and simulate resizes or DPI changes on a
  // poll boundary. The default keeps the window alive with no input.
  virtual auto PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
      -> bool {
    (void)events;
    (void)keys;
    return true;
  }

  // Mirrors PlatformWindow::RunOnWindowThread. The default runs the task
  // directly; a fake can record the call, forward the task, or withhold it.
  // The embedder calls this hook when BeginFrame needs to create or recreate
  // the render surface.
  virtual void RunOnWindowThread(const std::function<void()>& task) {
    task();
  }

  // True when the fake stands in for a successfully created window with a
  // Tgfx window, device, and locked context. A fake never supplies a real Tgfx
  // window, so NativeWindow::Create fails by default; a render-ready fake lets
  // Create succeed without a GPU.
  [[nodiscard]] virtual auto IsRenderReady() const -> bool {
    return false;
  }

  // True when the fake stands in for the whole backend and replays frames
  // through the hooks below instead of creating a Tgfx surface. A render-ready
  // fake opts in by default so headless Application and RenderThread tests
  // exercise successful frames; a fake that wants the original behavior
  // (BeginFrame runs RunOnWindowThread surface creation and returns false
  // without a GPU surface) overrides this to false.
  [[nodiscard]] virtual auto SupportsFrameReplay() const -> bool {
    return IsRenderReady();
  }

  // Headless frame replay hooks, consulted only when SupportsFrameReplay() is
  // true. BeginFrame returning ok=false makes NativeWindow::BeginFrame fail, so
  // the render thread reports a replay failure without calling EndFrame.
  // EndFrame's result becomes NativeWindow::EndFrame's BackendStatus: a
  // non-ok result is a submit failure carrying `message` into the engine error
  // event. The fake may sleep here to model a slow renderer or driver submit.
  virtual auto BeginFrame() -> TestFrameResult {
    return {};
  }

  virtual auto EndFrame() -> TestFrameResult {
    return {};
  }
};

using TestPlatformWindowFactory = std::unique_ptr<TestPlatformWindow> (*)();

// Process-wide factory slot. Tests set it before creating a NativeWindow (or
// starting a RenderThread) and reset it with nullptr afterwards.
inline auto& TestPlatformWindowFactorySlot() noexcept {
  static TestPlatformWindowFactory factory = nullptr;
  return factory;
}

inline auto GetTestPlatformWindowFactory() noexcept -> TestPlatformWindowFactory {
  return TestPlatformWindowFactorySlot();
}

inline void SetTestPlatformWindowFactory(TestPlatformWindowFactory factory) noexcept {
  TestPlatformWindowFactorySlot() = factory;
}

}  // namespace lume::detail
