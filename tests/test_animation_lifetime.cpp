import std;
import lume;

namespace {

using namespace std::chrono_literals;

auto WaitAndRecord(std::shared_ptr<lume::AnimationController> controller, bool* resumed,
                   bool* cancelled) -> lume::Task<void> {
  co_await controller->Wait();
  *resumed = true;
  *cancelled = controller->IsCancelled();
}

auto WaitWithObserver(std::shared_ptr<lume::AnimationController> controller,
                      std::weak_ptr<int>* observer) -> lume::Task<void> {
  auto guard = std::make_shared<int>(7);
  *observer = guard;
  co_await controller->Wait();
}

// Deliberately keeps only a raw controller pointer: the controller is destroyed
// while this coroutine is suspended, so the frame must not keep it alive.
auto WaitRawWithObserver(lume::AnimationController* controller, std::weak_ptr<int>* observer)
    -> lume::Task<void> {
  auto guard = std::make_shared<int>(17);
  *observer = guard;
  co_await controller->Wait();
}

auto InnerWait(std::shared_ptr<lume::AnimationController> controller) -> lume::Task<void> {
  co_await controller->Wait();
}

auto InnerWaitWithObserver(std::shared_ptr<lume::AnimationController> controller,
                           std::weak_ptr<int>* inner_observer) -> lume::Task<void> {
  auto guard = std::make_shared<int>(11);
  *inner_observer = guard;
  co_await controller->Wait();
}

auto OuterWaitWithObserver(std::shared_ptr<lume::AnimationController> controller,
                           std::weak_ptr<int>* outer_observer, std::weak_ptr<int>* inner_observer)
    -> lume::Task<void> {
  auto guard = std::make_shared<int>(13);
  *outer_observer = guard;
  co_await InnerWaitWithObserver(controller, inner_observer);
}

auto WaitNested(std::shared_ptr<lume::AnimationController> controller, bool* resumed)
    -> lume::Task<void> {
  co_await InnerWait(controller);
  *resumed = true;
}

auto WaitAndIncrement(std::shared_ptr<lume::AnimationController> controller, int* resumed)
    -> lume::Task<void> {
  co_await controller->Wait();
  ++*resumed;
}

auto MakeController() -> std::shared_ptr<lume::AnimationController> {
  return std::make_shared<lume::AnimationController>(0.0F, 1.0F, 100ms, lume::Curve::kLinear);
}

// Scheduler destruction must destroy the pending handler frame and prune the
// controller's waiter record. The retained controller can then tick to
// completion without touching the freed scheduler or promise.
auto TestSchedulerDestructionPrunesWaiter() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);

  std::weak_ptr<int> observer;
  {
    lume::CoroutineScheduler coroutines;
    coroutines.Schedule(WaitWithObserver(controller, &observer));
    coroutines.BeginFrame(0ns);
    coroutines.RunReady(16);
    if (observer.expired() || controller->WaiterCount() != 1) {
      return false;
    }
  }

  if (!observer.expired() || controller->WaiterCount() != 0) {
    return false;
  }
  animations.Tick(200ms);
  return controller->IsFinished() && !controller->IsCancelled() && controller->WaiterCount() == 0;
}

// A nested task chain: the animation waiter is the non-detached child, while
// the detached root owns it. Scheduler destruction must tear down the whole
// chain, not just the direct waiter.
auto TestSchedulerDestructionNestedWaiter() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);

  std::weak_ptr<int> outer_observer;
  std::weak_ptr<int> inner_observer;
  {
    lume::CoroutineScheduler coroutines;
    coroutines.Schedule(OuterWaitWithObserver(controller, &outer_observer, &inner_observer));
    coroutines.BeginFrame(0ns);
    coroutines.RunReady(16);
    if (outer_observer.expired() || inner_observer.expired() || controller->WaiterCount() != 1) {
      return false;
    }
  }

  if (!outer_observer.expired() || !inner_observer.expired() || controller->WaiterCount() != 0) {
    return false;
  }
  animations.Tick(200ms);
  return controller->IsFinished() && !controller->IsCancelled();
}

// A nested waiter resumes normally when its controller completes; the scheduler
// must not touch the child frame after the parent's Task::Awaiter releases it.
auto TestNestedWaiterResumes() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);

  bool resumed = false;
  lume::CoroutineScheduler coroutines;
  coroutines.Schedule(WaitNested(controller, &resumed));
  coroutines.BeginFrame(0ns);
  coroutines.RunReady(16);
  if (resumed || controller->WaiterCount() != 1) {
    return false;
  }

  animations.Tick(200ms);
  if (!controller->IsFinished() || controller->WaiterCount() != 0) {
    return false;
  }
  coroutines.BeginFrame(1ns);
  coroutines.RunReady(16);
  return resumed;
}

