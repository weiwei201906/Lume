// platform/macos.mm: native macOS window adapter for the Lume embedder.
//
// This Objective-C++ translation unit owns every Cocoa call. It creates an
// NSWindow with a custom NSView that Tgfx presents into: the CGL OpenGL path by
// default, or a CAMetalLayer-backed view when LUME_BACKEND_METAL is defined.
//
// Threading: AppKit requires the main thread for windows, views, event
// dispatch, and teardown, while Lume's embedder creates, polls, and closes the
// platform window on its render thread. Every Cocoa entry point below checks
// the calling thread and marshals to the main queue. Window and Tgfx window
// creation run on the main thread, and surface creation (which creates the CGL
// or Metal render target) is routed through PlatformWindow::RunOnWindowThread
// so it runs there as well. Threads other than the main thread block with
// dispatch_sync, so the main thread must keep pumping the main queue while it
// waits: Application::Run, RenderThread::Start, and the RenderThread join loop
// do that through NativeWindow::PumpMainThread.
//
// Ownership: this file is normally compiled without ARC, matching Tgfx's
// Objective-C++ sources. Cocoa pointers are stored as __unsafe_unretained and
// the adapter owns exactly one explicit reference to each object; the helpers
// below implement that ownership for both ARC and manual reference counting.
//
// Build integration: build.mcpp compiles this file as a non-module
// Objective-C++ TU and platform/macos_bridge.cpp provides the module-level
// CreatePlatformWindow() bridge. CGL/OpenGL is the default backend; Metal is an
// explicit opt-in.

#if defined(__APPLE__)

#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <glog/logging.h>

#include <Cocoa/Cocoa.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>

#if defined(LUME_BACKEND_METAL)
#include <Metal/Metal.h>
#include <QuartzCore/QuartzCore.h>

#include "tgfx/gpu/metal/MetalWindow.h"
#else
// Any non-Metal Apple build falls back to CGL, matching the upstream Tgfx
// macOS sample in thirdparty/tgfx/mac/opengl.
#include "tgfx/gpu/opengl/cgl/CGLWindow.h"
#endif

#include "platform.h"

#if __has_feature(objc_arc)
#define LUME_MACOS_ARC 1
#endif

// The window's content view. It forwards pointer and key events to MacWindow and
// reports geometry changes. The view is flipped so pointer coordinates match the
// top-left origin used by the Win32 and X11 adapters.
@interface LumeNativeView : NSView
- (void)setOwnerPointer:(void*)owner;
@end

// One delegate serves as both the window delegate (close button and window
// lifetime) and the application delegate (Cocoa termination), so that either
// path becomes a platform close for the embedder.
@interface LumeWindowDelegate : NSObject <NSWindowDelegate, NSApplicationDelegate>
- (instancetype)initWithOwner:(void*)owner;
@end

