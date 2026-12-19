module;

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <imm.h>
#include <windowsx.h>
#endif

#if defined(LUME_BACKEND_VULKAN)
#include "tgfx/gpu/vulkan/VulkanDevice.h"
#include "tgfx/gpu/vulkan/VulkanWindow.h"
#elifdef LUME_BACKEND_D3D12
#include "tgfx/gpu/d3d12/D3D12Device.h"
#include "tgfx/gpu/d3d12/D3D12Window.h"
#else
#include "tgfx/gpu/opengl/wgl/WGLWindow.h"
#endif

module lume.embedder;

#include "platform.h"

namespace lume::detail {
namespace {

class Win32Window final : public PlatformWindow {
 public:
  Win32Window() = default;

  ~Win32Window() override {
    Close();
  }

  auto Create(int width, int height, std::string_view title) -> bool override {
    using SetDpiAwareness = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    const auto set_dpi_awareness = reinterpret_cast<SetDpiAwareness>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
    if (set_dpi_awareness != nullptr) {
      (void)set_dpi_awareness(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    } else {
      SetProcessDPIAware();
    }
    if (!RegisterWindowClass()) {
      return false;
    }
    width_ = width;
    height_ = height;
    const int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title.data(),
                                                static_cast<int>(title.size()), nullptr, 0);
    std::wstring wide_title(static_cast<std::size_t>(std::max(0, wide_length)), L'\0');
    if (wide_length > 0) {
      (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title.data(),
                                static_cast<int>(title.size()), wide_title.data(), wide_length);
    }
    RECT window_rect{0, 0, width, height};
    AdjustWindowRect(&window_rect, WS_OVERLAPPEDWINDOW, FALSE);
    const int window_width = static_cast<int>(window_rect.right - window_rect.left);
    const int window_height = static_cast<int>(window_rect.bottom - window_rect.top);
    hwnd_ = CreateWindowExW(0, L"LumeWindow", wide_title.c_str(), WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, window_width, window_height, nullptr,
                            nullptr, GetModuleHandleW(nullptr), this);
    if (hwnd_ == nullptr) {
      return false;
    }
    SetWindowTextW(hwnd_, wide_title.c_str());
    EnableDarkTitleBar();
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    return true;
  }

  auto PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
      -> bool override {
    if (hwnd_ == nullptr) {
      return false;
    }
    events_ = &events;
    keys_ = &keys;
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
      if (message.message == WM_QUIT) {
        closed_ = true;
        break;
      }
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    events_ = nullptr;
    keys_ = nullptr;
    return !closed_ && IsWindow(hwnd_) != 0;
  }

  void Close() override {
    closed_ = true;
    if (hwnd_ != nullptr) {
      // Clear the handle before DestroyWindow so re-entrant messages or a
      // second Close cannot act on a stale HWND.
      const HWND window = hwnd_;
      hwnd_ = nullptr;
      DestroyWindow(window);
    }
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    task();
  }

  auto CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> override {
#if defined(LUME_BACKEND_VULKAN)
    vulkan_device_ = tgfx::VulkanDevice::Make();
    if (vulkan_device_ == nullptr) {
      return nullptr;
    }
    return tgfx::VulkanWindow::MakeFrom(hwnd_, vulkan_device_);
#elifdef LUME_BACKEND_D3D12
    d3d12_device_ = tgfx::D3D12Device::Make();
    if (d3d12_device_ == nullptr) {
      return nullptr;
    }
    return tgfx::D3D12Window::MakeForHwnd(hwnd_, d3d12_device_);
#else
    return tgfx::WGLWindow::MakeFrom(hwnd_);
#endif
  }

  [[nodiscard]] auto Width() const -> int override {
    return width_;
  }

  [[nodiscard]] auto Height() const -> int override {
    return height_;
  }