// Multiple coroutines may await the same controller; completion wakes all of
// them and leaves no waiter records behind.
auto TestMultipleWaitersResume() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);

  int resumed = 0;
  lume::CoroutineScheduler coroutines;
  coroutines.Schedule(WaitAndIncrement(controller, &resumed));
  coroutines.Schedule(WaitAndIncrement(controller, &resumed));
  coroutines.BeginFrame(0ns);
  coroutines.RunReady(16);
  if (resumed != 0 || controller->WaiterCount() != 2) {
    return false;
  }

  animations.Tick(200ms);
  if (!controller->IsFinished() || controller->WaiterCount() != 0) {
    return false;
  }
  coroutines.BeginFrame(1ns);
  coroutines.RunReady(16);
  return resumed == 2;
}

// Stop is a terminal cancel: the value stops changing, the controller is
// removed on the next tick, and the scheduler releases its ownership so a weak
// observer expires.
auto TestStopCancelsAndExpires() -> bool {
  std::weak_ptr<lume::AnimationController> observer;
  {
    auto controller = MakeController();
    observer = controller;
    lume::AnimationScheduler animations;
    animations.Add(controller);

    animations.Tick(50ms);
    if (controller->IsFinished()) {
      return false;
    }
    const float value_at_stop = controller->Value();
    controller->Stop();
    if (!controller->IsCancelled() || !controller->IsFinished() || controller->IsRunning()) {
      return false;
    }
    if (controller->Value() != value_at_stop || animations.Size() != 1) {
      return false;
    }
    // Stop is idempotent and does not resurrect or complete the animation.
    controller->Stop();
    if (!controller->IsCancelled() || controller->Value() != value_at_stop) {
      return false;
    }
    const bool advanced = animations.Tick(50ms);
    if (advanced || animations.Size() != 0) {
      return false;
    }
  }
  return observer.expired();
}

// Cancelled controllers are erased on the next tick, so a stream of cancelled
// animations cannot accumulate in the scheduler.
auto TestCancelledControllersDoNotAccumulate() -> bool {
  lume::AnimationScheduler animations;
  std::vector<std::weak_ptr<lume::AnimationController>> observers;
  for (int index = 0; index < 64; ++index) {
    auto controller = MakeController();
    observers.push_back(controller);
    animations.Add(controller);
    controller->Stop();
    animations.Tick(16ms);
    if (animations.Size() != 0) {
      return false;
    }
  }
  return std::all_of(
      observers.begin(), observers.end(),
      [](const std::weak_ptr<lume::AnimationController>& observer) { return observer.expired(); });
}

// Stop wakes a waiting coroutine once and the controller is gone from the
// scheduler after the next tick.
auto TestStopWakesWaiter() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);

  bool resumed = false;
  bool cancelled = false;
  lume::CoroutineScheduler coroutines;
  coroutines.Schedule(WaitAndRecord(controller, &resumed, &cancelled));
  coroutines.BeginFrame(0ns);
  coroutines.RunReady(16);
  if (resumed || controller->WaiterCount() != 1) {
    return false;
  }

  controller->Stop();
  if (!controller->IsCancelled() || controller->WaiterCount() != 0) {
    return false;
  }
  if (animations.Tick(16ms) || animations.Size() != 0) {
    return false;
  }

  coroutines.BeginFrame(1ns);
  coroutines.RunReady(16);
  return resumed && cancelled;
}

// Start after Stop begins a new run; cancellation is terminal only for the
// cancelled run.
auto TestRestartAfterCancellation() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);
  controller->Stop();
  controller->Start();
  if (!controller->IsRunning() || controller->IsCancelled() || controller->IsFinished()) {
    return false;
  }
  if (!animations.Tick(50ms)) {
    return false;
  }
  return controller->IsRunning() && !controller->IsFinished() && controller->Value() > 0.0F &&
         controller->Value() < 1.0F;
}

// AnimationScheduler::Clear cancels every retained controller, wakes its
// waiters, drops ownership immediately, and leaves the waiter's controller alive
// for the resumed coroutine.
auto TestClearCancelsAndWakes() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);

  bool resumed = false;
  bool cancelled = false;
  lume::CoroutineScheduler coroutines;
  coroutines.Schedule(WaitAndRecord(controller, &resumed, &cancelled));
  coroutines.BeginFrame(0ns);
  coroutines.RunReady(16);

  animations.Clear();
  if (animations.Size() != 0 || !controller->IsCancelled() || !controller->IsFinished() ||
      controller->WaiterCount() != 0) {
    return false;
  }
  coroutines.BeginFrame(1ns);
  coroutines.RunReady(16);
  return resumed && cancelled;
}

