module;

#include <algorithm>

module lume.animation;

import std;

namespace lume {
namespace {

auto ApplyCurve(Curve curve, float t) -> float {
  const float clamped = std::clamp(t, 0.0F, 1.0F);
  switch (curve) {
    case Curve::kLinear:
      return clamped;
    case Curve::kEaseOut: {
      const float inverse = 1.0F - clamped;
      return 1.0F - inverse * inverse * inverse;
    }
  }
  return clamped;
}

}  // namespace

AnimationController::AnimationController(float from, float to, std::chrono::milliseconds duration,
                                         Curve curve)
    : from_(from),
      to_(to),
      duration_(std::chrono::duration_cast<std::chrono::nanoseconds>(duration)),
      curve_(curve),
      value_(from) {}

void AnimationController::Start() {
  if (finished_) {
    finished_ = false;
    cancelled_ = false;
    elapsed_ = std::chrono::nanoseconds{0};
    value_ = from_;
  }
  running_ = true;
}

void AnimationController::Stop() {
  running_ = false;
  if (finished_) {
    // Already completed naturally or already cancelled: Stop is idempotent and
    // does not turn a natural completion into a cancellation.
    return;
  }
  cancelled_ = true;
  finished_ = true;
  auto waiters = std::move(waiters_);
  ResumeWaiters(waiters);
}

auto AnimationController::Advance(std::chrono::nanoseconds delta) -> bool {
  if (!running_ || finished_) {
    return finished_;
  }

  elapsed_ += delta;
  const float progress = duration_.count() <= 0 ? 1.0F
                                                : static_cast<float>(elapsed_.count()) /
                                                      static_cast<float>(duration_.count());
  const float curved = ApplyCurve(curve_, progress);
  value_ = from_ + (to_ - from_) * curved;
  if (on_update_) {
    // Snapshot the callback before invoking it: the callback may replace or
    // clear itself through SetOnUpdate, which destroys the member's old target
    // and its captures while the callback is still running. Invoke only the
    // local snapshot and never reach on_update_ through the old storage again.
    auto on_update = on_update_;
    on_update(value_);
  }
  // A callback may Stop the controller. Stop already woke the waiters and
  // marked the controller terminal, so Advance must not complete a second time.
  if (cancelled_ || finished_) {
    return true;
  }

  if (progress >= 1.0F) {
    finished_ = true;
    running_ = false;
    value_ = to_;
    // Move the waiter list and callback out before resuming or notifying:
    // either can destroy this controller or mutate the scheduler.
    auto waiters = std::move(waiters_);
    auto on_complete = std::move(on_complete_);
    ResumeWaiters(waiters);
    if (on_complete) {
      on_complete();
    }
    return true;
  }
  return false;
}

void AnimationController::RemoveWaiter(PromiseBase& promise) noexcept {
  std::erase_if(waiters_, [&promise](const Waiter& waiter) { return waiter.promise == &promise; });
}

void AnimationController::HandleSchedulerDestroyed(void* context, PromiseBase& promise) noexcept {
  if (context == nullptr) {
    return;
  }
  static_cast<AnimationController*>(context)->RemoveWaiter(promise);
}

void AnimationController::ResumeWaiters(std::vector<Waiter>& waiters) noexcept {
  for (const Waiter& waiter : waiters) {
    if (waiter.scheduler == nullptr || waiter.promise == nullptr) {
      continue;
    }
    // A destroyed scheduler has already pruned its waiters; the token check is
    // the last line of defence so a retained controller never dereferences a
    // freed scheduler or promise.
    if (waiter.liveness.expired()) {
      continue;
    }
    waiter.scheduler->Resume(*waiter.promise);
  }
}

AnimationController::~AnimationController() {
  // A controller must not leave coroutines suspended on a dead waiter. Cancel
  // any remaining waiters; a detached root frame is destroyed, and a frame
  // owned by a parent Task is released by that owner.
  auto waiters = std::move(waiters_);
  for (const Waiter& waiter : waiters) {
    if (waiter.scheduler == nullptr || waiter.promise == nullptr) {
      continue;
    }
    if (waiter.liveness.expired()) {
      continue;
    }
    waiter.scheduler->CancelExternalWaiter(*waiter.promise);
  }
}

void AnimationController::SetOnUpdate(std::function<void(float)> callback) {
  on_update_ = std::move(callback);
}

void AnimationController::SetOnComplete(std::function<void()> callback) {
  on_complete_ = std::move(callback);
}

AnimationScheduler::~AnimationScheduler() {
  Clear();
}

void AnimationScheduler::Add(std::shared_ptr<AnimationController> controller) {
  if (controller == nullptr) {
    return;
  }
  controller->Start();
  controllers_.push_back(std::move(controller));
}

auto AnimationScheduler::Tick(std::chrono::nanoseconds delta) -> bool {
  // A completion callback may add or clear controllers, so tick a snapshot.
  // Reusing the member buffer keeps the steady state free of allocations;
  // clearing it afterwards releases controllers removed by this tick.
  tick_snapshot_.assign(controllers_.begin(), controllers_.end());
  bool advanced = false;
  for (const auto& controller : tick_snapshot_) {
    if (controller != nullptr) {
      const bool was_running = controller->IsRunning();
      (void)controller->Advance(delta);
      advanced = advanced || was_running;
    }
  }
  tick_snapshot_.clear();
  std::erase_if(controllers_, [](const std::shared_ptr<AnimationController>& controller) {
    return controller == nullptr || controller->IsFinished();
  });
  return advanced;
}

void AnimationScheduler::Clear() {
  // Move ownership out first so callbacks that re-enter Clear see an empty
  // scheduler. Stopping each controller wakes its waiters while the controller
  // is still alive; the snapshot in Tick keeps callback controllers alive until
  // the tick ends.
  auto controllers = std::move(controllers_);
  controllers_.clear();
  for (const auto& controller : controllers) {
    if (controller != nullptr) {
      controller->Stop();
    }
  }
}

}  // namespace lume
