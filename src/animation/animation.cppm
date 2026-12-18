// Frame-driven animation controllers. Controllers are ticked once per frame by
// the UI loop; a controller can also be awaited from a UI coroutine.
module;

#include <cassert>

export module lume.animation;

import std;
import lume.foundation.scheduler;
import lume.foundation.task;

export namespace lume {

enum class Curve : std::uint8_t {
  kLinear,
  kEaseOut,
};

class AnimationAwaiter;

class AnimationController {
 public:
  AnimationController(float from, float to, std::chrono::milliseconds duration,
                      Curve curve = Curve::kLinear);
  ~AnimationController();

  AnimationController(const AnimationController&) = delete;
  AnimationController& operator=(const AnimationController&) = delete;
  AnimationController(AnimationController&&) = delete;
  AnimationController& operator=(AnimationController&&) = delete;

  // Starts the controller, or starts a new run after completion/cancellation.
  void Start();

  // Terminal cancel. A running controller stops where it is, marks itself
  // cancelled and finished, and wakes every waiting coroutine. Cancelled
  // controllers are removed by AnimationScheduler on its next tick. The
  // completion callback does not run for a cancellation; waiting coroutines
  // resume and can check IsCancelled().
  void Stop();

  // Returns true when the controller reached its end value or was cancelled.
  auto Advance(std::chrono::nanoseconds delta) -> bool;

  // Suspends the calling UI coroutine until this controller completes or is
  // cancelled. It returns immediately when the controller is already terminal.
  auto Wait() -> AnimationAwaiter;

  [[nodiscard]] auto Value() const noexcept -> float {
    return value_;
  }

  [[nodiscard]] auto IsRunning() const noexcept -> bool {
    return running_;
  }

  [[nodiscard]] auto IsFinished() const noexcept -> bool {
    return finished_;
  }

  [[nodiscard]] auto IsCancelled() const noexcept -> bool {
    return cancelled_;
  }

  // Pending animation waiters. Exposed for tests and diagnostics; the scheduler
  // prunes it when a CoroutineScheduler that owns a waiter is destroyed.
  [[nodiscard]] auto WaiterCount() const noexcept -> std::size_t {
    return waiters_.size();
  }

  void SetOnUpdate(std::function<void(float)> callback);
  void SetOnComplete(std::function<void()> callback);

 private:
  friend class AnimationAwaiter;

  struct Waiter {
    // The waiter is registered in the owning CoroutineScheduler. The scheduler
    // is only dereferenced while the liveness token is alive; destruction of
    // either side removes the record before the frame or scheduler goes away.
    CoroutineScheduler* scheduler = nullptr;
    std::weak_ptr<SchedulerLifetime> liveness;
    PromiseBase* promise = nullptr;
  };

  template <typename Promise>
  void AddWaiter(CoroutineScheduler* scheduler, std::coroutine_handle<Promise> handle);

  // Called by CoroutineScheduler during destruction to remove one waiter.
  static void HandleSchedulerDestroyed(void* context, PromiseBase& promise) noexcept;
  void RemoveWaiter(PromiseBase& promise) noexcept;
  void ResumeWaiters(std::vector<Waiter>& waiters) noexcept;

  float from_;
  float to_;
  std::chrono::nanoseconds duration_;
  std::chrono::nanoseconds elapsed_{0};
  Curve curve_;
  float value_;
  bool running_ = false;
  bool finished_ = false;
  bool cancelled_ = false;
  std::function<void(float)> on_update_;
  std::function<void()> on_complete_;
  std::vector<Waiter> waiters_;
};

template <typename Promise>
void AnimationController::AddWaiter(CoroutineScheduler* scheduler,
                                    std::coroutine_handle<Promise> handle) {
  static_assert(std::is_base_of_v<PromiseBase, Promise>);
  PromiseBase& promise = handle.promise();
  // Record first: push_back is the only operation that can throw. Registration
  // in the scheduler is intrusive and cannot fail.
  Waiter waiter;
  waiter.scheduler = scheduler;
  waiter.liveness = scheduler->Lifetime();
  waiter.promise = &promise;
  waiters_.push_back(waiter);
  scheduler->AddExternalWaiter(handle, &AnimationController::HandleSchedulerDestroyed, this);
}

class AnimationAwaiter {
 public:
  explicit AnimationAwaiter(AnimationController& controller) noexcept : controller_(&controller) {}

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return controller_->IsFinished();
  }

  template <typename Promise>
  auto await_suspend(std::coroutine_handle<Promise> handle) -> bool {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    CoroutineScheduler* scheduler = CoroutineScheduler::Current();
    assert(scheduler != nullptr && "AnimationController::Wait needs a running CoroutineScheduler");
    if (scheduler == nullptr || controller_ == nullptr) {
      // No scheduler owns this frame: do not park a waiter that nothing could
      // ever wake or clean up. The coroutine continues immediately.
      return false;
    }
    controller_->AddWaiter(scheduler, handle);
    return true;
  }

  void await_resume() const noexcept {}

 private:
  AnimationController* controller_;
};

inline auto AnimationController::Wait() -> AnimationAwaiter {
  return AnimationAwaiter{*this};
}

class AnimationScheduler {
 public:
  AnimationScheduler() = default;
  // Destroying the scheduler cancels every retained controller and wakes its
  // waiters before ownership is dropped.
  ~AnimationScheduler();

  AnimationScheduler(const AnimationScheduler&) = delete;
  AnimationScheduler& operator=(const AnimationScheduler&) = delete;

  void Add(std::shared_ptr<AnimationController> controller);

  // Returns true when at least one running controller advanced, which is the
  // signal the UI loop uses to paint a frame for an active animation. Finished
  // and cancelled controllers are removed at the end of the tick.
  [[nodiscard]] auto Tick(std::chrono::nanoseconds delta) -> bool;

  // Terminal cancel for every retained controller: each controller is stopped
  // (waking its waiters) and the scheduler drops its ownership immediately.
  // Completion callbacks do not run. Safe to call from a controller callback.
  void Clear();

  [[nodiscard]] auto Size() const noexcept -> std::size_t {
    return controllers_.size();
  }

 private:
  std::vector<std::shared_ptr<AnimationController>> controllers_;
  // Reused by Tick so ticking does not allocate a snapshot vector each frame.
  std::vector<std::shared_ptr<AnimationController>> tick_snapshot_;
};

}  // namespace lume
