module;

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef __linux__
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#endif

#include "tgfx/gpu/opengl/egl/EGLWindow.h"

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
                     ButtonReleaseMask | KeyPressMask);
    wm_delete_ = XInternAtom(display_, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display_, window_, &wm_delete_, 1);
    XMapWindow(display_, window_);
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
          if (static_cast<Atom>(event.xclient.data.l[0]) == wm_delete_) {
            closed_ = true;
          }
          break;
        case DestroyNotify:
          closed_ = true;
          break;
        case MotionNotify:
          Push(events, 2, 0, event.xmotion.x, event.xmotion.y);
          break;
        case ConfigureNotify:
          width_ = event.xconfigure.width;
          height_ = event.xconfigure.height;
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
        default:
          break;
      }
    }
    keys_ = nullptr;
    return !closed_;
  }

  void Close() override {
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

  auto CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> override {
    return tgfx::EGLWindow::MakeFrom(static_cast<EGLNativeWindowType>(window_));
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

  void PushKey(XKeyEvent& event) {
    if (keys_ == nullptr) {
      return;
    }
    char buffer[8] = {};
    KeySym symbol = 0;
    const int count = XLookupString(&event, buffer, sizeof(buffer), &symbol, nullptr);
    if (count > 0 && static_cast<unsigned char>(buffer[0]) >= 32) {
      RawKeyEvent key;
      key.action = 2;
      key.character = static_cast<char32_t>(static_cast<unsigned char>(buffer[0]));
      keys_->push_back(key);
      return;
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
      default:
        return;
    }
    RawKeyEvent key;
    key.action = 0;
    key.code = code;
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

}  // namespace lume::detail
