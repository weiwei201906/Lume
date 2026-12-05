module;

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glog/logging.h>

#include "tgfx/core/Canvas.h"  // NOLINT(misc-header-include-cycle)
#include "tgfx/core/Color.h"
#include "tgfx/core/Font.h"
#include "tgfx/core/Paint.h"
#include "tgfx/core/RRect.h"
#include "tgfx/core/Rect.h"
#include "tgfx/core/Surface.h"
#include "tgfx/core/Typeface.h"
#include "tgfx/gpu/Context.h"
#include "tgfx/gpu/Window.h"

module lume.embedder;

import lume.config;
import lume.core;

#include "platform.h"

namespace lume {
namespace {

struct StringHash {
  using is_transparent = void;  // NOLINT(readability-identifier-naming)

  auto operator()(std::string_view value) const noexcept -> std::size_t {
    return std::hash<std::string_view>{}(value);
  }

  auto operator()(const std::string& value) const noexcept -> std::size_t {
    return (*this)(std::string_view{value});
  }
};

struct StringEqual {
  using is_transparent = void;  // NOLINT(readability-identifier-naming)

  auto operator()(std::string_view left, std::string_view right) const noexcept -> bool {
    return left == right;
  }
};

using TextCache = std::unordered_map<std::string, std::string, StringHash, StringEqual>;

auto ToByte(float value) -> std::uint8_t {
  const float clamped = std::clamp(value, 0.0F, 1.0F);
  return static_cast<std::uint8_t>(std::lround((clamped * 255.0F)));
}

auto ToTgfxColor(const Color& color) -> tgfx::Color {
  return tgfx::Color::FromRGBA(ToByte(color.red), ToByte(color.green), ToByte(color.blue),
                               ToByte(color.alpha));
}

auto ToTgfxRect(const Rect& rect) -> tgfx::Rect {
  return tgfx::Rect::MakeXYWH(rect.left, rect.top, rect.Width(), rect.Height());
}

auto LoadTypeface(const std::string& requested_path) -> std::shared_ptr<tgfx::Typeface> {
  if (!requested_path.empty()) {
    if (auto typeface = tgfx::Typeface::MakeFromPath(requested_path)) {
      return typeface;
    }
  }
  for (const std::string_view candidate : kDefaultFontCandidates) {
    if (auto typeface = tgfx::Typeface::MakeFromPath(std::string{candidate})) {
      return typeface;
    }
  }
  return nullptr;
}

}  // namespace

struct NativeWindow::Impl {
  std::unique_ptr<detail::PlatformWindow> platform;
  std::shared_ptr<tgfx::Window> tgfx_window;
  std::shared_ptr<tgfx::Device> device;
  tgfx::Context* context = nullptr;
  std::shared_ptr<tgfx::Surface> surface;
  tgfx::Canvas* canvas = nullptr;
  std::shared_ptr<tgfx::Typeface> typeface;
  TextCache text_cache;
  tgfx::Paint paint;
  int surface_width = 0;
  int surface_height = 0;
};

NativeWindow::NativeWindow() : impl_(std::make_unique<Impl>()) {}

NativeWindow::~NativeWindow() {
  Close();
}

auto NativeWindow::Create(int width, int height, std::string_view title, std::string_view font_path)
    -> bool {
  impl_->platform = detail::CreatePlatformWindow();
  if (impl_->platform == nullptr || !impl_->platform->Create(width, height, title)) {
    LOG(ERROR) << "platform window creation failed";
    return false;
  }

  impl_->tgfx_window = impl_->platform->CreateTgfxWindow();
  if (impl_->tgfx_window == nullptr) {
    LOG(ERROR) << "tgfx could not create a window for the native handle";
    return false;
  }
  impl_->device = impl_->tgfx_window->getDevice();
  if (impl_->device == nullptr) {
    LOG(ERROR) << "tgfx window returned no device";
    return false;
  }
  impl_->context = impl_->device->lockContext();
  if (impl_->context == nullptr) {
    LOG(ERROR) << "tgfx device could not lock a rendering context";
    return false;
  }
  impl_->typeface = LoadTypeface(std::string{font_path});
  return true;
}

auto NativeWindow::PollEvents(std::vector<PointerEvent>& events, std::vector<KeyEvent>& keys)
    -> bool {
  if (impl_ == nullptr || impl_->platform == nullptr) {
    return false;
  }
  std::vector<detail::RawPointerEvent> raw_events;
  std::vector<detail::RawKeyEvent> raw_keys;
  raw_events.reserve(32);
  raw_keys.reserve(16);
  const bool alive = impl_->platform->PollEvents(raw_events, raw_keys);
  events.clear();
  keys.clear();
  for (const detail::RawPointerEvent& raw : raw_events) {
    PointerEvent event;
    event.action = static_cast<PointerAction>(raw.action);
    event.button = static_cast<PointerButton>(raw.button);
    event.x = raw.x;
    event.y = raw.y;
    events.push_back(event);
  }
  for (const detail::RawKeyEvent& raw : raw_keys) {
    KeyEvent event;
    event.action = static_cast<KeyAction>(raw.action);
    event.code = static_cast<KeyCode>(raw.code);
    event.character = raw.character;
    keys.push_back(event);
  }
  return alive;
}

void NativeWindow::PumpMainThread() {
  detail::PumpPlatformMainThread();
}

void NativeWindow::Close() {
  if (impl_ == nullptr) {
    return;
  }
  if (impl_->platform != nullptr) {
    impl_->platform->Close();
  }
  impl_->canvas = nullptr;
  impl_->surface.reset();
  // The context must be unlocked before the device is released; Tgfx keeps a
  // raw context pointer on the window while the surface is alive.
  impl_->context = nullptr;
  if (impl_->device != nullptr) {
    impl_->device->unlock();
  }
  impl_->device.reset();
  impl_->tgfx_window.reset();
  impl_->platform.reset();
}

auto NativeWindow::BeginFrame(const Color& clear_color) -> bool {
  if (impl_ == nullptr || impl_->context == nullptr || impl_->tgfx_window == nullptr) {
    return false;
  }
  const int width = Width();
  const int height = Height();
  if (impl_->surface == nullptr || width != impl_->surface_width ||
      height != impl_->surface_height) {
    impl_->surface = tgfx::Surface::MakeFrom(impl_->context, impl_->tgfx_window);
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
  impl_->canvas->clear(ToTgfxColor(clear_color));
  return true;
}

void NativeWindow::DrawRect(const Rect& rect, const Color& color) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->paint.setColor(ToTgfxColor(color));
    impl_->canvas->drawRect(ToTgfxRect(rect), impl_->paint);
  }
}

