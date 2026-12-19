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

namespace lume::detail {

// The subset of the platform adapter that a fake needs to implement.
class TestPlatformWindow {
 public:
  virtual ~TestPlatformWindow() = default;

  virtual auto Create(int width, int height, std::string_view title) -> bool = 0;
  virtual void Close() = 0;
  [[nodiscard]] virtual auto Width() const -> int = 0;
  [[nodiscard]] virtual auto Height() const -> int = 0;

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
