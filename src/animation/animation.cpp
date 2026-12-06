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
    elapsed_ = std::chrono::nanoseconds{0};
    value_ = from_;
  }
  running_ = true;
}

void AnimationController::Stop() {
  running_ = false;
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
    on_update_(value_);
  }

  if (progress >= 1.0F) {
    finished_ = true;
    running_ = false;
    value_ = to_;
    // Move the waiter list and callback out before resuming or notifying:
    // either can destroy this controller or mutate the scheduler.
    auto waiters = std::move(waiters_);
    auto on_complete = std::move(on_complete_);
    for (const Waiter& waiter : waiters) {
      if (waiter.scheduler != nullptr && waiter.promise != nullptr) {
        waiter.scheduler->Resume(*waiter.promise);
      }
    }
    if (on_complete) {
      on_complete();
    }
    return true;
  }
  return false;
}

void AnimationController::AddWaiter(CoroutineScheduler* scheduler, PromiseBase* promise) {
  if (scheduler != nullptr && promise != nullptr) {
    waiters_.push_back(Waiter{scheduler, promise});
  }
}

void AnimationController::SetOnUpdate(std::function<void(float)> callback) {
  on_update_ = std::move(callback);
}

void AnimationController::SetOnComplete(std::function<void()> callback) {
  on_complete_ = std::move(callback);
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
  controllers_.clear();
}

}  // namespace lume
