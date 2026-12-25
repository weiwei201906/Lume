module;

#include <glog/logging.h>

module lume.engine.render;

import std;
import lume.config;
import lume.embedder;
import lume.engine.state;
import lume.foundation.ring_queue;
import lume.foundation.semaphore;
import lume.render;

namespace lume {
namespace {

// Guarantees the native window is closed on the render thread on every exit
// path from RenderThread::Impl::Run. Close is idempotent, so the explicit
// closes before the ready promise and before kFinish coexist with this guard.
struct WindowCloser {
  NativeWindow* window = nullptr;

  ~WindowCloser() {
    if (window != nullptr) {
      window->Close();
    }
  }
};

auto RenderFrame(NativeWindow& window, Frame& frame) -> BackendStatus {
  if (!window.BeginFrame(frame.clear_color)) {
    // A zero-sized client area (for example a minimized window) has nothing to
    // replay or submit; treat it as a skipped frame, not a backend failure.
    // Every other BeginFrame failure means replay could not start.
    if (window.Width() <= 0 || window.Height() <= 0) {
      return BackendStatus::Success();
    }
    return BackendStatus::Failure(BackendErrorCode::kReplayFailed,
                                  "backend could not begin frame (no render target)");
  }

  for (const RenderCommand& command : frame.commands) {
    switch (command.type) {
      case RenderCommandType::kRect:
        window.DrawRect(command.rect, command.color);
        break;
      case RenderCommandType::kRRect:
        window.DrawRRect(command.rect, command.color, command.radius);
        break;
      case RenderCommandType::kText:
        window.DrawTextRun(command.text, {command.rect.left, command.rect.top}, command.font_size,
                           command.color, command.font_path);
        break;
      case RenderCommandType::kSave:
        window.Save();
        break;
      case RenderCommandType::kRestore:
        window.Restore();
        break;
      case RenderCommandType::kClipRect:
        window.ClipRect(command.rect);
        break;
    }
  }

  return window.EndFrame();
}

constexpr std::size_t kDroppableEventCapacity = 32;

}  // namespace

EngineEventChannel::EngineEventChannel(std::size_t control_capacity, std::size_t droppable_capacity)
    : controls_(control_capacity), droppables_(droppable_capacity) {}

auto EngineEventChannel::IsMove(const EngineEvent& event) noexcept -> bool {
  return event.type == EngineEventType::kPointer && event.pointer.action == PointerAction::kMove;
}

auto EngineEventChannel::PushDroppable(SequencedDroppable event) -> bool {
  if (!droppables_.TryPush(event)) {
    // Droppable events (pointer moves and frame notices) never displace a
    // control event; the newest one is lost when the small ring is full.
    dropped_events_.fetch_add(1, std::memory_order_relaxed);
  }
  return true;
}

auto EngineEventChannel::Push(EngineEvent event) -> bool {
  const std::uint64_t sequence = next_sequence_++;
  if (IsMove(event)) {
    return PushDroppable(
        SequencedDroppable{sequence, EngineEventType::kPointer, 0, event.pointer});
  }
  if (event.type == EngineEventType::kFramePresented) {
    // Advisory notice: the frame semaphore already signals replay completion.
    return PushDroppable(SequencedDroppable{sequence, EngineEventType::kFramePresented,
                                            event.frame_number, {}});
  }

  SequencedEvent sequenced;
  sequenced.sequence = sequence;
  sequenced.event = std::move(event);
  if (controls_.TryPush(std::move(sequenced))) {
    return true;
  }
  overflowed_.store(true, std::memory_order_release);
  return false;
}

auto EngineEventChannel::Pop(EngineEvent& event) -> bool {
  if (!has_staged_control_) {
    has_staged_control_ = controls_.TryPop(staged_control_);
  }
  if (!has_staged_droppable_) {
    has_staged_droppable_ = droppables_.TryPop(staged_droppable_);
  }

  if (has_staged_control_ &&
      (!has_staged_droppable_ || staged_control_.sequence < staged_droppable_.sequence)) {
    event = std::move(staged_control_.event);
    has_staged_control_ = false;
    return true;
  }
  if (has_staged_droppable_) {
    event = EngineEvent{};
    event.type = staged_droppable_.type;
    event.frame_number = staged_droppable_.frame_number;
    event.pointer = staged_droppable_.pointer;
    has_staged_droppable_ = false;
    return true;
  }
  if (overflowed_.load(std::memory_order_acquire) && !overflow_reported_) {
    overflow_reported_ = true;
    event = EngineEvent{};
    event.type = EngineEventType::kError;
    event.message.assign(OverflowMessage());
    return true;
  }
  return false;
}

auto EngineEventChannel::DroppedEvents() const noexcept -> std::uint64_t {
  return dropped_events_.load(std::memory_order_relaxed);
}

auto EngineEventChannel::Overflowed() const noexcept -> bool {
  return overflowed_.load(std::memory_order_acquire);
}

struct RenderThread::Impl {
  static constexpr std::uint64_t kNoFrameStarted = std::numeric_limits<std::uint64_t>::max();

