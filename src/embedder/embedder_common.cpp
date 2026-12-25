module;

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glog/logging.h>

#include "tgfx/core/Canvas.h"  // NOLINT(misc-header-include-cycle): Tgfx header cycle
#include "tgfx/core/Color.h"
#include "tgfx/core/Font.h"
#include "tgfx/core/Paint.h"
#include "tgfx/core/RRect.h"
#include "tgfx/core/Rect.h"
#include "tgfx/core/Surface.h"
#include "tgfx/core/TextBlob.h"
#include "tgfx/core/Typeface.h"
#include "tgfx/gpu/Context.h"
#include "tgfx/gpu/Window.h"

#include "native_window_teardown.h"
#include "platform_window_test_seam.h"
#include "text/font_size.h"
#include "text_blob_cache.h"
#include "typeface_cache.h"

module lume.embedder;

import lume.config;
import lume.core;

#include "platform.h"
#include "tgfx_bridge.h"

namespace lume {
namespace {

auto ToByte(float value) -> std::uint8_t {
  const float clamped = std::clamp(value, 0.0F, 1.0F);
  return static_cast<std::uint8_t>(std::lround((clamped * 255.0F)));
}

auto ToTgfxColor(const Color& color) -> tgfx::Color {
  return tgfx::Color::FromRGBA(ToByte(color.red), ToByte(color.green), ToByte(color.blue),
                               ToByte(color.alpha));
}

// Packed command colors are already 8-bit, so the backend color is built
// straight from the bytes with no clamp and no rounding pass.
auto ToTgfxColor(Rgba8 color) -> tgfx::Color {
  return tgfx::Color::FromRGBA(color.red, color.green, color.blue, color.alpha);
}

auto ToTgfxRect(const Rect& rect) -> tgfx::Rect {
  return tgfx::Rect::MakeXYWH(rect.left, rect.top, rect.Width(), rect.Height());
}

// Adapts the test seam to the private platform interface. A regular fake never
// gets a Tgfx window, so tests exercise Create failure and Close cleanup; a
// render-ready fake lets Create succeed so BeginFrame can reach the
// window-thread surface hook, and the fake window reports itself alive until
// Close so a RenderThread loop can run frames through it.
class TestPlatformWindowAdapter final : public detail::PlatformWindow {
 public:
  explicit TestPlatformWindowAdapter(std::unique_ptr<detail::TestPlatformWindow> window)
      : window_(std::move(window)) {}

  auto Create(int width, int height, std::string_view title) -> bool override {
    return window_ != nullptr && window_->Create(width, height, title);
  }

  auto PollEvents(std::vector<detail::RawPointerEvent>& events,
                  std::vector<detail::RawKeyEvent>& keys) -> bool override {
    // The fake drives its own event queue and alive state. Without a fake
    // window the adapter is dead, matching the real adapters' closed state.
    return window_ != nullptr && window_->PollEvents(events, keys);
  }

  [[nodiscard]] auto DpiScale() const -> float override {
    return window_ == nullptr ? 1.0F : window_->DpiScale();
  }

  void Close() override {
    if (window_ != nullptr) {
      window_->Close();
    }
  }

  [[nodiscard]] auto NativeSurface() const -> detail::PlatformNativeSurface override {
    return window_ == nullptr ? detail::PlatformNativeSurface{} : window_->NativeSurface();
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    if (window_ != nullptr) {
      window_->RunOnWindowThread(task);
    } else {
      task();
    }
  }

  // Headless frame replay: forward the fake backend hooks so NativeWindow can
  // replay frames and inject begin/submit failures without a GPU.
  // Not overrides: PlatformWindow has no test hooks; NativeWindow reaches these
  // through the concrete adapter pointer in Impl.
  [[nodiscard]] auto SupportsFrameReplay() const -> bool {
    return window_ != nullptr && window_->SupportsFrameReplay();
  }

  auto BeginFrame() -> detail::TestFrameResult {
    if (window_ == nullptr) {
      return detail::TestFrameResult{false, "fake platform window is missing"};
    }
    return window_->BeginFrame();
  }

  auto EndFrame() -> detail::TestFrameResult {
    if (window_ == nullptr) {
      return detail::TestFrameResult{false, "fake platform window is missing"};
    }
    return window_->EndFrame();
  }

