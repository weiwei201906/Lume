#include <memory>
#include <string_view>
#include <vector>

#include "tgfx/gpu/Window.h"

module lume.embedder;

#include "platform.h"

namespace lume::detail {
namespace {

class UnsupportedWindow final : public PlatformWindow {
 public:
  auto Create(int /*width*/, int /*height*/, std::string_view /*title*/) -> bool override {
    return false;
  }

  auto PollEvents(std::vector<RawPointerEvent>& /*events*/) -> bool override {
    return false;
  }

  void Close() override {}

  auto CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> override {
    return nullptr;
  }
};

}  // namespace

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow> {
  return std::make_unique<UnsupportedWindow>();
}

}  // namespace lume::detail
