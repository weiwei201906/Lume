module;

#include <algorithm>
#include <cstdint>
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

#include "tgfx/core/Canvas.h"
#include "tgfx/core/Color.h"
#include "tgfx/core/Font.h"
#include "tgfx/core/Paint.h"
#include "tgfx/core/RRect.h"
#include "tgfx/core/Rect.h"
#include "tgfx/core/Surface.h"
#include "tgfx/core/Typeface.h"
#include "tgfx/gpu/Context.h"
#include "tgfx/gpu/Window.h"
#ifdef _WIN32
#include "tgfx/gpu/opengl/wgl/WGLWindow.h"
#endif

module lume.embedder;

import lume.core;

namespace lume {

#ifdef _WIN32
namespace {

auto ToByte(float value) -> std::uint8_t {
  const float clamped = std::clamp(value, 0.0F, 1.0F);
  return static_cast<std::uint8_t>(clamped * 255.0F + 0.5F);
}

auto ToTgfxColor(const Color& color) -> tgfx::Color {
  return tgfx::Color::FromRGBA(ToByte(color.red), ToByte(color.green), ToByte(color.blue),
                               ToByte(color.alpha));
}

auto ToTgfxRect(const Rect& rect) -> tgfx::Rect {
  return tgfx::Rect::MakeXYWH(rect.left, rect.top, rect.Width(), rect.Height());
}

auto EventX(LPARAM lparam) -> float {
  return static_cast<float>(static_cast<std::int16_t>(LOWORD(lparam)));
}

auto EventY(LPARAM lparam) -> float {
  return static_cast<float>(static_cast<std::int16_t>(HIWORD(lparam)));
}

struct WindowState {
  HWND hwnd = nullptr;
  std::shared_ptr<tgfx::WGLWindow> tgfx_window;
  std::shared_ptr<tgfx::Device> device;
  tgfx::Context* context = nullptr;
  std::shared_ptr<tgfx::Surface> surface;
  tgfx::Canvas* canvas = nullptr;
  std::shared_ptr<tgfx::Typeface> typeface;
  std::vector<PointerEvent>* input_events = nullptr;
  bool closed = false;

