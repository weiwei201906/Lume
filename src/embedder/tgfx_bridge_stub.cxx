// Fallback bridge for platforms without a native adapter (platform/stub.cpp).
//
// Selected by build.mcpp when the target OS is not Windows, Linux, or macOS.
// It has no Tgfx backend headers and always fails closed: the unsupported
// platform window never produces a native surface, so there is nothing a
// backend could present into.
module;

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <glog/logging.h>

#include "tgfx/gpu/Window.h"

module lume.embedder;

#include "platform.h"
#include "tgfx_bridge.h"
#include "tgfx_bridge_backend.h"

namespace lume::detail {

auto CreateBackendTgfxWindow(const PlatformNativeSurface& surface)
    -> std::shared_ptr<tgfx::Window> {
  LOG(ERROR) << "tgfx bridge: no backend bridge exists for native surface kind '"
             << NativeSurfaceKindName(surface.kind) << "' on this platform";
  return nullptr;
}

}  // namespace lume::detail
