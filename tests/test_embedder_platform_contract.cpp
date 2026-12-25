// PlatformWindow must be implementable without any Tgfx header or include
// order: this translation unit includes only the platform interface and
// defines a complete adapter. If platform.h ever names a Tgfx type again, this
// test stops compiling without the graphics headers in scope.
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "platform.h"

namespace {

class PlatformOnlyWindow final : public lume::detail::PlatformWindow {
 public:
  auto Create(int width, int height, std::string_view /*title*/) -> bool override {
    width_ = width;
    height_ = height;
    return true;
  }

  auto PollEvents(std::vector<lume::detail::RawPointerEvent>& /*events*/,
                  std::vector<lume::detail::RawKeyEvent>& /*keys*/) -> bool override {
    return true;
  }

  void Close() override {}

  [[nodiscard]] auto NativeSurface() const -> lume::detail::PlatformNativeSurface override {
    return {lume::detail::NativeSurfaceKind::X11Window, nullptr};
  }

  [[nodiscard]] auto Width() const -> int override {
    return width_;
  }

  [[nodiscard]] auto Height() const -> int override {
    return height_;
  }

  [[nodiscard]] auto DpiScale() const -> float override {
    return 1.0F;
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    task();
  }

 private:
  int width_ = 0;
  int height_ = 0;
};

}  // namespace

auto main() -> int {
  PlatformOnlyWindow window;
  if (!window.Create(320, 200, "Lume")) {
    return 1;
  }
  if (window.Width() != 320 || window.Height() != 200 || window.DpiScale() != 1.0F) {
    return 1;
  }
  const lume::detail::PlatformNativeSurface surface = window.NativeSurface();
  if (surface.kind != lume::detail::NativeSurfaceKind::X11Window || surface.handle != nullptr) {
    return 1;
  }
  return 0;
}