  static auto LoadTypeface(const std::string& requested_path) -> std::shared_ptr<tgfx::Typeface> {
    if (!requested_path.empty()) {
      if (auto typeface = tgfx::Typeface::MakeFromPath(requested_path)) {
        return typeface;
      }
    }
    const char* candidates[] = {
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf",
        "C:/Windows/Fonts/tahoma.ttf",
    };
    for (const char* candidate : candidates) {
      if (auto typeface = tgfx::Typeface::MakeFromPath(candidate)) {
        return typeface;
      }
    }
    return nullptr;
  }
};

void PushPointer(WindowState* state, PointerAction action, PointerButton button, LPARAM lparam) {
  if (state == nullptr || state->input_events == nullptr) {
    return;
  }
  PointerEvent event;
  event.action = action;
  event.button = button;
  event.x = EventX(lparam);
  event.y = EventY(lparam);
  state->input_events->push_back(event);
}

auto CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) -> LRESULT {
  auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

  switch (message) {
    case WM_NCCREATE: {
      auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
      state = static_cast<WindowState*>(create->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
      if (state != nullptr) {
        state->hwnd = hwnd;
      }
      return TRUE;
    }
    case WM_CLOSE:
      if (state != nullptr) {
        state->closed = true;
      }
      DestroyWindow(hwnd);
      return 0;
    case WM_MOUSEMOVE:
      PushPointer(state, PointerAction::kMove, PointerButton::kNone, lparam);
      return 0;
    case WM_LBUTTONDOWN:
      SetCapture(hwnd);
      PushPointer(state, PointerAction::kDown, PointerButton::kLeft, lparam);
      return 0;
    case WM_LBUTTONUP:
      ReleaseCapture();
      PushPointer(state, PointerAction::kUp, PointerButton::kLeft, lparam);
      return 0;
    case WM_RBUTTONDOWN:
      PushPointer(state, PointerAction::kDown, PointerButton::kRight, lparam);
      return 0;
    case WM_RBUTTONUP:
      PushPointer(state, PointerAction::kUp, PointerButton::kRight, lparam);
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    case WM_ERASEBKGND:
      return 1;
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

auto RegisterWindowClass() -> bool {
  static const bool registered = [] {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(WNDCLASSEXW);
    window_class.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = WindowProc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    window_class.lpszClassName = L"LumeWindow";
    return RegisterClassExW(&window_class) != 0;
  }();
  return registered;
}

}  // namespace
#endif

struct NativeWindow::Impl {
#ifdef _WIN32
  WindowState state;
#endif
};

NativeWindow::NativeWindow() : impl_(std::make_unique<Impl>()) {}

NativeWindow::~NativeWindow() {
#ifdef _WIN32
  if (impl_ != nullptr && impl_->state.hwnd != nullptr) {
    DestroyWindow(impl_->state.hwnd);
    impl_->state.hwnd = nullptr;
  }
#endif
}

void NativeWindow::Close() {
#ifdef _WIN32
  if (impl_ != nullptr && impl_->state.hwnd != nullptr) {
    DestroyWindow(impl_->state.hwnd);
    impl_->state.hwnd = nullptr;
    impl_->state.closed = true;
    impl_->state.canvas = nullptr;
    impl_->state.surface.reset();
    impl_->state.context = nullptr;
    if (impl_->state.device != nullptr) {
      impl_->state.device->unlock();
    }
    impl_->state.device.reset();
    impl_->state.tgfx_window.reset();
  }
#endif
}

auto NativeWindow::Create(int width, int height, std::string_view title, std::string_view font_path)
    -> bool {
#ifdef _WIN32
  SetProcessDPIAware();
  if (!RegisterWindowClass()) {
    LOG(ERROR) << "could not register the Lume window class";
    return false;
  }

  const std::wstring wide_title(title.begin(), title.end());
  impl_->state.hwnd = CreateWindowExW(0, L"LumeWindow", wide_title.c_str(), WS_OVERLAPPEDWINDOW,
                                      CW_USEDEFAULT, CW_USEDEFAULT, width, height, nullptr, nullptr,
                                      GetModuleHandleW(nullptr), &impl_->state);
  if (impl_->state.hwnd == nullptr) {
    LOG(ERROR) << "CreateWindowExW failed";
    return false;
  }

  ShowWindow(impl_->state.hwnd, SW_SHOW);
  UpdateWindow(impl_->state.hwnd);

  impl_->state.tgfx_window = tgfx::WGLWindow::MakeFrom(impl_->state.hwnd);
  if (impl_->state.tgfx_window == nullptr) {
    LOG(ERROR) << "tgfx WGLWindow::MakeFrom(HWND) failed";
    return false;
  }
  impl_->state.device = impl_->state.tgfx_window->getDevice();
  if (impl_->state.device == nullptr) {
    LOG(ERROR) << "tgfx WGL window returned no device";
    return false;
  }
  impl_->state.context = impl_->state.device->lockContext();
  if (impl_->state.context == nullptr) {
    LOG(ERROR) << "tgfx device could not lock a rendering context";
    return false;
  }
  impl_->state.typeface = WindowState::LoadTypeface(std::string{font_path});
  return true;
#else
  (void)width;
  (void)height;
  (void)title;
  (void)font_path;
  return false;
#endif
}

auto NativeWindow::PollEvents(std::vector<PointerEvent>& events) -> bool {
#ifdef _WIN32
  events.clear();
  if (impl_ == nullptr || impl_->state.hwnd == nullptr) {
    return false;
  }
  impl_->state.input_events = &events;
  MSG message{};
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
    if (message.message == WM_QUIT) {
      impl_->state.closed = true;
      break;
    }
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  impl_->state.input_events = nullptr;
  return !impl_->state.closed && IsWindow(impl_->state.hwnd) != 0;
#else
  events.clear();
  return false;
#endif
}

auto NativeWindow::BeginFrame(const Color& clear_color) -> bool {
#ifdef _WIN32
  if (impl_ == nullptr || impl_->state.context == nullptr || impl_->state.tgfx_window == nullptr) {
    return false;
  }
  impl_->state.surface = tgfx::Surface::MakeFrom(impl_->state.context, impl_->state.tgfx_window);
  if (impl_->state.surface == nullptr) {
    return false;
  }
  impl_->state.canvas = impl_->state.surface->getCanvas();
  if (impl_->state.canvas == nullptr) {
    return false;
  }
  impl_->state.canvas->clear(ToTgfxColor(clear_color));
  return true;
#else
  (void)clear_color;
  return false;
#endif
}

void NativeWindow::DrawRect(const Rect& rect, const Color& color) {
#ifdef _WIN32
  if (impl_ != nullptr && impl_->state.canvas != nullptr) {
    tgfx::Paint paint;
    paint.setColor(ToTgfxColor(color));
    impl_->state.canvas->drawRect(ToTgfxRect(rect), paint);
  }
#else
  (void)rect;
  (void)color;
#endif
}

void NativeWindow::DrawRRect(const Rect& rect, const Color& color, float radius) {
#ifdef _WIN32
  if (impl_ != nullptr && impl_->state.canvas != nullptr) {
    tgfx::Paint paint;
    paint.setColor(ToTgfxColor(color));
    impl_->state.canvas->drawRRect(tgfx::RRect::MakeRectXY(ToTgfxRect(rect), radius, radius),
                                   paint);
  }
#else
  (void)rect;
  (void)color;
  (void)radius;
#endif
}

void NativeWindow::DrawTextRun(std::string_view text, const Point& origin, float font_size,
                               const Color& color) {
#ifdef _WIN32
  if (impl_ == nullptr || impl_->state.canvas == nullptr || impl_->state.typeface == nullptr) {
    return;
  }
  tgfx::Paint paint;
  paint.setColor(ToTgfxColor(color));
  const tgfx::Font font(impl_->state.typeface, font_size);
  impl_->state.canvas->drawSimpleText(std::string{text}, origin.x, origin.y, font, paint);
#else
  (void)text;
  (void)origin;
  (void)font_size;
  (void)color;
#endif
}

void NativeWindow::EndFrame() {
#ifdef _WIN32
  if (impl_ == nullptr || impl_->state.context == nullptr) {
    return;
  }
  auto recording = impl_->state.context->flush();
  if (recording != nullptr) {
    impl_->state.context->submit(std::move(recording));
  }
  impl_->state.canvas = nullptr;
  impl_->state.surface.reset();
#endif
}

}  // namespace lume
