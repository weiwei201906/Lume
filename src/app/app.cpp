module;

#include <glog/logging.h>

module lume.app;

import std;
import lume.animation;
import lume.config;
import lume.core;
import lume.engine.render;
import lume.embedder;
import lume.foundation.scheduler;
import lume.foundation.task;
import lume.render;
import lume.text;
import lume.widget;

namespace lume {
namespace {

class RunningGuard {
 public:
  explicit RunningGuard(bool& flag) : flag_(flag) {
    flag_ = true;
  }

  ~RunningGuard() {
    flag_ = false;
  }

  RunningGuard(const RunningGuard&) = delete;
  RunningGuard& operator=(const RunningGuard&) = delete;

 private:
  bool& flag_;
};

}  // namespace

Application::Application(std::shared_ptr<const Config> config)
    : config_(config == nullptr ? std::make_shared<const Config>() : std::move(config)) {}

Application::~Application() {
  Stop();
}

auto Application::Run(std::shared_ptr<Widget> root) -> int {
  if (running_) {
    LOG(ERROR) << "Application::Run is not re-entrant";
    return 1;
  }
  RunningGuard guard(running_);
  last_error_.clear();
  if (config_ == nullptr || !ValidateConfig(*config_)) {
    const std::string_view message =
        config_ == nullptr ? std::string_view{"configuration is null"} : ConfigError(*config_);
    LOG(ERROR) << message;
    last_error_ = message;
    return 1;
  }
  if (root == nullptr) {
    last_error_ = "root widget is null";
    return 1;
  }

  // RenderThread joins its render thread in its destructor; keeping it on the
  // stack ties that join to the end of Run.
  RenderThread render_thread(config_);
  if (!render_thread.Start()) {
    LOG(ERROR) << "could not create the native window";
    last_error_ = "could not create the native window";
    return 1;
  }

  if (!FontMetrics::Instance().Load(config_->font_path)) {
    LOG(WARNING) << "no font loaded; text measurement will use fallback metrics";
  }
  // Config::window_width/height and every layout, pointer, and font-size value
  // are logical DIPs. The window itself is physical pixels at DpiScale(); the
  // render thread published the resulting logical viewport and scale before
  // Start() returned, so the first layout matches the actual client area even
  // when the OS adjusted the window (work-area clamp, monitor DPI).
  dpi_scale_ = render_thread.DpiScale();
  float viewport_width = render_thread.ViewportWidth();
  float viewport_height = render_thread.ViewportHeight();
  if (!(viewport_width > 0.0F) || !(viewport_height > 0.0F)) {
    viewport_width = static_cast<float>(config_->window_width);
    viewport_height = static_cast<float>(config_->window_height);
  }
  const auto frame_interval =
      std::chrono::microseconds(1'000'000 / std::max<std::uint32_t>(1, config_->target_fps));
  auto next_frame = std::chrono::steady_clock::now();
  auto last_tick = next_frame;
  std::uint64_t frame_number = 0;
  std::uint64_t frame_ticks = 0;
  stop_.store(false);

  // One frame is in flight at a time, so the command buffer and its capacity
  // are reused after the render thread completes the previous frame's
  // replay/submit.
  auto frame = std::make_shared<Frame>();

  int exit_code = 0;
  bool engine_error = false;

  auto drain_events = [&] {
    EngineEvent event;
    std::optional<PointerEvent> pending_move;
    auto flush_move = [&] {
      if (!pending_move.has_value()) {
        return;
      }
      const std::uint64_t generation_before = GlobalSceneGeneration().Value();
      const bool handled = widget_tree_.DispatchPointer(*pending_move);
      pending_move.reset();
      // An unhandled move over an unchanged scene has nothing to repaint; only
      // a handled move or one that bumped the scene generation requests a
      // frame. Down, up, keys, and resize keep forcing a frame below.
      if (handled || GlobalSceneGeneration().Value() != generation_before) {
        frame_governor_.RequestFrame();
      }
    };
    while (render_thread.TryPopEvent(event)) {
      if (event.type == EngineEventType::kPointer) {
        if (event.pointer.action == PointerAction::kMove) {
          // Coalesce consecutive moves of the same pointer inside one drain;
          // down/up flush first so their ordering relative to the move is
          // preserved, and a move for another pointer flushes the pending one
          // instead of replacing it.
          if (pending_move.has_value() && pending_move->pointer_id != event.pointer.pointer_id) {
            flush_move();
          }
          pending_move = event.pointer;
          continue;
        }
        // Down and up keep forcing a frame even when no widget handles them:
        // a widget can repaint its own press state without reporting handled
        // or bumping the generation.
        frame_governor_.RequestFrame();
        flush_move();
        (void)widget_tree_.DispatchPointer(event.pointer);
      } else if (event.type == EngineEventType::kKey) {
        frame_governor_.RequestFrame();
        flush_move();
        (void)widget_tree_.DispatchKey(event.key);
      } else if (event.type == EngineEventType::kResize) {
        frame_governor_.RequestFrame();
        flush_move();
        // kResize carries logical DIPs plus the DPI scale that produced them.
        // A DPI change with an unchanged logical size still repaints, because
        // the embedder's canvas scale changed.
        viewport_width = event.width;
        viewport_height = event.height;
        dpi_scale_ = event.dpi_scale > 0.0F ? event.dpi_scale : dpi_scale_;
        root->SetWidth(viewport_width);
        root->SetHeight(viewport_height);
        root->Layout(viewport_width, viewport_height);
      } else if (event.type == EngineEventType::kStopped || event.type == EngineEventType::kError) {
        flush_move();
        if (event.type == EngineEventType::kError) {
          LOG(ERROR) << "engine error: " << event.message;
          engine_error = true;
          if (last_error_.empty()) {
            last_error_ = event.message;
          }
        }
        stop_.store(true);
      }
    }
    flush_move();
  };

  auto wait_for_next_frame = [&] {
    next_frame += frame_interval;
    const auto now = std::chrono::steady_clock::now();
    if (next_frame > now) {
      std::this_thread::sleep_until(next_frame);
    } else {
      next_frame = now;
    }
  };

  // Paints the fail-closed error bar in a fresh frame pass and submits it, so
  // the last frame explains the failure. A widget build/mount error paints
  // through WidgetTree::PaintErrorBar; any other caught exception mirrors the
  // same strip. Failures here are logged and swallowed: the run is already
  // failing closed and teardown still runs.
  auto paint_error_frame = [&] {
    if (!render_thread.Running() || widget_tree_.Root() == nullptr) {
      return;
    }
    try {
      std::shared_ptr<Frame> error_frame = frame->IsInFlight() ? std::make_shared<Frame>() : frame;
      root->Layout(viewport_width, viewport_height);
      error_frame->BeginPass(config_->command_budget);
      error_frame->viewport = {viewport_width, viewport_height};
      error_frame->number = frame_number++;
      error_frame->clear_color = Color::FromRgba8(18, 20, 26);
      {
        PaintContext context(*error_frame);
        if (widget_tree_.BuildFailed()) {
          widget_tree_.PaintErrorBar(context, viewport_width, viewport_height);
        } else if (!last_error_.empty()) {
          // A top-level exception outside the widget build boundary: mirror
          // the build-error bar so the diagnostic is visible.
          const float bar_height = std::min(48.0F, viewport_height);
          const Rect bar{0.0F, viewport_height - bar_height, viewport_width, viewport_height};
          context.DrawRect(bar, Color::FromRgba8(126, 26, 26));
          std::string line = "Application error: ";
          constexpr std::size_t kMaxDiagnosticBytes = 240;
          if (last_error_.size() > kMaxDiagnosticBytes) {
            line.append(last_error_, 0, kMaxDiagnosticBytes);
            line += "...";
          } else {
            line += last_error_;
          }
          context.DrawText(line, {12.0F, bar.top + 14.0F}, 14.0F, Color::FromRgba8(255, 236, 236));
        }
      }
      error_frame->MarkInFlight();
      if (!render_thread.Submit(error_frame)) {
        error_frame->MarkPresented();
        return;
      }
      const auto wait_started = std::chrono::steady_clock::now();
      const auto replay_timeout = std::chrono::milliseconds(config_->replay_timeout_ms);
      for (;;) {
        if (render_thread.WaitFrame(std::chrono::milliseconds(8))) {
          return;
        }
        NativeWindow::PumpMainThread();
        if (!render_thread.Running()) {
          return;
        }
        if (replay_timeout > std::chrono::milliseconds::zero() &&
            std::chrono::steady_clock::now() - wait_started >= replay_timeout) {
          LOG(WARNING) << "render thread did not complete the error-bar frame within "
                       << config_->replay_timeout_ms << " ms";
          return;
        }
      }
    } catch (const std::exception& error) {
      LOG(ERROR) << "could not paint the error-bar frame: " << error.what();
    } catch (...) {
      LOG(ERROR) << "could not paint the error-bar frame: unknown exception";
    }
  };

  // Records the first fatal diagnostic, paints the error bar in a fresh frame,
  // and stops the loop with a nonzero exit code. `log` is false when
  // WidgetTree already logged the build diagnostic.
  auto fail_closed = [&](std::string diagnostic, bool log) {
    if (last_error_.empty()) {
      last_error_ = std::move(diagnostic);
    }
    if (log) {
      LOG(ERROR) << last_error_;
    }
    paint_error_frame();
    exit_code = 1;
    stop_.store(true);
  };

  try {
    // The tree owns focus, click target, and pointer capture for this root and
    // repairs Parent() links for constructor-built subtrees before layout.
    widget_tree_.Mount(root);
    // Build once before the first layout so a stateful root contributes its
    // child before bounds are computed.
    (void)widget_tree_.Build();
    root->SetWidth(viewport_width);
    root->SetHeight(viewport_height);
    root->Layout(viewport_width, viewport_height);
    if (widget_tree_.BuildFailed()) {
      // Release build boundary caught a build/mount error; WidgetTree already
      // logged it. Show the error bar instead of the broken tree.
      fail_closed(widget_tree_.BuildError(), false);
    } else {
      // Run may be entered after a previous run of this instance; always present
      // the initial scene once.
      frame_governor_.RequestFrame();

      while (render_thread.Running() && !stop_.load()) {
        drain_events();
        NativeWindow::PumpMainThread();
        // Count ticks, not just painted frames, so a bounded run still terminates
        // when an idle scene skips every frame.
        if (config_->max_frames > 0 &&
            frame_ticks >= static_cast<std::uint64_t>(config_->max_frames)) {
          break;
        }
        ++frame_ticks;

        const auto tick_time = std::chrono::steady_clock::now();
        const bool animation_advanced = animations_.Tick(
            std::chrono::duration_cast<std::chrono::nanoseconds>(tick_time - last_tick));
        last_tick = tick_time;

        coroutines_.BeginFrame(
            std::chrono::duration_cast<std::chrono::nanoseconds>(tick_time.time_since_epoch()));
        const std::size_t coroutines_resumed = coroutines_.RunReady(256);
        // Rebuild stateful/stateless nodes before sampling the scene generation,
        // so a SetState during this tick is visible to ShouldPaint immediately.
        (void)widget_tree_.Build();
        if (widget_tree_.BuildFailed()) {
          // Release build boundary caught a build/reconcile error and already
          // logged it: paint the error bar in a fresh frame and exit nonzero.
          fail_closed(widget_tree_.BuildError(), false);
          break;
        }
        const std::uint64_t scene_generation = GlobalSceneGeneration().Value();

        if (!frame_governor_.ShouldPaint(scene_generation, animation_advanced,
                                         coroutines_resumed)) {
          // Nothing that affects the painted frame changed. Keep the loop paced but
          // skip encoding, submitting, and blocking on a redundant frame.
          frame_governor_.RecordSkipped();
          wait_for_next_frame();
          continue;
        }

        root->Layout(viewport_width, viewport_height);

        frame->BeginPass(config_->command_budget);
        frame->viewport = {viewport_width, viewport_height};
        frame->number = frame_number++;
        if (frame->number == 0) {
          frame->clear_color = Color::FromRgba8(18, 20, 26);
        }
        PaintContext context(*frame);
        root->PaintTree(context);
        const bool frame_had_drops = frame->dropped_commands > 0 || frame->dropped_text_bytes > 0;
        if (frame_had_drops) {
          dropped_commands_ += frame->dropped_commands;
          dropped_text_bytes_ += frame->dropped_text_bytes;
        }
        if (drop_warning_limiter_.ShouldLog(frame->number, frame_had_drops)) {
          LOG(WARNING)
              << "frame " << frame->number << " dropped " << frame->dropped_commands
              << " commands and " << frame->dropped_text_bytes
              << " text bytes (including font_path bytes); further warnings are limited to "
                 "one every "
              << DropWarningLimiter::kIntervalFrames << " dropped frames";
        }

        frame->MarkInFlight();
        if (!render_thread.Submit(frame)) {
          // The frame never entered the render queue; release the in-flight claim
          // so the retry can reuse it.
          frame->MarkPresented();
          NativeWindow::PumpMainThread();
          std::this_thread::yield();
          continue;
        }
        frame_governor_.RecordPainted(scene_generation);

        // Frame synchronization: do not build frame N+1 until the render thread has
        // finished replaying frame N and returned ownership. WaitFrame is a replay
        // barrier, not a display/vsync fence: EndFrame only flushes and submits GPU
        // work. Pump the platform main thread while waiting so Cocoa can service
        // window creation and input on macOS.
        //
        // The deadline comes from Config::replay_timeout_ms. Zero waits without a
        // deadline; a positive value fails closed when a frame Submit accepted
        // neither completes nor loses the render thread in time. Submit returning
        // false above is separate submit backpressure (the command ring is full or
        // the engine is stopping): it is retried on the next tick and never
        // consumes this replay deadline.
        const auto wait_started = std::chrono::steady_clock::now();
        const auto replay_timeout = std::chrono::milliseconds(config_->replay_timeout_ms);
        bool completed = false;
        bool timed_out = false;
        for (;;) {
          if (render_thread.WaitFrame(std::chrono::milliseconds(8))) {
            completed = true;
            break;
          }
          NativeWindow::PumpMainThread();
          if (!render_thread.Running()) {
            break;
          }
          if (replay_timeout > std::chrono::milliseconds::zero() &&
              std::chrono::steady_clock::now() - wait_started >= replay_timeout) {
            timed_out = true;
            break;
          }
        }
        if (!completed) {
          if (!render_thread.Running()) {
            break;
          }
          if (!timed_out) {
            // The wait loop only ends early when the thread stops or the deadline
            // expires; fail closed rather than spin if that invariant ever breaks.
            const std::string message = std::format(
                "render thread wait for frame {} ended without a completed frame", frame->number);
            LOG(ERROR) << message;
            last_error_ = message;
            stop_.store(true);
            exit_code = 1;
            break;
          }
          // The render thread is alive but still owns the submitted frame. Report
          // whether it consumed the frame (replay/driver stall) or never began it
          // (queue/thread stall). Do not allocate a replacement frame: that breaks
          // the one-frame-in-flight invariant and lets a stalled renderer balloon
          // queued frames. Treat the miss as a fatal replay timeout so the
          // caller sees a bounded failure (teardown still waits for the thread via
          // RenderThread::Wait, whose unbounded contract is documented there).
          if (render_thread.HasStartedFrame(frame->number)) {
            const std::string message = std::format(
                "render thread began frame {} but did not finish replay within {} ms; "
                "replay timeout exceeded (raise replay_timeout_ms or set it to 0 to wait "
                "indefinitely)",
                frame->number, config_->replay_timeout_ms);
            LOG(ERROR) << message;
            last_error_ = message;
          } else {
            const std::string message = std::format(
                "render thread did not begin frame {} within {} ms; replay timeout "
                "exceeded (raise replay_timeout_ms or set it to 0 to wait indefinitely)",
                frame->number, config_->replay_timeout_ms);
            LOG(ERROR) << message;
            last_error_ = message;
          }
          stop_.store(true);
          exit_code = 1;
          break;
        }

        drain_events();
        wait_for_next_frame();
      }
    }
  } catch (const std::exception& error) {
    if (WidgetTree::BuildErrorsPropagate()) {
      // Debug builds keep the existing immediate-failure contract: a widget
      // build error escapes Application::Run unchanged.
      throw;
    }
    fail_closed(std::string{"uncaught exception in Application::Run: "} + error.what(), true);
  } catch (...) {
    if (WidgetTree::BuildErrorsPropagate()) {
      throw;
    }
    fail_closed("uncaught unknown exception in Application::Run", true);
  }

  // Cancel any in-flight pointer gesture and clear focus/click/capture state
  // before the render thread and caller-owned root are torn down.
  widget_tree_.Unmount();
  render_thread.Stop();
  // Wait for the render thread to publish its terminal event and exit; this
  // also pumps the platform main loop for macOS teardown. Draining after the
  // join ensures no error or stopped event is left unread.
  render_thread.Wait();
  drain_events();
  if (engine_error) {
    exit_code = 1;
  }
  if (render_thread.DroppedEvents() > 0) {
    // Only droppable events (pointer moves and frame notices) are counted here;
    // control events either arrive or fail the engine.
    LOG(WARNING) << "engine dropped " << render_thread.DroppedEvents()
                 << " droppable events because the event channel was full";
  }
  return exit_code;
}

void Application::AddAnimation(std::shared_ptr<AnimationController> controller) {
  animations_.Add(std::move(controller));
}

void Application::Schedule(Task<void> task) {
  coroutines_.Schedule(std::move(task));
}

void Application::Stop() {
  stop_.store(true);
}

}  // namespace lume