  explicit Impl(std::shared_ptr<const Config> config)
      : config(config == nullptr ? std::make_shared<const Config>() : std::move(config)),
        frames(this->config->command_capacity),
        events(this->config->event_capacity, kDroppableEventCapacity) {}

  void Run(std::promise<bool> ready);
  auto Apply(EngineCommand command) -> bool;
  void PushEvent(EngineEvent event);
  void FailOnEventOverflow();
  void Publish(EngineEventType type, std::uint64_t frame_number);
  void PublishError(std::string message, std::uint64_t frame_number = 0);
  void PublishPointer(const PointerEvent& pointer);
  void PublishKey(const KeyEvent& key);
  void PublishResize(float width, float height, float dpi_scale);

  std::shared_ptr<const Config> config;
  NativeWindow window;
  SpscRingQueue<std::shared_ptr<Frame>> frames;
  EngineEventChannel events;
  Semaphore frame_submitted;
  Semaphore frame_presented;
  EngineStateMachine state_machine;
  std::thread thread;
  std::atomic<EngineState> state{EngineState::kCreated};
  std::atomic<bool> running{false};
  std::atomic<bool> stop{false};
  std::atomic<bool> event_overflow{false};
  // Frames accepted by Submit(). WaitFrame() compares this target with
  // frames_presented so an already-completed frame, a stale semaphore permit,
  // or a stop/fault wake-up cannot be mistaken for a completed frame.
  std::atomic<std::uint64_t> frames_submitted{0};
  // Frame number the render thread most recently began replaying, or
  // kNoFrameStarted. Diagnostic only; used to report whether a timed-out frame
  // was ever consumed.
  std::atomic<std::uint64_t> started_frame{kNoFrameStarted};
  std::atomic<std::uint64_t> frames_presented{0};
  // Frames whose replay or submit failed. A failed frame is never counted in
  // frames_presented and never has its in-flight claim cleared.
  std::atomic<std::uint64_t> frames_failed{0};
  // Logical DIP viewport and DPI scale of the native window, published by the
  // render thread and read by the UI thread after Start() and on kResize.
  std::atomic<float> viewport_width{0.0F};
  std::atomic<float> viewport_height{0.0F};
  std::atomic<float> dpi_scale{1.0F};
  int last_width = 0;
  int last_height = 0;
  float last_scale = 1.0F;
};

auto RenderThread::Impl::Apply(EngineCommand command) -> bool {
  const EngineTransition transition = state_machine.Handle(command);
  state.store(state_machine.State());
  if (!transition.accepted) {
    LOG(ERROR) << "engine rejected command " << static_cast<int>(command) << " in state "
               << EngineStateName(transition.from);
  }
  return transition.accepted;
}

void RenderThread::Impl::PushEvent(EngineEvent event) {
  if (!events.Push(std::move(event))) {
    FailOnEventOverflow();
  }
}

void RenderThread::Impl::FailOnEventOverflow() {
  if (event_overflow.exchange(true)) {
    return;
  }
  // Do not silently drop a control event: the event channel cannot deliver it,
  // so the engine fails closed and the UI thread is told through the channel's
  // synthesized kError.
  LOG(ERROR) << "engine control event queue is full; failing the engine instead of dropping a "
                "control event";
  (void)Apply(EngineCommand::kFault);
  stop.store(true);
  // Wake the UI thread if it is blocked on a frame this thread will no longer
  // present.
  frame_presented.Release();
  frame_submitted.Release();
}

void RenderThread::Impl::Publish(EngineEventType type, std::uint64_t frame_number) {
  EngineEvent event;
  event.type = type;
  event.frame_number = frame_number;
  PushEvent(std::move(event));
}

void RenderThread::Impl::PublishError(std::string message, std::uint64_t frame_number) {
  EngineEvent event;
  event.type = EngineEventType::kError;
  event.frame_number = frame_number;
  event.message = std::move(message);
  PushEvent(std::move(event));
}

void RenderThread::Impl::PublishPointer(const PointerEvent& pointer) {
  EngineEvent event;
  event.type = EngineEventType::kPointer;
  event.pointer = pointer;
  PushEvent(std::move(event));
}

void RenderThread::Impl::PublishKey(const KeyEvent& key) {
  EngineEvent event;
  event.type = EngineEventType::kKey;
  event.key = key;
  PushEvent(std::move(event));
}

void RenderThread::Impl::PublishResize(float width, float height, float dpi_scale_value) {
  EngineEvent event;
  event.type = EngineEventType::kResize;
  event.width = width;
  event.height = height;
  event.dpi_scale = dpi_scale_value;
  PushEvent(std::move(event));
}

void RenderThread::Impl::Run(std::promise<bool> ready) {
  // The render thread owns the native window and must close it on this thread
  // on every return path. The guard covers unexpected exits; the explicit
  // closes below also run before the ready promise is fulfilled so Start()
  // returns only after the window has been torn down (macOS teardown marshals
  // to the main thread, which Start() pumps while it waits).
  WindowCloser close_on_exit{&window};

  if (!Apply(EngineCommand::kStart) || !window.Create(static_cast<int>(config->window_width),
                                                      static_cast<int>(config->window_height),
                                                      config->window_title, config->font_path)) {
    LOG(ERROR) << "native window creation failed";
    (void)Apply(EngineCommand::kFault);
    PublishError("native window creation failed");
    window.Close();
    ready.set_value(false);
    return;
  }

  if (!Apply(EngineCommand::kSurfaceReady)) {
    (void)Apply(EngineCommand::kFault);
    PublishError("engine surface initialization failed");
    window.Close();
    ready.set_value(false);
    return;
  }
  last_width = window.Width();
  last_height = window.Height();
  last_scale = window.DpiScale();
  // Publish the logical viewport and DPI scale before Start() returns, so the
  // UI thread lays out the first frame at the size the window actually has.
  // The OS can clamp or adjust the physical window (work area, monitor DPI),
  // so this need not equal Config::window_width/height.
  const float initial_scale = last_scale;
  viewport_width.store(static_cast<float>(last_width) / initial_scale, std::memory_order_relaxed);
  viewport_height.store(static_cast<float>(last_height) / initial_scale, std::memory_order_relaxed);
  dpi_scale.store(initial_scale, std::memory_order_release);
  running.store(true);
  ready.set_value(true);
  LOG(INFO) << "render thread running at " << config->window_width << "x" << config->window_height
            << " logical DIPs (" << last_width << "x" << last_height << " physical, DPI scale "
            << initial_scale << ", " << EngineStateName(state.load()) << ")";

  std::vector<PointerEvent> input_events;
  std::vector<KeyEvent> key_events;
  input_events.reserve(32);
  key_events.reserve(16);

  while (!stop.load()) {
    input_events.clear();
    key_events.clear();
    if (!window.PollEvents(input_events, key_events)) {
      break;
    }
    for (std::size_t index = 0; index < input_events.size(); ++index) {
      if (input_events[index].action == PointerAction::kMove) {
        // Coalesce a run of moves to the latest position. The UI only needs the
        // final pointer location for this frame.
        while (index + 1 < input_events.size() &&
               input_events[index + 1].action == PointerAction::kMove) {
          ++index;
        }
      }
      PublishPointer(input_events[index]);
    }
    for (const KeyEvent& key : key_events) {
      PublishKey(key);
    }
    const int width = window.Width();
    const int height = window.Height();
    const float scale = window.DpiScale();
    if (width > 0 && height > 0 &&
        (width != last_width || height != last_height || scale != last_scale)) {
      last_width = width;
      last_height = height;
      last_scale = scale;
      // Widgets and Application work in logical DIPs; report the viewport as
      // physical client size divided by the current DPI scale. A scale change
      // alone still publishes (and repaints) even when the logical size holds.
      const float logical_width = static_cast<float>(width) / scale;
      const float logical_height = static_cast<float>(height) / scale;
      viewport_width.store(logical_width, std::memory_order_relaxed);
      viewport_height.store(logical_height, std::memory_order_relaxed);
      dpi_scale.store(scale, std::memory_order_relaxed);
      PublishResize(logical_width, logical_height, scale);
    }

    std::shared_ptr<Frame> frame;
    if (frames.TryPop(frame)) {
      // Publish the frame number before replay starts so the UI thread can tell
      // "never consumed" from "consumed but not finished" on a deadline miss.
      started_frame.store(frame->number, std::memory_order_release);
      const BackendStatus status = RenderFrame(window, *frame);
      if (!status.Ok()) {
        frames_failed.fetch_add(1, std::memory_order_acq_rel);
        // A failed frame is never retired or replaced: it stays in flight, the
        // engine fails closed, and the error event tells the UI thread why.
        const std::string message =
            std::format("frame {} backend error ({}): {}", frame->number,
                        BackendErrorCodeName(status.ErrorCode()), status.Message());
        LOG(ERROR) << "render thread " << message;
        (void)Apply(EngineCommand::kFault);
        PublishError(message, frame->number);
        stop.store(true);
        // Wake a UI thread waiting on this frame. WaitFrame checks the
        // completed counter and Running(), so this wake-up is never mistaken
        // for a completed frame.
        frame_presented.Release();
        frame_submitted.Release();
        break;
      }
      // Clear the in-flight claim before releasing the UI thread, so its next
      // BeginPass cannot race this marker.
      frame->MarkPresented();

      const std::uint64_t number = frames_presented.fetch_add(1) + 1;
      frame_presented.Release();
      Publish(EngineEventType::kFramePresented, number);
      continue;
    }

    // No frame is ready. Block until a frame is submitted, with a short timeout
    // so the native message loop and resize events remain responsive.
    (void)frame_submitted.TryAcquireFor(std::chrono::milliseconds(16));
  }

  // Converge every non-terminal state (running, suspended, initializing, or
  // created) to kStopping or kStopped before tearing down the native window.
  (void)BeginShutdown(state_machine);
  state.store(state_machine.State());
  std::shared_ptr<Frame> queued;
  while (frames.TryPop(queued)) {
    queued.reset();
  }
  window.Close();
  (void)FinishShutdown(state_machine);
  state.store(state_machine.State());
  const std::uint64_t dropped = events.DroppedEvents();
  if (dropped > 0) {
    LOG(WARNING) << "render thread dropped " << dropped
                 << " droppable engine events (pointer moves or frame notices)";
  }
  running.store(false);
  Publish(EngineEventType::kStopped, frames_presented.load());
}

RenderThread::RenderThread(std::shared_ptr<const Config> config)
    : impl_(std::make_unique<Impl>(std::move(config))) {}

RenderThread::~RenderThread() {
  if (impl_ == nullptr || !impl_->thread.joinable()) {
    return;
  }
  Stop();
  Wait();
}

void RenderThread::Wait() {
  if (impl_ == nullptr || !impl_->thread.joinable()) {
    return;
  }
  // Unbounded by contract: see the declaration in render_thread.cppm. Stop()
  // cannot interrupt a render thread blocked inside a native window or driver
  // call, so this loop and the join below can wait forever on a wedged driver.
  // There is no timeout or in-process escape; on macOS the platform main queue
  // is pumped while the render thread tears the window down.
  // The render thread releases the native window before it clears Running().
  // On macOS that release marshals to the main thread, so the joining thread
  // keeps pumping the platform main queue instead of blocking in join(). The
  // loop ends when the render thread has finished its teardown.
  while (impl_->running.load(std::memory_order_acquire)) {
    NativeWindow::PumpMainThread();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  impl_->thread.join();
}

auto RenderThread::Start() -> bool {
  if (impl_->thread.joinable()) {
    return true;
  }

  // The future synchronizes window creation with the render thread. On macOS
  // the main thread must pump the AppKit queue while it waits.
  std::promise<bool> ready;
  std::future<bool> future = ready.get_future();
  impl_->thread =
      std::thread([this, promise = std::move(ready)]() mutable { impl_->Run(std::move(promise)); });
  while (future.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready) {
    NativeWindow::PumpMainThread();
  }
  return future.get();
}

auto RenderThread::Submit(std::shared_ptr<Frame> frame) -> bool {
  if (frame == nullptr || impl_->stop.load() || impl_->state.load() != EngineState::kRunning) {
    return false;
  }
  if (!impl_->frames.TryPush(std::move(frame))) {
    return false;
  }
  impl_->frames_submitted.fetch_add(1, std::memory_order_release);
  impl_->frame_submitted.Release();
  return true;
}

void RenderThread::Stop() {
  if (impl_ == nullptr) {
    return;
  }
  impl_->stop.store(true);
  impl_->frame_submitted.Release();
  impl_->frame_presented.Release();
}

auto RenderThread::WaitFrame(std::chrono::milliseconds timeout) -> bool {
  const std::uint64_t submitted = impl_->frames_submitted.load(std::memory_order_acquire);
  // Wait for every submitted frame to complete; with nothing outstanding this
  // waits for at least one completed frame instead of returning immediately.
  const std::uint64_t target = std::max<std::uint64_t>(submitted, 1);
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  for (;;) {
    // Completion may have happened before this call. Counter comparison also
    // makes a stop/fault release (which completes no frame) return false.
    if (impl_->frames_presented.load(std::memory_order_acquire) >= target) {
      return true;
    }
    if (!impl_->running.load(std::memory_order_acquire)) {
      return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      return false;
    }
    auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    if (remaining <= std::chrono::milliseconds::zero()) {
      remaining = std::chrono::milliseconds(1);
    }
    // A wake-up only prompts a re-check of the counters and Running(): the
    // semaphore carries no payload and Stop() releases it without a frame.
    (void)impl_->frame_presented.TryAcquireFor(remaining);
  }
}

auto RenderThread::HasStartedFrame(std::uint64_t frame_number) const noexcept -> bool {
  return impl_ != nullptr && impl_->started_frame.load(std::memory_order_acquire) == frame_number;
}

auto RenderThread::FramesCompleted() const noexcept -> std::uint64_t {
  return impl_ == nullptr ? 0 : impl_->frames_presented.load(std::memory_order_acquire);
}

auto RenderThread::FramesFailed() const noexcept -> std::uint64_t {
  return impl_ == nullptr ? 0 : impl_->frames_failed.load(std::memory_order_acquire);
}

auto RenderThread::TryPopEvent(EngineEvent& event) -> bool {
  return impl_->events.Pop(event);
}

auto RenderThread::Running() const noexcept -> bool {
  return impl_->running.load();
}

auto RenderThread::DroppedEvents() const noexcept -> std::uint64_t {
  return impl_->events.DroppedEvents();
}

auto RenderThread::ViewportWidth() const noexcept -> float {
  return impl_ == nullptr ? 0.0F : impl_->viewport_width.load(std::memory_order_acquire);
}

auto RenderThread::ViewportHeight() const noexcept -> float {
  return impl_ == nullptr ? 0.0F : impl_->viewport_height.load(std::memory_order_acquire);
}

auto RenderThread::DpiScale() const noexcept -> float {
  return impl_ == nullptr ? 1.0F : impl_->dpi_scale.load(std::memory_order_acquire);
}

}  // namespace lume
