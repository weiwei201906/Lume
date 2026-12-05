module;

#include <glog/logging.h>

module lume.engine.render;

import std;
import lume.config;
import lume.embedder;
import lume.engine.state;
import lume.foundation.ring_queue;
import lume.foundation.scheduler;
import lume.foundation.semaphore;
import lume.foundation.task;
import lume.render;

namespace lume {
namespace {

auto RenderFrameTask(NativeWindow& window, std::shared_ptr<Frame> frame) -> Task<void> {
  if (!window.BeginFrame(frame->clear_color)) {
    co_return;
  }

  for (const RenderCommand& command : frame->commands) {
    switch (command.type) {
      case RenderCommandType::kRect:
        window.DrawRect(command.rect, command.color);
        break;
      case RenderCommandType::kRRect:
        window.DrawRRect(command.rect, command.color, command.radius);
        break;
      case RenderCommandType::kText:
        window.DrawTextRun(command.text, command.text_origin, command.font_size, command.color);
        break;
    }
  }

  window.EndFrame();
  co_return;
}

}  // namespace

struct RenderThread::Impl {
  explicit Impl(std::shared_ptr<const Config> config)
      : config(config == nullptr ? std::make_shared<const Config>() : std::move(config)),
        frames(this->config->command_capacity),
        events(this->config->event_capacity) {}

  void Run(std::promise<bool> ready);
  void Publish(EngineEventType type, std::uint64_t frame_number);
  void PublishPointer(const PointerEvent& pointer);
  void PublishKey(const KeyEvent& key);
  void PublishResize(int width, int height);

  std::shared_ptr<const Config> config;
  NativeWindow window;
  SpscRingQueue<std::shared_ptr<Frame>> frames;
  SpscRingQueue<EngineEvent> events;
  Semaphore frame_submitted;
  Semaphore frame_presented;
  CoroutineScheduler render_scheduler;
  EngineStateMachine state_machine;
  std::thread thread;
  std::atomic<EngineState> state{EngineState::kCreated};
  std::atomic<bool> running{false};
  std::atomic<bool> stop{false};
  std::atomic<std::uint64_t> frames_presented{0};
  int last_width = 0;
  int last_height = 0;
};

void RenderThread::Impl::Publish(EngineEventType type, std::uint64_t frame_number) {
  EngineEvent event;
  event.type = type;
  event.frame_number = frame_number;
  (void)events.TryPush(event);
}

void RenderThread::Impl::PublishPointer(const PointerEvent& pointer) {
  EngineEvent event;
  event.type = EngineEventType::kPointer;
  event.pointer = pointer;
  (void)events.TryPush(event);
}

void RenderThread::Impl::PublishKey(const KeyEvent& key) {
  EngineEvent event;
  event.type = EngineEventType::kKey;
  event.key = key;
  (void)events.TryPush(event);
}

void RenderThread::Impl::PublishResize(int width, int height) {
  EngineEvent event;
  event.type = EngineEventType::kResize;
  event.width = width;
  event.height = height;
  (void)events.TryPush(event);
}

void RenderThread::Impl::Run(std::promise<bool> ready) {
  const EngineTransition started = state_machine.Handle(EngineCommand::kStart);
  state.store(state_machine.State());

  if (!started.accepted || !window.Create(config->window_width, config->window_height,
                                          config->window_title, config->font_path)) {
    LOG(ERROR) << "native window creation failed";
    (void)state_machine.Handle(EngineCommand::kFault);
    state.store(state_machine.State());
    Publish(EngineEventType::kError, 0);
    ready.set_value(false);
    return;
  }

  (void)state_machine.Handle(EngineCommand::kSurfaceReady);
  state.store(state_machine.State());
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
    for (const PointerEvent& pointer : input_events) {
      PublishPointer(pointer);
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
      const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
      render_scheduler.BeginFrame(std::chrono::nanoseconds{now});
      render_scheduler.Schedule(RenderFrameTask(window, std::move(frame)));
      (void)render_scheduler.RunReady(1);

      const std::uint64_t number = frames_presented.fetch_add(1) + 1;
      frame_presented.Release();
      Publish(EngineEventType::kFramePresented, number);
      continue;
    }

    // No frame is ready. Wait for one, but wake up often enough to keep the
    // native message loop responsive.
    (void)frame_submitted.TryAcquireFor(std::chrono::milliseconds(8));
  }

  if (state_machine.State() == EngineState::kRunning) {
    (void)state_machine.Handle(EngineCommand::kStop);
    state.store(state_machine.State());
  }
  window.Close();
  if (state_machine.State() == EngineState::kStopping) {
    (void)state_machine.Handle(EngineCommand::kFinish);
  }
  state.store(state_machine.State());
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

  std::promise<bool> ready;
  std::future<bool> future = ready.get_future();
  impl_->thread =
      std::thread([this, promise = std::move(ready)]() mutable { impl_->Run(std::move(promise)); });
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

}  // namespace lume