namespace lume::detail {
namespace {

// NSApplication is process-global and only needs to be created and finished
// once, on the main thread.
bool g_application_ready = false;

// Cocoa objects are stored as __unsafe_unretained so the adapter owns a single
// explicit reference, whether or not ARC is enabled.
#if defined(LUME_MACOS_ARC)

// Adopts the +1 reference of an alloc/init result as the adapter's reference.
auto AdoptCocoaObject(id object) -> id {
  return (__bridge id)CFBridgingRetain(object);
}

// Releases the adapter's reference.
void ReleaseCocoaObject(id object) {
  if (object != nil) {
    CFRelease((__bridge CFTypeRef)object);
  }
}

#else

// Without ARC an alloc/init result already is the adapter's +1 reference.
auto AdoptCocoaObject(id object) -> id {
  return object;
}

void ReleaseCocoaObject(id object) {
  [object release];
}

#endif

// Converts a UTF-8 view into an autoreleased NSString, or @"" on invalid UTF-8.
auto ToNSString(std::string_view text) -> NSString* {
  const std::string utf8(text);
  NSString* string = [NSString stringWithUTF8String:utf8.c_str()];
  return string != nil ? string : @"";
}

// Returns the Lume key code for a Cocoa virtual key, or 0 when the key is not
// one of the codes shared by the Win32 and X11 adapters.
auto KeyCodeForVirtualKey(unsigned short virtual_key) -> int {
  switch (virtual_key) {
    case 0x33:  // kVK_Delete, the Backspace key on Apple keyboards.
      return 1;
    case 0x24:  // kVK_Return.
    case 0x4C:  // kVK_ANSI_KeypadEnter.
      return 2;
    case 0x35:  // kVK_Escape.
      return 3;
    case 0x30:  // kVK_Tab.
      return 4;
    case 0x7B:  // kVK_LeftArrow.
      return 5;
    case 0x7C:  // kVK_RightArrow.
      return 6;
    case 0x7E:  // kVK_UpArrow.
      return 7;
    case 0x7D:  // kVK_DownArrow.
      return 8;
    case 0x75:  // kVK_ForwardDelete.
      return 9;
    case 0x00:  // kVK_ANSI_A: Command+A / Ctrl+A select-all shortcut.
      return 10;
    default:
      return 0;
  }
}

// RawKeyEvent modifier bits from an NSEvent. The platform's command modifier is
// reported as Ctrl so Command+A reaches the same select-all shortcut as
// Ctrl+A on Windows and X11.
auto ModifierBits(NSEvent* event) -> int {
  const NSEventModifierFlags flags = event.modifierFlags;
  int modifiers = 0;
  if ((flags & NSEventModifierFlagShift) != 0) {
    modifiers |= kModifierShift;
  }
  if ((flags & (NSEventModifierFlagControl | NSEventModifierFlagCommand)) != 0) {
    modifiers |= kModifierCtrl;
  }
  if ((flags & NSEventModifierFlagOption) != 0) {
    modifiers |= kModifierAlt;
  }
  return modifiers;
}

void ActivateApplication(NSApplication* application) {
  if (@available(macOS 14.0, *)) {
    [application activate];
  } else {
    [application activateIgnoringOtherApps:YES];
  }
}

class MacWindow final : public PlatformWindow {
 public:
  MacWindow() = default;

  ~MacWindow() override {
    Close();
    ReleaseCocoaObjects();
  }

  auto Create(int width, int height, std::string_view title) -> bool override;

  auto PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
      -> bool override;

  void Close() override;

  auto CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> override;

  [[nodiscard]] auto DpiScale() const -> float override {
    return 1.0F;
  }

  [[nodiscard]] auto Width() const -> int override {
    return width_.load();
  }

  [[nodiscard]] auto Height() const -> int override {
    return height_.load();
  }

  // AppKit and CGL require the main thread to create the window's render
  // target, so surface creation is dispatched there synchronously for the
  // CGL/Metal window modes. The block only uses `task`, which stays valid for
  // the duration of this synchronous call; the main thread must pump its queue
  // while the render thread waits.
  void RunOnWindowThread(const std::function<void()>& task) override {
    if ([NSThread isMainThread]) {
      @autoreleasepool {
        task();
      }
      return;
    }
    dispatch_sync(dispatch_get_main_queue(), ^{
      @autoreleasepool {
        task();
      }
    });
  }

  // Called by the Cocoa view and the window delegate; both always run on the
  // AppKit main thread.
  void HandlePointerEvent(NSEvent* event, int action, int button);
  void HandleKeyEvent(NSEvent* event, int action);
  void UpdateSizeFromView();

  void MarkClosed() {
    closed_.store(true);
  }

 private:
  auto SetupOnMainThread(int width, int height, const std::string& title) -> bool;
  void PumpEventsOnMainThread();
  void CloseOnMainThread();
  void TeardownOnMainThread();
  void ReleaseCocoaObjects();
  [[nodiscard]] auto HasCocoaObjects() const noexcept -> bool;
  auto PushCharacter(NSEvent* event) -> bool;
  void PushPointer(int action, int button, float x, float y);
  void PushKey(int action, int code, char32_t character, int modifiers);
  auto CocoaBackingScale() const -> CGFloat;