  [[nodiscard]] auto Width() const -> int override {
    return window_ == nullptr ? 0 : window_->Width();
  }

  [[nodiscard]] auto Height() const -> int override {
    return window_ == nullptr ? 0 : window_->Height();
  }

 private:
  std::unique_ptr<detail::TestPlatformWindow> window_;
};

}  // namespace

struct NativeWindow::Impl {
  std::unique_ptr<detail::PlatformWindow> platform;
  std::shared_ptr<tgfx::Window> tgfx_window;
  std::shared_ptr<tgfx::Device> device;
  tgfx::Context* context = nullptr;
  // True only while this window holds the device's context lock. A failed
  // lockContext() leaves the device unlocked, so Close must not unlock it.
  bool context_locked = false;
  std::shared_ptr<tgfx::Surface> surface;
  tgfx::Canvas* canvas = nullptr;
  // Resolves the default and per-Text typefaces. The loader runs only on a
  // cache miss; failed paths are negative-cached so an invalid font is not
  // reopened on every text command.
  TypefaceCache<tgfx::Typeface> typefaces{
      [](const std::string& path) { return tgfx::Typeface::MakeFromPath(path); }};
  // Input buffers are reused across polls so a frame with no events does not
  // allocate. text_scratch backs the std::string that Tgfx text shaping needs
  // on a cache miss; shaped runs are reused through text_blobs on every hit.
  std::vector<detail::RawPointerEvent> raw_pointer_events;
  std::vector<detail::RawKeyEvent> raw_key_events;
  std::string text_scratch;
  TextBlobCache<tgfx::TextBlob> text_blobs;
  tgfx::Paint paint;
  int surface_width = 0;
  int surface_height = 0;
  // Non-null only when the platform window is the private test adapter. The
  // test backend owns frame replay when SupportsFrameReplay() is true; real
  // adapters always go through the Tgfx surface below.
  TestPlatformWindowAdapter* test_platform = nullptr;
  // Canvas scale state for the current frame. BeginFrame saves the canvas and
  // applies DpiScale() so logical DIP paint commands rasterize at physical
  // resolution; EndFrame restores to the save count captured before that save.
  int frame_save_count = 0;
  bool frame_scaled = false;
  // True between a successful BeginFrame and EndFrame. EndFrame uses it to
  // distinguish a backend failure from a call with no frame to submit.
  bool frame_active = false;
  // True while the active frame is replayed by the headless test backend.
  bool fake_frame = false;

  // Release steps used by detail::CloseNativeWindowInOrder. Each step is
  // idempotent so Close() can run on a failed or already closed window.
  void ClearCanvas() {
    canvas = nullptr;
  }

  void ReleaseSurface() {
    surface.reset();
    surface_width = 0;
    surface_height = 0;
  }

  void ClearTextBlobs() {
    text_blobs.Clear();
    text_scratch.clear();
  }

  void ReleaseTypefaces() {
    typefaces.Clear();
  }

  void ReleaseContext() {
    context = nullptr;
    if (device != nullptr && context_locked) {
      device->unlock();
    }
    context_locked = false;
  }

  void ReleaseDevice() {
    device.reset();
  }

  void ReleaseTgfxWindow() {
    tgfx_window.reset();
  }

