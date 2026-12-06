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

  void Start();
  void Stop();

  // Returns true when the controller reached its end value.
  auto Advance(std::chrono::nanoseconds delta) -> bool;

  // Suspends the calling UI coroutine until this controller completes.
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

  void SetOnUpdate(std::function<void(float)> callback);
  void SetOnComplete(std::function<void()> callback);

 private:
  friend class AnimationAwaiter;

  struct Waiter {
    // The scheduler and promise must outlive the animation wait; the controller
    // removes the waiter on completion, and the awaiting Task owns the frame.
    CoroutineScheduler* scheduler = nullptr;
    PromiseBase* promise = nullptr;
  };

  void AddWaiter(CoroutineScheduler* scheduler, PromiseBase* promise);

  float from_;
  float to_;
  std::chrono::nanoseconds duration_;
  std::chrono::nanoseconds elapsed_{0};
  Curve curve_;
  float value_;
  bool running_ = false;
  bool finished_ = false;
  std::function<void(float)> on_update_;
  std::function<void()> on_complete_;
  std::vector<Waiter> waiters_;
};

class AnimationAwaiter {
 public:
  explicit AnimationAwaiter(AnimationController& controller) noexcept : controller_(&controller) {}

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return controller_->IsFinished();
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) {
    static_assert(std::is_base_of_v<PromiseBase, Promise>);
    auto* scheduler = CoroutineScheduler::Current();
    assert(scheduler != nullptr);
    PromiseBase& promise = handle.promise();
    PromiseBase::SchedulerNode& node = promise.Node();
    node.handle = handle;
    node.owner = &promise;
    controller_->AddWaiter(scheduler, &promise);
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
  void Add(std::shared_ptr<AnimationController> controller);

  // Returns true when at least one running controller advanced, which is the
  // signal the UI loop uses to paint a frame for an active animation.
  [[nodiscard]] auto Tick(std::chrono::nanoseconds delta) -> bool;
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