  // Owned explicitly through the helpers above; never released by ARC.
  __unsafe_unretained NSWindow* window_ = nil;
  __unsafe_unretained LumeNativeView* view_ = nil;
  __unsafe_unretained LumeWindowDelegate* delegate_ = nil;
#if defined(LUME_BACKEND_METAL)
  __unsafe_unretained CAMetalLayer* layer_ = nil;
#endif
  // Filled and drained on the main thread only.
  std::vector<RawPointerEvent> pointer_events_;
  std::vector<RawKeyEvent> key_events_;
  std::atomic<int> width_{0};
  std::atomic<int> height_{0};
  std::atomic<bool> closed_{false};
  // Set once TeardownOnMainThread has released every Cocoa reference. Close()
  // and ReleaseCocoaObjects() check it before marshalling, so an already torn
  // down adapter never blocks on a main-thread round trip.
  std::atomic<bool> torn_down_{false};
};

auto MacWindow::Create(int width, int height, std::string_view title) -> bool {
  if (![NSThread isMainThread]) {
    __block bool result = false;
    dispatch_sync(dispatch_get_main_queue(), ^{
      result = Create(width, height, title);
    });
    return result;
  }
  if (window_ != nil) {
    return true;
  }
  if (width <= 0 || height <= 0) {
    LOG(ERROR) << "platform/macos.mm: invalid window size " << width << "x" << height;
    return false;
  }
  torn_down_.store(false, std::memory_order_release);
  const std::string title_text(title);
  bool created = false;
  @autoreleasepool {
    created = SetupOnMainThread(width, height, title_text);
  }
  if (!created) {
    @autoreleasepool {
      TeardownOnMainThread();
    }
    LOG(ERROR) << "platform/macos.mm: could not create the Cocoa window";
    return false;
  }
  closed_.store(false);
  return true;
}

auto MacWindow::SetupOnMainThread(int width, int height, const std::string& title) -> bool {
  NSApplication* application = [NSApplication sharedApplication];
  if (application == nil) {
    return false;
  }
  if (!g_application_ready) {
    // Assumes Lume owns the NSApplication lifetime: its main() is a plain C++
    // entry point and does not call NSApplicationMain().
    [application setActivationPolicy:NSApplicationActivationPolicyRegular];
    [application finishLaunching];
    g_application_ready = true;
  }

  const NSRect content_rect =
      NSMakeRect(0.0, 0.0, static_cast<CGFloat>(width), static_cast<CGFloat>(height));
  const NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                  NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
  window_ = AdoptCocoaObject([[NSWindow alloc] initWithContentRect:content_rect
                                                         styleMask:style
                                                           backing:NSBackingStoreBuffered
                                                             defer:NO]);
  if (window_ == nil) {
    return false;
  }
  [window_ setReleasedWhenClosed:NO];
  [window_ setTitle:ToNSString(title)];
  [window_ setBackgroundColor:[NSColor colorWithCalibratedRed:0.06 green:0.07 blue:0.10 alpha:1.0]];
  [window_ setAcceptsMouseMovedEvents:YES];

  view_ = AdoptCocoaObject([[LumeNativeView alloc] initWithFrame:content_rect]);
  if (view_ == nil) {
    return false;
  }
  [view_ setOwnerPointer:this];
  [view_ setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  [window_ setContentView:view_];

  delegate_ = AdoptCocoaObject([[LumeWindowDelegate alloc] initWithOwner:this]);
  if (delegate_ == nil) {
    return false;
  }
  [window_ setDelegate:delegate_];
  [application setDelegate:delegate_];

#if defined(LUME_BACKEND_METAL)
  // A CAMetalLayer-backed view is used instead of an MTKView because Tgfx's
  // MetalWindow only needs main-thread access when it was created from an
  // MTKView. Tgfx attaches a Metal device to the layer when the layer has none.
  [view_ setWantsLayer:YES];
  // view_.layer is borrowed, so take the adapter's own +1 reference before
  // storing it in the __unsafe_unretained field. AdoptCocoaObject() retains
  // through CFBridgingRetain under ARC; a manual-retain build must send
  // -retain explicitly (ARC forbids that message send).
#if defined(LUME_MACOS_ARC)
  layer_ = AdoptCocoaObject(view_.layer);
#else
  layer_ = [view_.layer retain];
#endif
  if (layer_ == nil) {
    return false;
  }
  [layer_ setOpaque:YES];
  [layer_ setPixelFormat:MTLPixelFormatBGRA8Unorm];
#endif

  // No main menu is installed, so Command-Q is not available; the window close
  // button, and the Cocoa termination path handled by the delegate, are how the
  // application quits. A menu is polish, not part of the window adapter.
  [window_ makeKeyAndOrderFront:nil];
  [window_ makeFirstResponder:view_];
  UpdateSizeFromView();
  ActivateApplication(application);
  return true;
}

auto MacWindow::PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
    -> bool {
  if (![NSThread isMainThread]) {
    __block bool result = false;
    dispatch_sync(dispatch_get_main_queue(), ^{
      result = PollEvents(events, keys);
    });
    return result;
  }
  if (window_ == nil) {
    return false;
  }
  pointer_events_.clear();
  key_events_.clear();
  @autoreleasepool {
    PumpEventsOnMainThread();
  }
  events.insert(events.end(), pointer_events_.begin(), pointer_events_.end());
  keys.insert(keys.end(), key_events_.begin(), key_events_.end());
  pointer_events_.clear();
  key_events_.clear();
  return !closed_.load() && window_ != nil;
}

void MacWindow::PumpEventsOnMainThread() {
  if (window_ == nil) {
    return;
  }
  NSApplication* application = [NSApplication sharedApplication];
  if (application == nil) {
    return;
  }
  while (true) {
    NSEvent* event = [application nextEventMatchingMask:NSEventMaskAny
                                              untilDate:[NSDate distantPast]
                                                 inMode:NSDefaultRunLoopMode
                                                dequeue:YES];
    if (event == nil) {
      break;
    }
    [application sendEvent:event];
  }
  // A live resize only becomes visible to the embedder through the event pump.
  UpdateSizeFromView();
}

void MacWindow::Close() {
  closed_.store(true);
  if (torn_down_.load(std::memory_order_acquire)) {
    return;
  }
  if (!HasCocoaObjects()) {
    torn_down_.store(true, std::memory_order_release);
    return;
  }
  if ([NSThread isMainThread]) {
    CloseOnMainThread();
    return;
  }
  // AppKit teardown must run on the main thread. dispatch_sync keeps this
  // MacWindow alive until the block finishes, so no queued block can capture a
  // destroyed adapter, and Close returns only after the Cocoa window, view, and
  // delegate have been released. The main thread must be pumping its queue
  // while the render thread closes the window.
  dispatch_sync(dispatch_get_main_queue(), ^{
    CloseOnMainThread();
  });
}

void MacWindow::CloseOnMainThread() {
  @autoreleasepool {
    TeardownOnMainThread();
  }
}

auto MacWindow::CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> {
  if (![NSThread isMainThread]) {
    __block std::shared_ptr<tgfx::Window> result;
    dispatch_sync(dispatch_get_main_queue(), ^{
      result = CreateTgfxWindow();
    });
    return result;
  }
  if (view_ == nil) {
    return nullptr;
  }
  // Tgfx creates the device and the platform window here, on the main thread.
  // CGLWindow::onCreateRenderTarget() later runs inside Surface::MakeFrom() from
  // the embedder's render loop; the embedder routes that call through
  // PlatformWindow::RunOnWindowThread() above, so surface creation also runs on
  // the main thread. Window and surface creation both happen on the main
  // thread; only drawing and presentation run on the render thread.
  std::shared_ptr<tgfx::Window> tgfx_window;
  @autoreleasepool {
#if defined(LUME_BACKEND_METAL)
    if (layer_ != nil) {
      tgfx_window = tgfx::MetalWindow::MakeFrom(layer_);
    }
#else
    tgfx_window = tgfx::CGLWindow::MakeFrom(view_);
#endif
  }
  if (tgfx_window == nullptr) {
    LOG(ERROR) << "platform/macos.mm: Tgfx could not create a window for the Cocoa view";
  }
  return tgfx_window;
}

void MacWindow::TeardownOnMainThread() {
  if (window_ != nil) {
    [window_ setDelegate:nil];
    [window_ orderOut:nil];
    [window_ close];
  }
  if (delegate_ != nil && [NSApp delegate] == delegate_) {
    [NSApp setDelegate:nil];
  }
  if (view_ != nil) {
    [view_ setOwnerPointer:nullptr];
  }
  ReleaseCocoaObject(delegate_);
  delegate_ = nil;
#if defined(LUME_BACKEND_METAL)
  ReleaseCocoaObject(layer_);
  layer_ = nil;
#endif
  ReleaseCocoaObject(view_);
  view_ = nil;
  ReleaseCocoaObject(window_);
  window_ = nil;
  torn_down_.store(true, std::memory_order_release);
}

auto MacWindow::HasCocoaObjects() const noexcept -> bool {
  if (window_ != nil || view_ != nil || delegate_ != nil) {
    return true;
  }
#if defined(LUME_BACKEND_METAL)
  return layer_ != nil;
#else
  return false;
#endif
}

void MacWindow::ReleaseCocoaObjects() {
  if (torn_down_.load(std::memory_order_acquire)) {
    return;
  }
  if (!HasCocoaObjects()) {
    torn_down_.store(true, std::memory_order_release);
    return;
  }
  if ([NSThread isMainThread]) {
    @autoreleasepool {
      TeardownOnMainThread();
    }
    return;
  }
  // The adapter may be destroyed on another thread after Close(). Cocoa
  // references still have to be released on the main thread, and the destructor
  // cannot finish before that happens, so block until teardown completes. This
  // path only runs when an object survived Close (for example a failed Create).
  dispatch_sync(dispatch_get_main_queue(), ^{
    @autoreleasepool {
      TeardownOnMainThread();
    }
  });
}

void MacWindow::HandlePointerEvent(NSEvent* event, int action, int button) {
  if (view_ == nil) {
    return;
  }
  // The view is flipped, so the converted point already has a top-left origin;
  // scaling it by the backing factor matches the backing-pixel size reported by
  // Width() and Height().
  const NSPoint location = [view_ convertPoint:event.locationInWindow fromView:nil];
  const CGFloat scale = CocoaBackingScale();
  PushPointer(action, button, static_cast<float>(location.x * scale),
              static_cast<float>(location.y * scale));
}

void MacWindow::HandleKeyEvent(NSEvent* event, int action) {
  // Printable input becomes a character event; shared keys such as Backspace and
  // the arrows become key-code events, exactly like the Win32 and X11 adapters.
  if (action == 0 && PushCharacter(event)) {
    return;
  }
  const int code = KeyCodeForVirtualKey(event.keyCode);
  if (code == 0) {
    return;
  }
  PushKey(action, code, 0, ModifierBits(event));
}

auto MacWindow::PushCharacter(NSEvent* event) -> bool {
  if ((event.modifierFlags & NSEventModifierFlagCommand) != 0) {
    // Command combinations are shortcuts, not text input.
    return false;
  }
  NSString* characters = event.characters;
  if (characters == nil || characters.length == 0) {
    return false;
  }
  const unichar first = [characters characterAtIndex:0];
  if (CFStringIsSurrogateHighCharacter(first) && characters.length >= 2) {
    const unichar second = [characters characterAtIndex:1];
    if (CFStringIsSurrogateLowCharacter(second)) {
      const char32_t code_point =
          static_cast<char32_t>(0x10000 + ((static_cast<char32_t>(first) - 0xD800) << 10) +
                                (static_cast<char32_t>(second) - 0xDC00));
      PushKey(2, 0, code_point, 0);
      return true;
    }
  }
  // Skip control characters, lone surrogates, and the private-use range macOS
  // uses for function keys; those keys are handled through their key code.
  if (first < 32 || first == 0x7F || (first >= 0xD800 && first <= 0xDFFF) ||
      (first >= 0xF700 && first <= 0xF8FF)) {
    return false;
  }
  PushKey(2, 0, static_cast<char32_t>(first), 0);
  return true;
}

void MacWindow::PushPointer(int action, int button, float x, float y) {
  RawPointerEvent event;
  event.action = action;
  event.button = button;
  event.x = x;
  event.y = y;
  pointer_events_.push_back(event);
}

void MacWindow::PushKey(int action, int code, char32_t character, int modifiers) {
  RawKeyEvent key;
  key.action = action;
  key.code = code;
  key.character = character;
  key.modifiers = modifiers;
  key_events_.push_back(key);
}

void MacWindow::UpdateSizeFromView() {
  if (view_ == nil) {
    return;
  }
  const NSRect bounds = view_.bounds;
  const CGFloat scale = CocoaBackingScale();
  const int width = static_cast<int>(std::lround(bounds.size.width * scale));
  const int height = static_cast<int>(std::lround(bounds.size.height * scale));
  if (width <= 0 || height <= 0) {
    // A minimized or hidden window keeps its last usable size.
    return;
  }
  width_.store(width);
  height_.store(height);
#if defined(LUME_BACKEND_METAL)
  if (layer_ != nil) {
    layer_.contentsScale = scale;
    layer_.drawableSize = CGSizeMake(static_cast<CGFloat>(width), static_cast<CGFloat>(height));
  }
#endif
}

auto MacWindow::CocoaBackingScale() const -> CGFloat {
  if (view_ != nil && view_.window != nil) {
    return view_.window.backingScaleFactor;
  }
  return 1.0;
}

}  // namespace
}  // namespace lume::detail

// The Objective-C implementations below need the complete adapter type, which
// lives in the anonymous namespace above.
namespace lume::detail {
using MacWindowHandle = MacWindow;
}  // namespace lume::detail

@implementation LumeNativeView {
  // A raw pointer to the adapter keeps the view free of C++ ownership and works
  // with and without ARC.
  void* owner_;
}

- (BOOL)acceptsFirstResponder {
  return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  (void)event;
  return YES;
}

- (BOOL)isOpaque {
  return YES;
}

- (BOOL)isFlipped {
  return YES;
}

#if defined(LUME_BACKEND_METAL)
- (CALayer*)makeBackingLayer {
  return [CAMetalLayer layer];
}
#endif

- (void)setOwnerPointer:(void*)owner {
  owner_ = owner;
}

- (void)forwardPointerEvent:(NSEvent*)event action:(int)action button:(int)button {
  if (owner_ == nullptr) {
    return;
  }
  static_cast<lume::detail::MacWindowHandle*>(owner_)->HandlePointerEvent(event, action, button);
}

- (void)forwardKeyEvent:(NSEvent*)event action:(int)action {
  if (owner_ == nullptr) {
    return;
  }
  static_cast<lume::detail::MacWindowHandle*>(owner_)->HandleKeyEvent(event, action);
}

- (void)mouseDown:(NSEvent*)event {
  [self forwardPointerEvent:event action:0 button:1];
}

- (void)mouseUp:(NSEvent*)event {
  [self forwardPointerEvent:event action:1 button:1];
}

- (void)mouseDragged:(NSEvent*)event {
  [self forwardPointerEvent:event action:2 button:1];
}

- (void)mouseMoved:(NSEvent*)event {
  [self forwardPointerEvent:event action:2 button:0];
}

- (void)rightMouseDown:(NSEvent*)event {
  [self forwardPointerEvent:event action:0 button:2];
}

- (void)rightMouseUp:(NSEvent*)event {
  [self forwardPointerEvent:event action:1 button:2];
}

- (void)rightMouseDragged:(NSEvent*)event {
  [self forwardPointerEvent:event action:2 button:2];
}

- (void)otherMouseDown:(NSEvent*)event {
  if (event.buttonNumber == 2) {
    [self forwardPointerEvent:event action:0 button:3];
  }
}

- (void)otherMouseUp:(NSEvent*)event {
  if (event.buttonNumber == 2) {
    [self forwardPointerEvent:event action:1 button:3];
  }
}

- (void)otherMouseDragged:(NSEvent*)event {
  if (event.buttonNumber == 2) {
    [self forwardPointerEvent:event action:2 button:3];
  }
}

- (void)keyDown:(NSEvent*)event {
  [self forwardKeyEvent:event action:0];
}

- (void)keyUp:(NSEvent*)event {
  [self forwardKeyEvent:event action:1];
}

- (void)setFrameSize:(NSSize)newSize {
  [super setFrameSize:newSize];
  if (owner_ != nullptr) {
    static_cast<lume::detail::MacWindowHandle*>(owner_)->UpdateSizeFromView();
  }
}

- (void)viewDidChangeBackingProperties {
  [super viewDidChangeBackingProperties];
  if (owner_ != nullptr) {
    static_cast<lume::detail::MacWindowHandle*>(owner_)->UpdateSizeFromView();
  }
}

@end

@implementation LumeWindowDelegate {
  void* owner_;
}

- (instancetype)initWithOwner:(void*)owner {
  self = [super init];
  if (self != nil) {
    owner_ = owner;
  }
  return self;
}

- (void)notifyOwnerClosed {
  if (owner_ != nullptr) {
    static_cast<lume::detail::MacWindowHandle*>(owner_)->MarkClosed();
  }
}

- (BOOL)windowShouldClose:(NSWindow*)sender {
  (void)sender;
  [self notifyOwnerClosed];
  // Do not let AppKit tear the window down while Tgfx still owns GPU resources
  // for it. The render thread notices the closed flag, releases Tgfx, and calls
  // MacWindow::Close, which tears the window down on the main thread.
  return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender {
  (void)sender;
  [self notifyOwnerClosed];
  // The embedder loop notices the closed window and shuts down; cancel Cocoa's
  // termination so the process does not exit before the renderer releases its
  // resources.
  return NSTerminateCancel;
}

@end

namespace lume::detail {

void PumpPlatformMainThread() {
  if (![NSThread isMainThread]) {
    return;
  }
  @autoreleasepool {
    NSApplication* application = [NSApplication sharedApplication];
    if (application == nil) {
      return;
    }
    while (true) {
      NSEvent* event = [application nextEventMatchingMask:NSEventMaskAny
                                                untilDate:[NSDate distantPast]
                                                   inMode:NSDefaultRunLoopMode
                                                  dequeue:YES];
      if (event == nil) {
        break;
      }
      [application sendEvent:event];
    }
  }
  // Drain blocks submitted with dispatch_sync to the main queue; the Cocoa
  // event pump alone does not service the GCD main queue.
  (void)CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true);
}

extern "C" auto lume_create_macos_window() -> void* {
  return new MacWindow();
}

}  // namespace lume::detail

#else

// platform/macos.mm is only part of an Apple build. build.mcpp selects
// platform/stub.cpp on every other platform, so this translation unit is empty
// there.

#endif  // defined(__APPLE__)

