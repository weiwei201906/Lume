// Common entry point of the Tgfx backend bridge.
//
// The platform adapters report a PlatformNativeSurface; this file validates the
// platform/backend pair against the compatibility table and asks the selected
// backend translation unit to create the Tgfx window. It runs that creation on
// the platform window thread, which is what macOS requires and a no-op wrapper
// on Windows and Linux.
module;

#include <glog/logging.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "tgfx/gpu/Window.h"

#include "tgfx_bridge_test_seam.h"

module lume.embedder;

#include "platform.h"
#include "tgfx_bridge.h"
#include "tgfx_bridge_backend.h"

namespace lume::detail {

auto CreateTgfxWindow(PlatformWindow& platform) -> std::shared_ptr<tgfx::Window> {
  std::shared_ptr<tgfx::Window> window;
  platform.RunOnWindowThread([&] {
    const PlatformNativeSurface surface = platform.NativeSurface();
    if (const auto test_factory = GetTestTgfxWindowFactory(); test_factory != nullptr) {
      window = test_factory(static_cast<int>(surface.kind), surface.handle);
      return;
    }
    const TgfxBackend backend = CompiledTgfxBackend();
    if (!IsNativeSurfaceSupported(backend, surface.kind)) {
      LOG(ERROR) << "tgfx bridge: backend '" << BackendName(backend)
                 << "' cannot use native surface kind '" << NativeSurfaceKindName(surface.kind)
                 << "'";
      return;
    }
    if (surface.kind == NativeSurfaceKind::kNone || surface.handle == nullptr) {
      LOG(ERROR) << "tgfx bridge: platform window reported no native surface for backend '"
                 << BackendName(backend) << "'";
      return;
    }
    window = CreateBackendTgfxWindow(surface);
    if (window == nullptr) {
      LOG(ERROR) << "tgfx bridge: backend '" << BackendName(backend)
                 << "' could not create a Tgfx window for native surface kind '"
                 << NativeSurfaceKindName(surface.kind) << "'";
    }
  });
  return window;
}

}  // namespace lume::detail