  // Closes the platform window only after every Tgfx object that references
  // its native handle has been released.
  void CloseResources() {
    frame_active = false;
    fake_frame = false;
    frame_scaled = false;
    test_platform = nullptr;

    struct PlatformCloser {
      Impl* self = nullptr;

      void ClosePlatform() {
        if (self->platform != nullptr) {
          self->platform->Close();
          self->platform.reset();
        }
      }
    };

    PlatformCloser closer{this};
    detail::CloseNativeWindowInOrder(*this, closer);
  }
};

NativeWindow::NativeWindow() : impl_(std::make_unique<Impl>()) {}

NativeWindow::~NativeWindow() {
  Close();
}

auto NativeWindow::Create(int width, int height, std::string_view title, std::string_view font_path)
    -> bool {
  // A second Create replaces the previous window. Release its Tgfx resources
  // before touching the platform.
  Close();

  const auto test_factory = detail::GetTestPlatformWindowFactory();
  bool test_render_ready = false;
  if (test_factory != nullptr) {
    auto test_window = test_factory();
    test_render_ready = test_window != nullptr && test_window->IsRenderReady();
    impl_->platform = std::make_unique<TestPlatformWindowAdapter>(std::move(test_window));
    impl_->test_platform = static_cast<TestPlatformWindowAdapter*>(impl_->platform.get());
  } else {
    impl_->platform = detail::CreatePlatformWindow();
  }
  if (impl_->platform == nullptr || !impl_->platform->Create(width, height, title)) {
    LOG(ERROR) << "platform window creation failed";
    Close();
    return false;
  }

  if (test_render_ready) {
    // Headless test seam: the fake stands in for the Tgfx window, device, and
    // locked context so BeginFrame can reach the RunOnWindowThread
    // surface-creation hook without a GPU. tgfx::Surface::MakeFrom(nullptr,
    // nullptr) is a safe no-op, so a frame still cannot be rendered.
    impl_->raw_pointer_events.reserve(32);
    impl_->raw_key_events.reserve(16);
    (void)impl_->typefaces.SetDefault(font_path, kDefaultFontCandidates);
    return true;
  }

  impl_->tgfx_window = detail::CreateTgfxWindow(*impl_->platform);
  if (impl_->tgfx_window == nullptr) {
    LOG(ERROR) << "tgfx could not create a window for the native handle";
    Close();
    return false;
  }
  impl_->device = impl_->tgfx_window->getDevice();
  if (impl_->device == nullptr) {
    LOG(ERROR) << "tgfx window returned no device";
    Close();
    return false;
  }
  impl_->context = impl_->device->lockContext();
  if (impl_->context == nullptr) {
    LOG(ERROR) << "tgfx device could not lock a rendering context";
    Close();
    return false;
  }
  impl_->context_locked = true;
  impl_->raw_pointer_events.reserve(32);
  impl_->raw_key_events.reserve(16);
  // A missing default face is not fatal: a valid per-Text path can still draw,
  // and DrawTextRun resolves the typeface on demand.
  (void)impl_->typefaces.SetDefault(font_path, kDefaultFontCandidates);
  return true;
}

auto NativeWindow::PollEvents(std::vector<PointerEvent>& events, std::vector<KeyEvent>& keys)
    -> bool {
  if (impl_ == nullptr || impl_->platform == nullptr) {
    return false;
  }
  impl_->raw_pointer_events.clear();
  impl_->raw_key_events.clear();
  const bool alive = impl_->platform->PollEvents(impl_->raw_pointer_events, impl_->raw_key_events);
  events.clear();
  keys.clear();
  // Platform adapters report physical client pixels. Widgets hit-test and
  // paint in logical DIPs, so convert once at the embedder boundary.
  const float scale = DpiScale();
  for (const detail::RawPointerEvent& raw : impl_->raw_pointer_events) {
    PointerEvent event;
    event.action = static_cast<PointerAction>(raw.action);
    event.button = static_cast<PointerButton>(raw.button);
    event.x = raw.x / scale;
    event.y = raw.y / scale;
    event.pointer_id = raw.pointer_id < 0 ? 0U : static_cast<std::uint32_t>(raw.pointer_id);
    events.push_back(event);
  }
  for (const detail::RawKeyEvent& raw : impl_->raw_key_events) {
    KeyEvent event;
    event.action = static_cast<KeyAction>(raw.action);
    event.code = static_cast<KeyCode>(raw.code);
    event.character = raw.character;
    event.modifiers.shift = (raw.modifiers & detail::kModifierShift) != 0;
    event.modifiers.ctrl = (raw.modifiers & detail::kModifierCtrl) != 0;
    event.modifiers.alt = (raw.modifiers & detail::kModifierAlt) != 0;
    event.text = raw.text;
    keys.push_back(event);
  }
  return alive;
}

void NativeWindow::PumpMainThread() {
  detail::lume_pump_platform_main_thread();
}

void NativeWindow::Close() {
  if (impl_ == nullptr) {
    return;
  }
  // Tgfx first, platform last. See native_window_teardown.h for the ordering
  // contract; Close is idempotent and safe before Create or after a failure.
  impl_->CloseResources();
}

auto NativeWindow::BeginFrame(const Color& clear_color) -> bool {
  // A null platform means the window was never created or has been closed. A
  // null context or Tgfx window cannot produce a surface either, but
  // tgfx::Surface::MakeFrom() handles both by returning null, so the request
  // still goes through the platform's window-thread hook.
  if (impl_ == nullptr || impl_->platform == nullptr) {
    return false;
  }
  // A new BeginFrame abandons any previous frame state; only EndFrame completes
  // a frame.
  impl_->frame_active = false;
  impl_->fake_frame = false;
  if (impl_->test_platform != nullptr && impl_->test_platform->SupportsFrameReplay()) {
    // Headless test backend: no Tgfx surface is created; the fake owns the
    // frame lifecycle and Draw* calls remain no-ops (the canvas is null).
    const detail::TestFrameResult result = impl_->test_platform->BeginFrame();
    if (!result.ok) {
      if (!result.message.empty()) {
        LOG(ERROR) << "fake backend could not begin frame: " << result.message;
      }
      return false;
    }
    impl_->frame_active = true;
    impl_->fake_frame = true;
    return true;
  }
  const int width = Width();
  const int height = Height();
  if (impl_->surface == nullptr || width != impl_->surface_width ||
      height != impl_->surface_height) {
    // On macOS the CGL/Metal render target is created inside Surface::MakeFrom
    // and AppKit requires that to happen on the main thread. Ask the platform
    // to run the creation on its window thread; every other adapter runs the
    // task directly on the render thread.
    // The old canvas (and any scale save it still held) is released with the
    // surface; the new canvas starts from an identity matrix.
    impl_->frame_scaled = false;
    impl_->platform->RunOnWindowThread(
        [&] { impl_->surface = tgfx::Surface::MakeFrom(impl_->context, impl_->tgfx_window); });
    impl_->surface_width = width;
    impl_->surface_height = height;
  }
  if (impl_->surface == nullptr) {
    return false;
  }
  impl_->canvas = impl_->surface->getCanvas();
  if (impl_->canvas == nullptr) {
    return false;
  }
  // A previous frame always restores its scale in EndFrame. If EndFrame never
  // ran, undo the leftover save before clearing so scale cannot accumulate.
  if (impl_->frame_scaled) {
    impl_->canvas->restoreToCount(impl_->frame_save_count);
    impl_->frame_scaled = false;
  }
  impl_->canvas->clear(ToTgfxColor(clear_color));
  // Paint records, font sizes, and clips are logical DIPs. Scale the canvas
  // once per frame so those logical units map to the physical surface using
  // the window's current DPI scale (1.0, 1.5, 2.0, ...). EndFrame restores the
  // canvas to the state captured here, which also discards any unbalanced
  // save left by a paint pass.
  const float scale = DpiScale();
  if (scale != 1.0F) {
    impl_->frame_save_count = impl_->canvas->getSaveCount();
    (void)impl_->canvas->save();
    impl_->canvas->scale(scale, scale);
    impl_->frame_scaled = true;
  }
  impl_->frame_active = true;
  return true;
}

void NativeWindow::DrawRect(const Rect& rect, Rgba8 color) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->paint.setColor(ToTgfxColor(color));
    impl_->canvas->drawRect(ToTgfxRect(rect), impl_->paint);
  }
}

