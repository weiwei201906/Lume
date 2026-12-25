// Application entry point: owns the UI loop and the render thread.
export module lume.app;

import std;
import lume.animation;
import lume.config;
import lume.engine.render;
import lume.foundation.scheduler;
import lume.foundation.task;
import lume.render;
import lume.widget;

export namespace lume {

// Decides whether the UI loop must paint a frame on the current tick.
//
// The loop forces a frame for the first tick, for input, and for resize. It
// also paints when an animation advanced, when a coroutine resumed, or when a
// widget bumped the scene generation, because any of those can change painted
// output. Otherwise the scene is unchanged and the loop sleeps until the next
// frame deadline instead of encoding and presenting a duplicate frame.
//
// The type is independent of the native window and render thread, so tests can
// drive it directly and read the submitted/skipped frame counters.
class FrameGovernor {
 public:
  // Forces the next ShouldPaint call to return true.
  void RequestFrame() noexcept {
    force_frame_ = true;
  }

  [[nodiscard]] auto ShouldPaint(std::uint64_t scene_generation, bool animation_advanced,
                                 std::size_t coroutines_resumed) const noexcept -> bool {
    return force_frame_ || first_frame_ || animation_advanced || coroutines_resumed > 0 ||
           scene_generation != painted_generation_;
  }

  // Records a frame that was painted and handed to the render thread.
  void RecordPainted(std::uint64_t scene_generation) noexcept {
    first_frame_ = false;
    force_frame_ = false;
    painted_generation_ = scene_generation;
    ++submitted_frames_;
  }

  void RecordSkipped() noexcept {
    ++skipped_frames_;
  }

  [[nodiscard]] auto SubmittedFrames() const noexcept -> std::uint64_t {
    return submitted_frames_;
  }

  [[nodiscard]] auto SkippedFrames() const noexcept -> std::uint64_t {
    return skipped_frames_;
  }

  [[nodiscard]] auto FirstFramePending() const noexcept -> bool {
    return first_frame_;
  }

 private:
  std::uint64_t painted_generation_ = 0;
  std::uint64_t submitted_frames_ = 0;
  std::uint64_t skipped_frames_ = 0;
  bool first_frame_ = true;
  bool force_frame_ = false;
};

// Rate-limits the per-frame "dropped commands / dropped text bytes" warning so
// a scene that overflows every frame cannot flood the log. The first frame with
// drops is always logged; after that, a warning is emitted at most once every
// kIntervalFrames painted frames that actually dropped something. Frames
// without drops neither log nor advance the interval. Application uses one
// limiter across a run; tests can drive it directly.
class DropWarningLimiter {
 public:
  // One warning per second at 60 fps.
  static constexpr std::uint64_t kIntervalFrames = 60;

  // Returns true when the drops in `frame_number` should be logged. Call once
  // per painted frame; `had_drops` is false for a clean frame.
  [[nodiscard]] auto ShouldLog(std::uint64_t frame_number, bool had_drops) noexcept -> bool {
    if (!had_drops) {
      return false;
    }
    if (warned_ && frame_number >= last_warned_frame_ &&
        frame_number - last_warned_frame_ < kIntervalFrames) {
      ++suppressed_;
      return false;
    }
    warned_ = true;
    last_warned_frame_ = frame_number;
    ++warnings_;
    return true;
  }

  [[nodiscard]] auto Warnings() const noexcept -> std::uint64_t {
    return warnings_;
  }

  // Frames with drops whose warning was suppressed by the interval.
  [[nodiscard]] auto Suppressed() const noexcept -> std::uint64_t {
    return suppressed_;
  }

 private:
  std::uint64_t last_warned_frame_ = 0;
  std::uint64_t warnings_ = 0;
  std::uint64_t suppressed_ = 0;
  bool warned_ = false;
};

class Application {
 public:
  explicit Application(std::shared_ptr<const Config> config = nullptr);
  ~Application();

  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // Runs the UI loop until the native window closes. Must be called on the
  // thread that will own the widget tree. Returns 0 on a clean exit and 1 when
  // the run fails closed: invalid configuration/root, window creation failure,
  // a widget build/mount error, a caught boundary exception, an engine error
  // published by the render thread (including a backend replay/submit
  // failure), or a replay timeout.
  auto Run(std::shared_ptr<Widget> root) -> int;

  void AddAnimation(std::shared_ptr<AnimationController> controller);
  void Schedule(Task<void> task);
  void Stop();

  // Frames painted and handed to the render thread, and frames that were
  // skipped because the scene was unchanged. Exposed for tests and telemetry.
  [[nodiscard]] auto SubmittedFrames() const noexcept -> std::uint64_t {
    return frame_governor_.SubmittedFrames();
  }

  [[nodiscard]] auto SkippedFrames() const noexcept -> std::uint64_t {
    return frame_governor_.SkippedFrames();
  }

  // Cumulative command and text/font-path bytes dropped by painted frames of
  // this Application (sum of the per-frame Frame counters). Exposed for tests
  // and telemetry; they are not reset between Run() calls.
  [[nodiscard]] auto DroppedCommands() const noexcept -> std::uint64_t {
    return dropped_commands_;
  }

  [[nodiscard]] auto DroppedTextBytes() const noexcept -> std::uint64_t {
    return dropped_text_bytes_;
  }

  // Warnings actually emitted, and frames with drops suppressed by the rate
  // limiter (see DropWarningLimiter).
  [[nodiscard]] auto DropWarnings() const noexcept -> std::uint64_t {
    return drop_warning_limiter_.Warnings();
  }

  // First fatal diagnostic recorded by the last Run(): a widget build/mount
  // error caught at the WidgetTree boundary, an exception caught at the
  // Application::Run boundary, a render-thread engine error (for example a
  // backend submit failure), or a replay timeout. Empty when the last Run
  // ended without such an error. Reset at the start of every Run.
  [[nodiscard]] auto LastError() const noexcept -> const std::string& {
    return last_error_;
  }

  // Physical device pixels per logical DIP of the current window: 1.0 at
  // 100%, 1.5 at 150%, 2.0 at 200%. Widget layout and input stay in logical
  // DIPs; the embedder applies this factor to the render target. Updated from
  // the window's initial viewport and on every engine resize (including a
  // DPI change with an unchanged logical size). Read it on the UI thread.
  [[nodiscard]] auto DpiScale() const noexcept -> float {
    return dpi_scale_;
  }

 private:
  std::shared_ptr<const Config> config_;
  // Owns focus, click target, pointer capture, and pointer/key routing for the
  // root passed to Run.
  WidgetTree widget_tree_;
  AnimationScheduler animations_;
  CoroutineScheduler coroutines_;
  FrameGovernor frame_governor_;
  DropWarningLimiter drop_warning_limiter_;
  std::uint64_t dropped_commands_ = 0;
  std::uint64_t dropped_text_bytes_ = 0;
  std::string last_error_;
  float dpi_scale_ = 1.0F;
  std::atomic<bool> stop_{false};
  bool running_ = false;
};

}  // namespace lume
