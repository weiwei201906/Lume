// The render thread: owns the native window and Tgfx context, consumes frame
// packets from the SPSC command queue, executes them through a coroutine task,
// and publishes completion events. The UI thread synchronizes on a semaphore
// released after each presented frame.
export module lume.engine.render;

import std;
import lume.config;
import lume.core;
import lume.engine.state;
import lume.foundation.ring_queue;
import lume.render;

export namespace lume {

enum class EngineEventType : std::uint8_t {
  kFramePresented,
  kStopped,
  kError,
  kPointer,
  kKey,
  kResize,
};

struct EngineEvent {
  EngineEventType type = EngineEventType::kFramePresented;
  std::uint64_t frame_number = 0;
  PointerEvent pointer;
  KeyEvent key;
  int width = 0;
  int height = 0;
  std::string message;
};

// Single-producer/single-consumer engine event channel.
//
// Control events (pointer down/up, keys, resize, error, stopped) are never
// dropped: they travel through a bounded ring and a full ring is a fault the
// producer must report, not a silent loss. Pointer moves and frame-presented
// notices travel through a second, droppable ring, so they can never take the
// slot a control event needs and a full droppable ring only loses those
// advisory events.
//
// Events from both rings carry one global sequence number so the consumer can
// merge them without letting a later move overtake an earlier control event.
// When the control ring overflows, Pop publishes one synthesized kError after
// the queued events so the UI thread always observes the failure.
class EngineEventChannel {
 public:
  EngineEventChannel(std::size_t control_capacity, std::size_t droppable_capacity);

  EngineEventChannel(const EngineEventChannel&) = delete;
  EngineEventChannel& operator=(const EngineEventChannel&) = delete;

  // Producer thread. Returns false only when a control event could not be
  // queued; the producer must fail the engine in that case.
  [[nodiscard]] auto Push(EngineEvent event) -> bool;

  // Consumer thread. Yields events in production order. After a control overflow
  // it yields a synthesized kError once the queued events are drained.
  [[nodiscard]] auto Pop(EngineEvent& event) -> bool;

  // Droppable events lost to a full ring (pointer moves and frame notices).
  [[nodiscard]] auto DroppedEvents() const noexcept -> std::uint64_t;

  [[nodiscard]] auto Overflowed() const noexcept -> bool;

  [[nodiscard]] static constexpr auto OverflowMessage() noexcept -> std::string_view {
    return "engine control event queue overflow";
  }

 private:
  struct SequencedEvent {
    std::uint64_t sequence = 0;
    EngineEvent event;
  };

  // A droppable event. The move position is only meaningful for kPointer.
  struct SequencedDroppable {
    std::uint64_t sequence = 0;
    EngineEventType type = EngineEventType::kPointer;
    PointerEvent pointer;
  };

  [[nodiscard]] static auto IsMove(const EngineEvent& event) noexcept -> bool;

  [[nodiscard]] auto PushDroppable(SequencedDroppable event) -> bool;

  SpscRingQueue<SequencedEvent> controls_;
  SpscRingQueue<SequencedDroppable> droppables_;
  std::uint64_t next_sequence_ = 0;  // Producer thread only.
  SequencedEvent staged_control_;
  SequencedDroppable staged_droppable_;
  bool has_staged_control_ = false;  // Consumer thread only.
  bool has_staged_droppable_ = false;
  bool overflow_reported_ = false;
  std::atomic<std::uint64_t> dropped_events_{0};
  std::atomic<bool> overflowed_{false};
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
  // Waits for the render thread to finish and joins it. Call Stop() first.
  // Pumps the platform main loop while waiting so macOS teardown can complete.
  void Wait();

  // Blocks until the render thread presents one frame or the timeout expires.
  auto WaitFrame(std::chrono::milliseconds timeout) -> bool;

  [[nodiscard]] auto TryPopEvent(EngineEvent& event) -> bool;
  [[nodiscard]] auto Running() const noexcept -> bool;
  [[nodiscard]] auto DroppedEvents() const noexcept -> std::uint64_t;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
