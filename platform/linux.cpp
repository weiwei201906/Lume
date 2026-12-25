module;

#include <algorithm>
#include <clocale>
#include <cstdint>
#include <functional>
#include <utility>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef __linux__
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#endif

module lume.embedder;

#include "platform.h"

namespace lume::detail {
namespace {

class LinuxWindow final : public PlatformWindow {
 public:
  LinuxWindow() = default;

  ~LinuxWindow() override {
    Close();
  }

  auto Create(int width, int height, std::string_view title) -> bool override {
    display_ = XOpenDisplay(nullptr);
    if (display_ == nullptr) {
      return false;
    }
    const int screen = DefaultScreen(display_);
    width_ = width;
    height_ = height;
    window_ =
        XCreateSimpleWindow(display_, RootWindow(display_, screen), 0, 0,
                            static_cast<unsigned int>(width), static_cast<unsigned int>(height), 0,
                            BlackPixel(display_, screen), WhitePixel(display_, screen));
    if (window_ == 0) {
      return false;
    }
    const std::string title_string{title};
    XStoreName(display_, window_, title_string.c_str());
    XSelectInput(display_, window_,
                 ExposureMask | StructureNotifyMask | PointerMotionMask | ButtonPressMask |
                     ButtonReleaseMask | KeyPressMask | FocusChangeMask);
    wm_delete_ = XInternAtom(display_, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display_, window_, &wm_delete_, 1);
    XMapWindow(display_, window_);
    (void)std::setlocale(LC_ALL, "");
    (void)XSetLocaleModifiers("");
    xim_ = XOpenIM(display_, nullptr, nullptr, nullptr);
    if (xim_ != nullptr) {
      xic_ = XCreateIC(xim_, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow,
                       window_, XNFocusWindow, window_, static_cast<void*>(nullptr));
    }
    XFlush(display_);
    return true;
  }

  auto PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
      -> bool override {
    if (display_ == nullptr || window_ == 0) {
      return false;
    }
    keys_ = &keys;
    while (XPending(display_) > 0) {
      XEvent event{};
      XNextEvent(display_, &event);
      switch (event.type) {
        case ClientMessage:
          if (std::cmp_equal(event.xclient.data.l[0], wm_delete_)) {
            closed_ = true;
          }
          break;
        case DestroyNotify:
          // The window was destroyed outside Close(); forget the XID so the
          // teardown path does not destroy it a second time.
          if (event.xdestroywindow.window == window_) {
            window_ = 0;
          }
          closed_ = true;
          break;
        case MotionNotify:
          Push(events, 2, 0, event.xmotion.x, event.xmotion.y);
          break;
        case ConfigureNotify:
          if (event.xconfigure.window == window_) {
            width_ = event.xconfigure.width;
            height_ = event.xconfigure.height;
          }
          break;
        case ButtonPress:
          Push(events, 0, ButtonFromX11(event.xbutton.button), event.xbutton.x, event.xbutton.y);
          break;
        case ButtonRelease:
          Push(events, 1, ButtonFromX11(event.xbutton.button), event.xbutton.x, event.xbutton.y);
          break;
        case KeyPress:
          PushKey(event.xkey);
          break;
        case FocusIn:
          if (xic_ != nullptr) {
            XSetICFocus(xic_);
          }
          break;
        case FocusOut:
          if (xic_ != nullptr) {
            XUnsetICFocus(xic_);
          }
          break;
        default:
          break;
      }
    }
    keys_ = nullptr;
    return !closed_;
  }

  void Close() override {
    if (xic_ != nullptr) {
      XDestroyIC(xic_);
      xic_ = nullptr;
    }
    if (xim_ != nullptr) {
      XCloseIM(xim_);
      xim_ = nullptr;
    }
    if (display_ != nullptr && window_ != 0) {
      XDestroyWindow(display_, window_);
      window_ = 0;
    }
    if (display_ != nullptr) {
      XCloseDisplay(display_);
      display_ = nullptr;
    }
    closed_ = true;
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    task();
  }

  [[nodiscard]] auto DpiScale() const -> float override {
    return 1.0F;
  }

  [[nodiscard]] auto NativeSurface() const -> PlatformNativeSurface override {
    // X11 Window is an XID (an integer type); the bridge carries it as an
    // opaque handle without dereferencing it.
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    return {NativeSurfaceKind::X11Window, reinterpret_cast<void*>(window_)};
  }

