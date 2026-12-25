// Linux/OpenGL bridge: an X11 window becomes a Tgfx EGL window.
//
// Selected by build.mcpp for platform=linux, backend=opengl. The .cxx
// extension is outside mcpp's default src/**/*.cpp source glob, so build.mcpp
// can select exactly one backend translation unit without compiling the
// other platforms' bridges.
module;

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <glog/logging.h>

#include "tgfx/gpu/opengl/egl/EGLWindow.h"

module lume.embedder;

#include "platform.h"
#include "tgfx_bridge.h"
#include "tgfx_bridge_backend.h"

namespace lume::detail {

auto CreateBackendTgfxWindow(const PlatformNativeSurface& surface)
    -> std::shared_ptr<tgfx::Window> {
  if (surface.kind != NativeSurfaceKind::X11Window || surface.handle == nullptr) {
    LOG(ERROR) << "tgfx bridge (linux/opengl): expected an X11 window surface, got '"
               << NativeSurfaceKindName(surface.kind) << "'";
    return nullptr;
  }
  const auto xid = reinterpret_cast<std::uintptr_t>(surface.handle);
  return tgfx::EGLWindow::MakeFrom(static_cast<EGLNativeWindowType>(xid));
}

}  // namespace lume::detail
