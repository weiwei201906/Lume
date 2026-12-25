// Windows/Vulkan bridge: an HWND becomes a Tgfx Vulkan window.
//
// Selected by build.mcpp for platform=windows, backend=vulkan. The .cxx
// extension is outside mcpp's default src/**/*.cpp source glob, so build.mcpp
// selects exactly one backend translation unit.
module;

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glog/logging.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "tgfx/gpu/vulkan/VulkanDevice.h"
#include "tgfx/gpu/vulkan/VulkanWindow.h"

module lume.embedder;

#include "platform.h"
#include "tgfx_bridge.h"
#include "tgfx_bridge_backend.h"

namespace lume::detail {

auto CreateBackendTgfxWindow(const PlatformNativeSurface& surface)
    -> std::shared_ptr<tgfx::Window> {
  if (surface.kind != NativeSurfaceKind::Win32Hwnd || surface.handle == nullptr) {
    LOG(ERROR) << "tgfx bridge (windows/vulkan): expected a Win32 HWND surface, got '"
               << NativeSurfaceKindName(surface.kind) << "'";
    return nullptr;
  }
  auto device = tgfx::VulkanDevice::Make();
  if (device == nullptr) {
    LOG(ERROR) << "tgfx bridge (windows/vulkan): Tgfx could not create the Vulkan device";
    return nullptr;
  }
  return tgfx::VulkanWindow::MakeFrom(static_cast<HWND>(surface.handle), std::move(device));
}

}  // namespace lume::detail