// A completion callback may call Clear. The controller that completed naturally
// must not be reclassified as cancelled.
auto TestClearFromCompletionCallback() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  bool observed_cancelled = false;
  controller->SetOnComplete([&animations, &controller, &observed_cancelled] {
    observed_cancelled = controller->IsCancelled();
    animations.Clear();
  });
  animations.Add(controller);

  animations.Tick(200ms);
  return !observed_cancelled && controller->IsFinished() && !controller->IsCancelled() &&
         animations.Size() == 0;
}

// Stop from an update callback is a terminal cancel: Advance must not complete
// the controller a second time, and no further value changes may occur.
auto TestStopFromUpdateCallback() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  bool stopped = false;
  controller->SetOnUpdate([&controller, &stopped](float /*value*/) {
    if (!stopped) {
      stopped = true;
      controller->Stop();
    }
  });
  animations.Add(controller);

  animations.Tick(10ms);
  if (!stopped || !controller->IsCancelled() || !controller->IsFinished() ||
      animations.Size() != 0) {
    return false;
  }
  const float value_at_stop = controller->Value();
  animations.Tick(1000ms);
  return controller->Value() == value_at_stop && animations.Size() == 0;
}

// Clear from an update callback is safe while Tick is iterating its snapshot:
// every retained controller is cancelled and the scheduler is empty afterwards.
auto TestClearFromUpdateCallback() -> bool {
  auto first = MakeController();
  auto second = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(first);
  animations.Add(second);
  bool cleared = false;
  first->SetOnUpdate([&animations, &cleared](float /*value*/) {
    if (!cleared) {
      cleared = true;
      animations.Clear();
    }
  });

  animations.Tick(10ms);
  return cleared && animations.Size() == 0 && first->IsCancelled() && first->IsFinished() &&
         second->IsCancelled() && second->IsFinished();
}

// Stopping a naturally completed controller is a no-op and must not reclassify
// the completion as a cancellation.
auto TestStopAfterCompletion() -> bool {
  auto controller = MakeController();
  lume::AnimationScheduler animations;
  animations.Add(controller);
  animations.Tick(200ms);
  if (!controller->IsFinished() || controller->IsCancelled()) {
    return false;
  }
  controller->Stop();
  return controller->IsFinished() && !controller->IsCancelled() && animations.Size() == 0;
}

// Destroying the AnimationScheduler itself cancels retained controllers and
// wakes their waiters before ownership is dropped.
auto TestSchedulerDestructorCancelsAndWakes() -> bool {
  auto controller = MakeController();
  bool resumed = false;
  bool cancelled = false;
  lume::CoroutineScheduler coroutines;
  {
    lume::AnimationScheduler animations;
    animations.Add(controller);
    coroutines.Schedule(WaitAndRecord(controller, &resumed, &cancelled));
    coroutines.BeginFrame(0ns);
    coroutines.RunReady(16);
    if (controller->WaiterCount() != 1) {
      return false;
    }
  }

  if (!controller->IsCancelled() || controller->WaiterCount() != 0) {
    return false;
  }
  coroutines.BeginFrame(1ns);
  coroutines.RunReady(16);
  return resumed && cancelled;
}

// Dropping the last controller reference while a coroutine waits cancels the
// waiter: the detached coroutine frame is destroyed instead of being left
// suspended forever.
auto TestControllerDestructionCancelsWaiter() -> bool {
  lume::CoroutineScheduler coroutines;
  std::weak_ptr<int> observer;
  {
    auto controller = MakeController();
    controller->Start();
    coroutines.Schedule(WaitRawWithObserver(controller.get(), &observer));
    coroutines.BeginFrame(0ns);
    coroutines.RunReady(16);
    if (observer.expired() || controller->WaiterCount() != 1) {
      return false;
    }
  }
  return observer.expired();
}

}  // namespace

auto main() -> int {
  if (!TestSchedulerDestructionPrunesWaiter() || !TestSchedulerDestructionNestedWaiter() ||
      !TestNestedWaiterResumes() || !TestMultipleWaitersResume() || !TestStopCancelsAndExpires() ||
      !TestCancelledControllersDoNotAccumulate() || !TestStopWakesWaiter() ||
      !TestRestartAfterCancellation() || !TestClearCancelsAndWakes() ||
      !TestClearFromCompletionCallback() || !TestStopFromUpdateCallback() ||
      !TestClearFromUpdateCallback() || !TestStopAfterCompletion() ||
      !TestSchedulerDestructorCancelsAndWakes() || !TestControllerDestructionCancelsWaiter()) {
    return 1;
  }

  std::println("test_animation_lifetime: ok");
  return 0;
}