void NativeWindow::DrawRRect(const Rect& rect, Rgba8 color, float radius) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->paint.setColor(ToTgfxColor(color));
    impl_->canvas->drawRRect(tgfx::RRect::MakeRectXY(ToTgfxRect(rect), radius, radius),
                             impl_->paint);
  }
}

void NativeWindow::DrawTextRun(std::string_view text, const Point& origin, float font_size,
                               Rgba8 color, std::string_view font_path) {
  if (impl_ == nullptr || impl_->canvas == nullptr) {
    return;
  }
  // Reject sizes that cannot be shaped before they reach Tgfx or the cache. The
  // CPU metrics path applies the same bounds and falls back deterministically.
  if (!IsValidFontSize(font_size)) {
    return;
  }
  // Resolve the typeface before checking the default: a valid per-Text path must
  // draw even when the window has no default face. The resolved key, not the
  // requested path, keys the blob cache so a fallback shares the default blobs.
  const auto resolved = impl_->typefaces.Resolve(font_path);
  if (resolved.typeface == nullptr) {
    return;
  }
  impl_->paint.setColor(ToTgfxColor(color));
  auto blob = impl_->text_blobs.GetOrCreate(
      resolved.key, font_size, text,
      [this, typeface = resolved.typeface](std::string_view run,
                                           float size) -> std::shared_ptr<tgfx::TextBlob> {
        // Misses are the only path that needs the scratch string; hits draw the
        // cached TextBlob directly.
        impl_->text_scratch.assign(run);
        const tgfx::Font font(typeface, size);
        return tgfx::TextBlob::MakeFrom(impl_->text_scratch, font);
      });
  if (blob == nullptr) {
    return;
  }
  impl_->canvas->drawTextBlob(std::move(blob), origin.x, origin.y, impl_->paint);
}

