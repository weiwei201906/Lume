// Teardown ordering for NativeWindow.
//
// Tgfx objects retain handles into the native window: WGL/EGL/CGL surfaces and
// the GPU device reference the HWND, X11 window, or NSView that created them.
// Releasing those Tgfx objects after the platform window has closed its native
// handle is a use-after-free inside the graphics driver, so every Tgfx object
// must be gone before the platform adapter closes the window and display.
//
// The sequence lives here so tests can exercise it with fake resources, while
// NativeWindow::Close supplies the real release operations.
#pragma once

namespace lume::detail {

// `Resources` supplies the Tgfx release steps and `Platform` closes the native
// window/display. Both are called once, in dependency order:
//   canvas, surface, text blobs, typefaces, context, device, tgfx window,
//   platform window/display.
template <typename Resources, typename Platform>
void CloseNativeWindowInOrder(Resources& resources, Platform& platform) {
  resources.ClearCanvas();
  resources.ReleaseSurface();
  resources.ClearTextBlobs();
  resources.ReleaseTypefaces();
  resources.ReleaseContext();
  resources.ReleaseDevice();
  resources.ReleaseTgfxWindow();
  platform.ClosePlatform();
}

}  // namespace lume::detail
