// The render thread: owns the native window and Tgfx context, consumes frame
// packets from the SPSC command queue, executes them through a coroutine task,
// and publishes completion events. The UI thread synchronizes on a semaphore
// released after each presented frame.
export module lume.engine.render;

import std;
import lume.config;
import lume.engine.state;
import lume.render;

export namespace lume {

enum class EngineEventType : std::uint8_t {
  kReady,
  kFramePresented,
  kStopped,
  kError,
};

struct EngineEvent {
  EngineEventType type = EngineEventType::kReady;
  EngineState state = EngineState::kCreated;
  std::uint64_t frame_number = 0;
};

class RenderThread {
 public:
  explicit RenderThread(std::shared_ptr<const Config> config);
  ~RenderThread();

  RenderThread(const RenderThread&) = delete;
  RenderThread& operator=(const RenderThread&) = delete;

  auto Start() -> bool;
  auto Submit(std::shared_ptr<Frame> frame) -> bool;
  void Stop();

  // Blocks until the render thread presents one frame or the timeout expires.
  auto WaitFrame(std::chrono::milliseconds timeout) -> bool;

  [[nodiscard]] auto TryPopEvent(EngineEvent& event) -> bool;
  [[nodiscard]] auto Running() const noexcept -> bool;
  [[nodiscard]] auto State() const noexcept -> EngineState;
  [[nodiscard]] auto FramesPresented() const noexcept -> std::uint64_t;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
