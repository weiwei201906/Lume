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

void RenderFrame(NativeWindow& window, const Frame& frame) {
  if (!window.BeginFrame(frame.clear_color)) {
    return;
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
                           command.color);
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

  window.EndFrame();
}

}  // namespace

struct RenderThread::Impl {
  explicit Impl(std::shared_ptr<const Config> config)
      : config(config == nullptr ? std::make_shared<const Config>() : std::move(config)),
        frames(this->config->command_capacity),
        events(this->config->event_capacity) {}

  void Run(std::promise<bool> ready);
  auto Apply(EngineCommand command) -> bool;
  void PushEvent(EngineEvent event);
  void Publish(EngineEventType type, std::uint64_t frame_number);
  void PublishError(std::string message);
  void PublishPointer(const PointerEvent& pointer);
  void PublishKey(const KeyEvent& key);
  void PublishResize(int width, int height);

  std::shared_ptr<const Config> config;
  NativeWindow window;
  SpscRingQueue<std::shared_ptr<Frame>> frames;
  SpscRingQueue<EngineEvent> events;
  Semaphore frame_submitted;
  Semaphore frame_presented;
  EngineStateMachine state_machine;
  std::thread thread;
  std::atomic<EngineState> state{EngineState::kCreated};
  std::atomic<bool> running{false};
  std::atomic<bool> stop{false};
  std::atomic<std::uint64_t> frames_presented{0};
  std::atomic<std::uint64_t> dropped_events{0};
  int last_width = 0;
  int last_height = 0;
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
  if (!events.TryPush(std::move(event))) {
    dropped_events.fetch_add(1, std::memory_order_relaxed);
  }
}

void RenderThread::Impl::Publish(EngineEventType type, std::uint64_t frame_number) {
  EngineEvent event;
  event.type = type;
  event.frame_number = frame_number;
  PushEvent(std::move(event));
}

void RenderThread::Impl::PublishError(std::string message) {
  EngineEvent event;
  event.type = EngineEventType::kError;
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

void RenderThread::Impl::PublishResize(int width, int height) {
  EngineEvent event;
  event.type = EngineEventType::kResize;
  event.width = width;
  event.height = height;
  PushEvent(std::move(event));
}

void RenderThread::Impl::Run(std::promise<bool> ready) {
  if (!Apply(EngineCommand::kStart) || !window.Create(static_cast<int>(config->window_width),
                                                      static_cast<int>(config->window_height),
                                                      config->window_title, config->font_path)) {
    LOG(ERROR) << "native window creation failed";
    (void)Apply(EngineCommand::kFault);
    PublishError("native window creation failed");
    ready.set_value(false);
    return;
  }

  if (!Apply(EngineCommand::kSurfaceReady)) {
    (void)Apply(EngineCommand::kFault);
    PublishError("engine surface initialization failed");
    ready.set_value(false);
    return;
  }
  running.store(true);
  ready.set_value(true);
  LOG(INFO) << "render thread running at " << config->window_width << "x" << config->window_height
            << " (" << EngineStateName(state.load()) << ")";
  last_width = window.Width();
  last_height = window.Height();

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
    if (width > 0 && height > 0 && (width != last_width || height != last_height)) {
      last_width = width;
      last_height = height;
      PublishResize(width, height);
    }

    std::shared_ptr<Frame> frame;
    if (frames.TryPop(frame)) {
      RenderFrame(window, *frame);

      const std::uint64_t number = frames_presented.fetch_add(1) + 1;
      frame_presented.Release();
      Publish(EngineEventType::kFramePresented, number);
      continue;
    }

    // No frame is ready. Block until a frame is submitted, with a short timeout
    // so the native message loop and resize events remain responsive.
    (void)frame_submitted.TryAcquireFor(std::chrono::milliseconds(16));
  }

  if (state_machine.State() == EngineState::kRunning) {
    (void)Apply(EngineCommand::kStop);
  }
  std::shared_ptr<Frame> queued;
  while (frames.TryPop(queued)) {
    queued.reset();
  }
  window.Close();
  if (state_machine.State() == EngineState::kStopping) {
    (void)Apply(EngineCommand::kFinish);
  }
  const std::uint64_t dropped = dropped_events.load(std::memory_order_relaxed);
  if (dropped > 0) {
    LOG(WARNING) << "render thread dropped " << dropped << " engine events";
  }
  running.store(false);
  Publish(EngineEventType::kStopped, frames_presented.load());
}

RenderThread::RenderThread(std::shared_ptr<const Config> config)
    : impl_(std::make_unique<Impl>(std::move(config))) {}

RenderThread::~RenderThread() {
  Stop();
  if (impl_ != nullptr && impl_->thread.joinable()) {
    impl_->thread.join();
  }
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
  return impl_->frame_presented.TryAcquireFor(timeout);
}

auto RenderThread::TryPopEvent(EngineEvent& event) -> bool {
  return impl_->events.TryPop(event);
}

auto RenderThread::Running() const noexcept -> bool {
  return impl_->running.load();
}

auto RenderThread::DroppedEvents() const noexcept -> std::uint64_t {
  return impl_->dropped_events.load(std::memory_order_relaxed);
}

}  // namespace lume
