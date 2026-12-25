#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

module lume.embedder;

#include "platform.h"

namespace lume::detail {
namespace {

class UnsupportedWindow final : public PlatformWindow {
 public:
  auto Create(int /*width*/, int /*height*/, std::string_view /*title*/) -> bool override {
    return false;
  }

  auto PollEvents(std::vector<RawPointerEvent>& /*events*/, std::vector<RawKeyEvent>& /*keys*/)
      -> bool override {
    return false;
  }

  void Close() override {}

  void RunOnWindowThread(const std::function<void()>& task) override {
    task();
  }

  [[nodiscard]] auto DpiScale() const -> float override {
    return 1.0F;
  }

  [[nodiscard]] auto NativeSurface() const -> PlatformNativeSurface override {
    return {};
  }

  [[nodiscard]] auto Width() const -> int override {
    return 0;
  }

  [[nodiscard]] auto Height() const -> int override {
    return 0;
  }
};

}  // namespace

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow> {
  return std::make_unique<UnsupportedWindow>();
}

// C ABI name shared with the non-module macOS adapter; Google naming does not apply.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" void lume_pump_platform_main_thread() {}

}  // namespace lume::detail