 private:
  static auto CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
      -> LRESULT {
    auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (message) {
      case WM_NCCREATE: {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<Win32Window*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self != nullptr) {
          self->hwnd_ = hwnd;
        }
        return TRUE;
      }
      case WM_CLOSE:
        // Defer destruction until NativeWindow::Close has released the Tgfx
        // surface and device that reference this HWND. PollEvents reports the
        // closed state, so the render thread tears down in the required order
        // and only then calls Close(), which destroys the window.
        if (self != nullptr) {
          self->closed_ = true;
        }
        return 0;
      case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
      case WM_MOUSEMOVE:
        Push(self, 2, 0, lparam);
        return 0;
      case WM_KEYDOWN:
        PushKey(self, static_cast<int>(wparam));
        return 0;
      case WM_CHAR:
        if (self != nullptr && self->keys_ != nullptr && wparam >= 32 && wparam <= 0x10FFFF &&
            !(wparam >= 0xD800 && wparam <= 0xDFFF)) {
          RawKeyEvent key;
          key.action = 2;
          key.character = static_cast<char32_t>(wparam);
          self->keys_->push_back(key);
        }
        return 0;
      case WM_IME_COMPOSITION:
        if (self != nullptr && (lparam & GCS_RESULTSTR) != 0) {
          PushIme(self);
        }
        return 0;
      case WM_IME_STARTCOMPOSITION:
      case WM_IME_ENDCOMPOSITION:
        return 0;
      case WM_SIZE:
        if (self != nullptr) {
          self->width_ = LOWORD(lparam);
          self->height_ = HIWORD(lparam);
        }
        return 0;
      case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        Push(self, 0, 1, lparam);
        return 0;
      case WM_LBUTTONUP:
        ReleaseCapture();
        Push(self, 1, 1, lparam);
        return 0;
      case WM_RBUTTONDOWN:
        Push(self, 0, 2, lparam);
        return 0;
      case WM_RBUTTONUP:
        Push(self, 1, 2, lparam);
        return 0;
      case WM_ERASEBKGND:
        return 1;
      default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  static void Push(Win32Window* self, int action, int button, LPARAM lparam) {
    if (self == nullptr || self->events_ == nullptr) {
      return;
    }
    RawPointerEvent event;
    event.action = action;
    event.button = button;
    event.x = static_cast<float>(GET_X_LPARAM(lparam));
    event.y = static_cast<float>(GET_Y_LPARAM(lparam));
    self->events_->push_back(event);
  }

  static void PushIme(Win32Window* self) {
    if (self == nullptr || self->keys_ == nullptr) {
      return;
    }
    HIMC context = ImmGetContext(self->hwnd_);
    if (context == nullptr) {
      return;
    }
    const LONG bytes = ImmGetCompositionStringW(context, GCS_RESULTSTR, nullptr, 0);
    if (bytes > 0) {
      std::wstring text(static_cast<std::size_t>(bytes) / sizeof(wchar_t), L'\0');
      const LONG copied =
          ImmGetCompositionStringW(context, GCS_RESULTSTR, text.data(), static_cast<DWORD>(bytes));
      if (copied > 0) {
        text.resize(static_cast<std::size_t>(copied) / sizeof(wchar_t));
        auto high = static_cast<char32_t>(0);
        for (const wchar_t unit : text) {
          const auto value = static_cast<std::uint32_t>(unit);
          if (value >= 0xD800 && value <= 0xDBFF) {
            high = static_cast<char32_t>(value);
            continue;
          }
          auto character = static_cast<char32_t>(value);
          if (high != 0 && value >= 0xDC00 && value <= 0xDFFF) {
            character = 0x10000 + ((high - 0xD800) << 10) + (static_cast<char32_t>(value) - 0xDC00);
          }
          high = 0;
          RawKeyEvent key;
          key.action = 2;
          key.character = character;
          self->keys_->push_back(key);
        }
      }
    }
    (void)ImmReleaseContext(self->hwnd_, context);
  }

  static void PushKey(Win32Window* self, int virtual_key) {
    if (self == nullptr || self->keys_ == nullptr) {
      return;
    }
    int code = 0;
    switch (virtual_key) {
      case VK_BACK:
        code = 1;
        break;
      case VK_RETURN:
        code = 2;
        break;
      case VK_ESCAPE:
        code = 3;
        break;
      case VK_TAB:
        code = 4;
        break;
      case VK_LEFT:
        code = 5;
        break;
      case VK_RIGHT:
        code = 6;
        break;
      case VK_UP:
        code = 7;
        break;
      case VK_DOWN:
        code = 8;
        break;
      case VK_DELETE:
        code = 9;
        break;
      default:
        return;
    }
    RawKeyEvent key;
    key.action = 0;
    key.code = code;
    self->keys_->push_back(key);
  }

  void EnableDarkTitleBar() {
    BOOL dark = TRUE;
    // Attribute 20 is Windows 10 2004+; 19 is the older Windows 10 value.
    if (FAILED(DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark)))) {
      (void)DwmSetWindowAttribute(hwnd_, 19, &dark, sizeof(dark));
    }
    // Windows 11 color attributes; the calls fail harmlessly on Windows 10.
    const COLORREF caption = RGB(16, 18, 24);
    const COLORREF border = RGB(38, 42, 52);
    const COLORREF text = RGB(240, 243, 248);
    (void)DwmSetWindowAttribute(hwnd_, 35, &caption, sizeof(caption));
    (void)DwmSetWindowAttribute(hwnd_, 34, &border, sizeof(border));
    (void)DwmSetWindowAttribute(hwnd_, 36, &text, sizeof(text));
  }

  static auto RegisterWindowClass() -> bool {
    static const bool registered = [] {
      WNDCLASSEXW window_class{};
      window_class.cbSize = sizeof(WNDCLASSEXW);
      window_class.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
      window_class.lpfnWndProc = WindowProc;
      window_class.hInstance = GetModuleHandleW(nullptr);
      window_class.hCursor = LoadCursorA(nullptr, IDC_ARROW);
      window_class.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
      window_class.hIconSm = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
      window_class.hbrBackground = CreateSolidBrush(RGB(16, 18, 24));
      window_class.lpszClassName = L"LumeWindow";
      return RegisterClassExW(&window_class) != 0;
    }();
    return registered;
  }

  HWND hwnd_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  bool closed_ = false;
  std::vector<RawPointerEvent>* events_ = nullptr;
  std::vector<RawKeyEvent>* keys_ = nullptr;
#if defined(LUME_BACKEND_VULKAN)
  std::shared_ptr<tgfx::VulkanDevice> vulkan_device_;
#elifdef LUME_BACKEND_D3D12
  std::shared_ptr<tgfx::D3D12Device> d3d12_device_;
#endif
};

}  // namespace

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow> {
  return std::make_unique<Win32Window>();
}

void PumpPlatformMainThread() {}

}  // namespace lume::detail