  [[nodiscard]] auto Width() const -> int override {
    return width_;
  }

  [[nodiscard]] auto Height() const -> int override {
    return height_;
  }

 private:
  static auto ButtonFromX11(unsigned int button) -> int {
    switch (button) {
      case Button1:
        return 1;
      case Button2:
        return 3;
      case Button3:
        return 2;
      default:
        return 0;
    }
  }

  static auto DecodeFirst(std::string_view text) -> char32_t {
    if (text.empty()) {
      return 0;
    }
    const auto lead = static_cast<unsigned char>(text[0]);
    if (lead < 0x80) {
      return lead;
    }
    std::size_t length = 1;
    char32_t value = lead & 0x1F;
    if ((lead & 0xE0) == 0xC0) {
      length = 2;
    } else if ((lead & 0xF0) == 0xE0) {
      length = 3;
      value = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
      length = 4;
      value = lead & 0x07;
    } else {
      return 0xFFFD;
    }
    if (text.size() < length) {
      return 0xFFFD;
    }
    for (std::size_t index = 1; index < length; ++index) {
      const auto byte = static_cast<unsigned char>(text[index]);
      if ((byte & 0xC0) != 0x80) {
        return 0xFFFD;
      }
      value = (value << 6) | (byte & 0x3F);
    }
    return value;
  }

  void PushKey(XKeyEvent& event) {
    if (keys_ == nullptr) {
      return;
    }
    char buffer[64] = {};
    KeySym symbol = 0;
    Status status = 0;
    int count = 0;
    if (xic_ != nullptr) {
      count = Xutf8LookupString(xic_, &event, buffer, sizeof(buffer), &symbol, &status);
      count = std::max(count, 0);
    } else {
      count = XLookupString(&event, buffer, sizeof(buffer), &symbol, nullptr);
    }
    if (count > 0) {
      const char32_t character =
          DecodeFirst(std::string_view{buffer, static_cast<std::size_t>(count)});
      if (character >= 32) {
        RawKeyEvent key;
        key.action = 2;
        key.character = character;
        keys_->push_back(key);
        return;
      }
    }

    int modifiers = 0;
    if ((event.state & ShiftMask) != 0) {
      modifiers |= kModifierShift;
    }
    if ((event.state & ControlMask) != 0) {
      modifiers |= kModifierCtrl;
    }
    if ((event.state & Mod1Mask) != 0) {
      modifiers |= kModifierAlt;
    }

    int code = 0;
    switch (symbol) {
      case XK_BackSpace:
        code = 1;
        break;
      case XK_Return:
      case XK_KP_Enter:
        code = 2;
        break;
      case XK_Escape:
        code = 3;
        break;
      case XK_Tab:
        code = 4;
        break;
      case XK_Left:
        code = 5;
        break;
      case XK_Right:
        code = 6;
        break;
      case XK_Up:
        code = 7;
        break;
      case XK_Down:
        code = 8;
        break;
      case XK_Delete:
        code = 9;
        break;
      case XK_a:
      case XK_A:
        // Ctrl+A is a shortcut, not text input; XLookupString reports it as a
        // control character, so map the key symbol as well.
        code = 10;
        break;
      default:
        return;
    }
    RawKeyEvent key;
    key.action = 0;
    key.code = code;
    key.modifiers = modifiers;
    keys_->push_back(key);
  }

  static void Push(std::vector<RawPointerEvent>& events, int action, int button, int x, int y) {
    RawPointerEvent event;
    event.action = action;
    event.button = button;
    event.x = static_cast<float>(x);
    event.y = static_cast<float>(y);
    events.push_back(event);
  }

  Display* display_ = nullptr;
  ::Window window_ = 0;
  XIM xim_ = nullptr;
  XIC xic_ = nullptr;
  Atom wm_delete_ = 0;
  int width_ = 0;
  int height_ = 0;
  bool closed_ = false;
  std::vector<RawKeyEvent>* keys_ = nullptr;
};

}  // namespace

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow> {
  return std::make_unique<LinuxWindow>();
}

// C ABI name shared with the non-module macOS adapter; Google naming does not apply.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" void lume_pump_platform_main_thread() {}

}  // namespace lume::detail
