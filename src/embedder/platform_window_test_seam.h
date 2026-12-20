// Private test seam for the native platform window adapter.
//
// NativeWindow normally creates its adapter with detail::CreatePlatformWindow().
// Tests install a fake TestPlatformWindow to exercise failure cleanup and
// teardown ordering without a display or a GPU. The embedder wraps the fake in
// an adapter whose CreateTgfxWindow() always fails, so a fake window reaches the
// pre-GPU paths of NativeWindow::Create. A fake that reports itself as
// render-ready instead lets Create succeed without a GPU, so a test can reach
// the RunOnWindowThread surface-creation hook in NativeWindow::BeginFrame. The
// seam is private to Lume and is not part of the public embedding API.
#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "platform_events.h"

namespace lume::detail {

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
  // it succeed so headless tests can observe BeginFrame asking the platform to
  // run surface creation on its window thread. No GPU surface is created in
  // this mode, so BeginFrame still returns false.
  [[nodiscard]] virtual auto IsRenderReady() const -> bool {
    return false;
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