void NativeWindow::DrawRRect(const Rect& rect, const Color& color, float radius) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->paint.setColor(ToTgfxColor(color));
    impl_->canvas->drawRRect(tgfx::RRect::MakeRectXY(ToTgfxRect(rect), radius, radius),
                             impl_->paint);
  }
}

void NativeWindow::DrawTextRun(std::string_view text, const Point& origin, float font_size,
                               const Color& color) {
  if (impl_ == nullptr || impl_->canvas == nullptr || impl_->typeface == nullptr) {
    return;
  }
  impl_->paint.setColor(ToTgfxColor(color));
  const tgfx::Font font(impl_->typeface, font_size);
  auto cached = impl_->text_cache.find(text);
  if (cached == impl_->text_cache.end()) {
    if (impl_->text_cache.size() >= 1024) {
      impl_->text_cache.clear();
    }
    std::string key{text};
    std::string value{text};
    cached = impl_->text_cache.emplace(std::move(key), std::move(value)).first;
  }
  impl_->canvas->drawSimpleText(cached->second, origin.x, origin.y, font, impl_->paint);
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

void NativeWindow::EndFrame() {
  if (impl_ == nullptr || impl_->context == nullptr) {
    return;
  }
  auto recording = impl_->context->flush();
  if (recording != nullptr) {
    impl_->context->submit(std::move(recording));
  }
  // Keep the surface and canvas; BeginFrame reuses them until the window size
  // changes. The canvas is cleared at the start of every frame.
}

auto NativeWindow::Width() const noexcept -> int {
  return impl_ == nullptr || impl_->platform == nullptr ? 0 : impl_->platform->Width();
}

auto NativeWindow::Height() const noexcept -> int {
  return impl_ == nullptr || impl_->platform == nullptr ? 0 : impl_->platform->Height();
}

}  // namespace lume
