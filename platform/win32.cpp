module;

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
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

// DPI helpers are resolved dynamically so the adapter still builds against
// older SDK import libraries and degrades to system-DPI behavior on Windows
// versions that predate per-monitor v2. GetDpiForWindow,
// AdjustWindowRectExForDpi, and GetDpiForSystem are all user32 exports from
// Windows 10 1607.
using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
using GetDpiForSystemFn = UINT(WINAPI*)();
using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);

constexpr UINT kDefaultDpi = 96;

auto LoadUser32Proc(const char* name) -> FARPROC {
  return GetProcAddress(GetModuleHandleW(L"user32.dll"), name);
}

auto GetDpiForWindowProc() -> GetDpiForWindowFn {
  static const auto proc = reinterpret_cast<GetDpiForWindowFn>(LoadUser32Proc("GetDpiForWindow"));
  return proc;
}

auto GetDpiForSystemProc() -> GetDpiForSystemFn {
  static const auto proc = reinterpret_cast<GetDpiForSystemFn>(LoadUser32Proc("GetDpiForSystem"));
  return proc;
}

auto AdjustWindowRectExForDpiProc() -> AdjustWindowRectExForDpiFn {
  static const auto proc =
      reinterpret_cast<AdjustWindowRectExForDpiFn>(LoadUser32Proc("AdjustWindowRectExForDpi"));
  return proc;
}

// Best-effort system DPI for sizing a window before its monitor is known.
auto SystemDpi() -> UINT {
  if (const auto get_dpi = GetDpiForSystemProc(); get_dpi != nullptr) {
    const UINT dpi = get_dpi();
    if (dpi != 0) {
      return dpi;
    }
  }
  HDC dc = GetDC(nullptr);
  if (dc != nullptr) {
    const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    (void)ReleaseDC(nullptr, dc);
    if (dpi > 0) {
      return static_cast<UINT>(dpi);
    }
  }
  return kDefaultDpi;
}

// Modifier keys currently held, in the RawKeyEvent bit layout. Platform
// adapters report the key state at the time the event is translated because
// key events do not carry their own modifier payload.
auto HeldModifiers() -> int {
  int modifiers = 0;
  if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
    modifiers |= kModifierShift;
  }
  if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
    modifiers |= kModifierCtrl;
  }
  if ((GetKeyState(VK_MENU) & 0x8000) != 0) {
    modifiers |= kModifierAlt;
  }
  return modifiers;
}

// DPI of the monitor a live window is on. Falls back to the system DPI when the
// per-monitor API is unavailable.
auto DpiForWindow(HWND hwnd) -> UINT {
  if (hwnd != nullptr) {
    if (const auto get_dpi = GetDpiForWindowProc(); get_dpi != nullptr) {
      const UINT dpi = get_dpi(hwnd);
      if (dpi != 0) {
        return dpi;
      }
    }
  }
  return SystemDpi();
}

auto ScaleForDpi(UINT dpi) -> float {
  return static_cast<float>(dpi) / static_cast<float>(kDefaultDpi);
}

// Converts a logical DIP length to physical pixels at `scale`, rounding to the
// nearest pixel and keeping a positive size at least one pixel wide.
auto PhysicalDimension(int logical, float scale) -> int {
  if (logical <= 0) {
    return 0;
  }
  const double scaled = std::floor(static_cast<double>(logical) * static_cast<double>(scale) + 0.5);
  if (scaled < 1.0) {
    return 1;
  }
  if (scaled >= static_cast<double>(std::numeric_limits<int>::max())) {
    return std::numeric_limits<int>::max();
  }
  return static_cast<int>(scaled);
}