void NativeWindow::Save() {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    (void)impl_->canvas->save();
  }
}

void NativeWindow::Restore() {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->canvas->restore();
  }
}

void NativeWindow::ClipRect(const Rect& rect) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->canvas->clipRect(ToTgfxRect(rect));
  }
}

auto NativeWindow::EndFrame() -> BackendStatus {
  if (impl_ == nullptr) {
    return BackendStatus::Failure(BackendErrorCode::kNotReady,
                                  "EndFrame called on an uninitialized native window");
  }
  if (!impl_->frame_active) {
    return BackendStatus::Failure(BackendErrorCode::kNotReady,
                                  "EndFrame called without a successfully begun frame");
  }
  impl_->frame_active = false;
  if (impl_->fake_frame) {
    impl_->fake_frame = false;
    if (impl_->test_platform == nullptr) {
      return BackendStatus::Failure(BackendErrorCode::kNotReady,
                                    "fake backend disappeared before EndFrame");
    }
    const detail::TestFrameResult result = impl_->test_platform->EndFrame();
    if (!result.ok) {
      return BackendStatus::Failure(BackendErrorCode::kSubmitFailed,
                                    result.message.empty()
                                        ? std::string{"fake backend rejected the frame submit"}
                                        : result.message);
    }
    return BackendStatus::Success();
  }
  if (impl_->canvas != nullptr && impl_->frame_scaled) {
    impl_->canvas->restoreToCount(impl_->frame_save_count);
    impl_->frame_scaled = false;
  }
  if (impl_->context == nullptr) {
    return BackendStatus::Failure(BackendErrorCode::kNotReady,
                                  "no GPU context is locked for the frame");
  }
  auto recording = impl_->context->flush();
  if (recording == nullptr) {
    // A begun frame always clears the surface, so an empty flush means replay
    // produced no GPU work: fail closed instead of reporting a submitted frame.
    return BackendStatus::Failure(BackendErrorCode::kReplayFailed,
                                  "frame replay produced no GPU recording to submit");
  }
  impl_->context->submit(std::move(recording));
  // Tgfx::Context::submit() returns void and exposes no submit error, so the
  // native backend can only verify the frame existed and produced a recording
  // here. A backend that observes a native submit failure reports it through
  // this same BackendStatus.
  //
  // Keep the surface and canvas; BeginFrame reuses them until the window size
  // changes. The canvas is cleared at the start of every frame.
  return BackendStatus::Success();
}

auto NativeWindow::Width() const noexcept -> int {
  return impl_ == nullptr || impl_->platform == nullptr ? 0 : impl_->platform->Width();
}

auto NativeWindow::Height() const noexcept -> int {
  return impl_ == nullptr || impl_->platform == nullptr ? 0 : impl_->platform->Height();
}

auto NativeWindow::DpiScale() const noexcept -> float {
  if (impl_ == nullptr || impl_->platform == nullptr) {
    return 1.0F;
  }
  const float scale = impl_->platform->DpiScale();
  return std::isfinite(scale) && scale > 0.0F ? scale : 1.0F;
}

auto NativeWindow::LogicalWidth() const noexcept -> float {
  return static_cast<float>(Width()) / DpiScale();
}

auto NativeWindow::LogicalHeight() const noexcept -> float {
  return static_cast<float>(Height()) / DpiScale();
}

}  // namespace lume
