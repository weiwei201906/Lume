// The render thread: owns the native window and Tgfx context, consumes frame
// packets from the SPSC command queue, replays their commands, and publishes
// completion events. The UI thread waits on a semaphore released after each
// frame replay completes; that is a GPU-submit/replay barrier, not a display
// presentation or vsync fence.
//
// A frame that fails to replay or submit is never reported as completed: the
// render thread counts it in FramesFailed(), publishes kError with the backend
// status message, fails the engine, and stops. Application::Run then returns
// nonzero instead of continuing with a dead backend.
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
  // Frame number for kFramePresented and the failing frame for kError;
  // kStopped carries the completed-frame count. Zero for non-frame events.
  std::uint64_t frame_number = 0;
  PointerEvent pointer;
  KeyEvent key;
  // Logical DIP viewport for kResize: the physical client size divided by
  // dpi_scale. kResize is published when the physical client size or the DPI
  // scale changes, so the same logical viewport is still reported after a
  // monitor DPI change.
  float width = 0.0F;
  float height = 0.0F;
  // Physical pixels per logical DIP at the time of kResize (1.0 = 96 DPI).
  float dpi_scale = 1.0F;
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
    // Frame number for kFramePresented; zero for kPointer moves.
    std::uint64_t frame_number = 0;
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
  //
  // Contract: Wait() is unbounded. It has no timeout, no cancellation, and no
  // in-process escape. Stop() only sets the stop flag and releases the frame
  // semaphores; it cannot interrupt a render thread blocked inside a native
  // window or graphics-driver call (a hung swap, fence, or GPU submit). If the
  // render thread never returns from such a call, this wait (and the join that
  // follows it) blocks indefinitely, and so do the RenderThread destructor and
  // Application::Run teardown. A truly wedged driver therefore needs process
  // termination or an external watchdog. Callers that cannot tolerate that
  // must bound the work they submit to the render thread.
  void Wait();

  // Blocks until the render thread has finished replaying and submitting the
  // frame handed to Submit() (ownership returned and in_flight cleared), or
  // until `timeout` expires. This is a replay-completion barrier, not a display
  // or vsync fence: EndFrame flushes and submits GPU work without waiting for
  // it to be presented on screen. A timeout of 0 checks without blocking.
  // Returns false when the deadline expires or the render thread stops before
  // completing the frame; it never reports a stop wake-up as a completed frame.
  auto WaitFrame(std::chrono::milliseconds timeout) -> bool;

  // True when the render thread has begun replaying the frame numbered
  // `frame_number` (Frame::number). Used to tell a stalled renderer that never
  // consumed a submitted frame from one that consumed it but did not finish
  // replaying within the deadline.
  [[nodiscard]] auto HasStartedFrame(std::uint64_t frame_number) const noexcept -> bool;

  // Frames whose replay and GPU submit completed (ownership returned). This
  // counts replay completion, not on-screen presentation.
  [[nodiscard]] auto FramesCompleted() const noexcept -> std::uint64_t;

  // Frames whose replay or submit failed. A failed frame is never counted in
  // FramesCompleted(); the render thread publishes kError with the backend
  // status message (and the frame number), fails the engine, and stops.
  [[nodiscard]] auto FramesFailed() const noexcept -> std::uint64_t;

  [[nodiscard]] auto TryPopEvent(EngineEvent& event) -> bool;
  [[nodiscard]] auto Running() const noexcept -> bool;
  [[nodiscard]] auto DroppedEvents() const noexcept -> std::uint64_t;

  // Logical DIP viewport (physical client size / DpiScale) and DPI scale of the
  // native window. Start() initializes them before it returns; afterwards each
  // kResize event carries the updated values. Before Start() they are 0 and
  // 1.0 respectively.
  [[nodiscard]] auto ViewportWidth() const noexcept -> float;
  [[nodiscard]] auto ViewportHeight() const noexcept -> float;
  [[nodiscard]] auto DpiScale() const noexcept -> float;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