auto AdjustWindowRectForDpi(RECT& rect, UINT dpi) -> void {
  if (const auto adjust = AdjustWindowRectExForDpiProc(); adjust != nullptr) {
    (void)adjust(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    return;
  }
  (void)AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
}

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
    if (width <= 0 || height <= 0) {
      return false;
    }
    if (!RegisterWindowClass()) {
      return false;
    }
    // `width` and `height` are logical DIPs. Size the window for the system
    // DPI first; once the HWND exists, the DPI of the monitor it opens on
    // decides the physical client size, and WM_DPICHANGED keeps it in sync.
    UINT dpi = SystemDpi();
    scale_ = ScaleForDpi(dpi);
    const int physical_width = PhysicalDimension(width, scale_);
    const int physical_height = PhysicalDimension(height, scale_);
    width_ = physical_width;
    height_ = physical_height;
    const int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title.data(),
                                                static_cast<int>(title.size()), nullptr, 0);
    std::wstring wide_title(static_cast<std::size_t>(std::max(0, wide_length)), L'\0');
    if (wide_length > 0) {
      (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title.data(),
                                static_cast<int>(title.size()), wide_title.data(), wide_length);
    }
    RECT window_rect{0, 0, physical_width, physical_height};
    AdjustWindowRectForDpi(window_rect, dpi);
    const int window_width = static_cast<int>(window_rect.right - window_rect.left);
    const int window_height = static_cast<int>(window_rect.bottom - window_rect.top);
    hwnd_ = CreateWindowExW(0, L"LumeWindow", wide_title.c_str(), WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, window_width, window_height, nullptr,
                            nullptr, GetModuleHandleW(nullptr), this);
    if (hwnd_ == nullptr) {
      return false;
    }
    // The window can open on a monitor whose DPI differs from the system DPI.
    // Query the live window before showing it and resize the client area to
    // the requested logical size at that DPI.
    dpi = DpiForWindow(hwnd_);
    scale_ = ScaleForDpi(dpi);
    if (!ResizeClientToLogical(width, height, dpi)) {
      Close();
      return false;
    }
    SetWindowTextW(hwnd_, wide_title.c_str());
    EnableDarkTitleBar();
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    // ShowWindow may deliver WM_DPICHANGED if the window opened on another
    // monitor. Refresh so Width/Height and DpiScale always agree.
    scale_ = ScaleForDpi(DpiForWindow(hwnd_));
    RefreshClientSize();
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

  [[nodiscard]] auto DpiScale() const -> float override {
    return scale_;
  }

 private:
  // Sizes the client area to `width` x `height` logical DIPs at `dpi`, keeping
  // the current window position and z-order.
  auto ResizeClientToLogical(int width, int height, UINT dpi) -> bool {
    const float scale = ScaleForDpi(dpi);
    RECT window_rect{0, 0, PhysicalDimension(width, scale), PhysicalDimension(height, scale)};
    AdjustWindowRectForDpi(window_rect, dpi);
    if (SetWindowPos(hwnd_, nullptr, 0, 0, window_rect.right - window_rect.left,
                     window_rect.bottom - window_rect.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) == 0) {
      return false;
    }
    RefreshClientSize();
    return true;
  }

  // Reads the physical client size back from the window so Width()/Height()
  // reflect what the render target will actually be.
  void RefreshClientSize() {
    RECT client{};
    if (GetClientRect(hwnd_, &client) != 0) {
      width_ = static_cast<int>(client.right - client.left);
      height_ = static_cast<int>(client.bottom - client.top);
    }
  }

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
        PushKey(self, static_cast<int>(wparam), 0);
        return 0;
      case WM_KEYUP:
        PushKey(self, static_cast<int>(wparam), 1);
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
        if (self != nullptr) {
          PushIme(self, lparam);
        }
        return 0;
      case WM_IME_STARTCOMPOSITION:
        return 0;
      case WM_IME_ENDCOMPOSITION:
        // The composition ended without (or after) a result string; clear any
        // preedit still shown by the focused field.
        if (self != nullptr && self->keys_ != nullptr) {
          RawKeyEvent key;
          key.action = 3;
          self->keys_->push_back(std::move(key));
        }
        return 0;
      case WM_DPICHANGED: {
        // The window moved to a monitor with a different scale (or Windows
        // changed its DPI). Update the logical->physical factor and adopt the
        // OS-suggested outer rectangle, which preserves the logical size at
        // the new DPI. SetWindowPos delivers WM_SIZE synchronously, so the
        // render thread observes the new physical size on its next poll and
        // publishes a logical viewport resize with the new scale.
        if (self != nullptr) {
          const UINT dpi =
              HIWORD(wparam) != 0 ? static_cast<UINT>(HIWORD(wparam)) : DpiForWindow(hwnd);
          self->scale_ = ScaleForDpi(dpi);
        }
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        if (suggested != nullptr) {
          (void)SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
          if (self != nullptr) {
            self->RefreshClientSize();
          }
        }
        return 0;
      }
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

  static auto ReadImeString(Win32Window* self, DWORD kind) -> std::string {
    HIMC context = ImmGetContext(self->hwnd_);
    if (context == nullptr) {
      return {};
    }
    std::string utf8;
    const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
    if (bytes > 0) {
      std::wstring text(static_cast<std::size_t>(bytes) / sizeof(wchar_t), L'\0');
      const LONG copied =
          ImmGetCompositionStringW(context, kind, text.data(), static_cast<DWORD>(bytes));
      if (copied > 0) {
        text.resize(static_cast<std::size_t>(copied) / sizeof(wchar_t));
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                             nullptr, 0, nullptr, nullptr);
        if (size > 0) {
          utf8.assign(static_cast<std::size_t>(size), '\0');
          const int written =
              WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                  utf8.data(), size, nullptr, nullptr);
          if (written > 0) {
            utf8.resize(static_cast<std::size_t>(written));
          } else {
            utf8.clear();
          }
        }
      }
    }
    (void)ImmReleaseContext(self->hwnd_, context);
    return utf8;
  }

  // Translates WM_IME_COMPOSITION into key events: a commit (action 4) carrying
  // the final result string, then a preedit update (action 3) carrying the
  // remaining composition string when both are present. The field renders the
  // preedit inline and inserts committed text at the caret.
  static void PushIme(Win32Window* self, LPARAM lparam) {
    if (self == nullptr || self->keys_ == nullptr) {
      return;
    }
    if ((lparam & GCS_RESULTSTR) != 0) {
      RawKeyEvent key;
      key.action = 4;
      key.text = ReadImeString(self, GCS_RESULTSTR);
      if (!key.text.empty()) {
        self->keys_->push_back(std::move(key));
      }
    }
    if ((lparam & GCS_COMPSTR) != 0) {
      RawKeyEvent key;
      key.action = 3;
      key.text = ReadImeString(self, GCS_COMPSTR);
      self->keys_->push_back(std::move(key));
    }
  }

  static void PushKey(Win32Window* self, int virtual_key, int action) {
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
      case 'A':  // VK_A: virtual-key codes for letters are their ASCII uppercase.
        code = 10;
        break;
      default:
        return;
    }
    RawKeyEvent key;
    key.action = action;
    key.code = code;
    key.modifiers = HeldModifiers();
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
  // Physical client size and physical pixels per logical DIP. Both are updated
  // by the window procedure on the render thread, which is also the only
  // thread that reads them through Width()/Height()/DpiScale().
  int width_ = 0;
  int height_ = 0;
  float scale_ = 1.0F;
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
