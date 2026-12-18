// Private test seam for the native platform window adapter.
//
// NativeWindow normally creates its adapter with detail::CreatePlatformWindow().
// Tests install a fake TestPlatformWindow to exercise failure cleanup and
// teardown ordering without a display or a GPU. The embedder wraps the fake in
// an adapter whose CreateTgfxWindow() always fails, so a fake window reaches the
// pre-GPU paths of NativeWindow::Create. The seam is private to Lume and is not
// part of the public embedding API.
#pragma once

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
