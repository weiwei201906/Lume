import std;
import lume;

namespace {

auto RunSequence(lume::AnimationController* const first, lume::AnimationController* const second,
                 int* const steps) -> lume::Task<void> {
  co_await first->Wait();
  ++*steps;
  co_await second->Wait();
  ++*steps;
}

}  // namespace

auto main() -> int {
  auto controller = std::make_shared<lume::AnimationController>(
      0.0F, 1.0F, std::chrono::milliseconds(100), lume::Curve::kLinear);
  float last_value = -1.0F;
  bool completed = false;
  controller->SetOnUpdate([&last_value](float value) { last_value = value; });
  controller->SetOnComplete([&completed] { completed = true; });

  lume::AnimationScheduler scheduler;
  scheduler.Add(controller);
  if (!controller->IsRunning()) {
    return 1;
  }

  scheduler.Tick(std::chrono::milliseconds(50));
  if (last_value <= 0.45F || last_value >= 0.55F) {
    return 1;
  }
  if (controller->IsFinished()) {
    return 1;
  }

  scheduler.Tick(std::chrono::milliseconds(60));
  if (!completed || !controller->IsFinished() || controller->Value() != 1.0F) {
    return 1;
  }
  if (scheduler.Size() != 0) {
    return 1;
  }

  lume::AnimationController first(0.0F, 1.0F, std::chrono::milliseconds(10));
  lume::AnimationController second(0.0F, 1.0F, std::chrono::milliseconds(10));
  lume::CoroutineScheduler coroutines;
  int steps = 0;  // NOLINT(misc-const-correctness): incremented by the coroutine
  coroutines.Schedule(RunSequence(&first, &second, &steps));
  coroutines.BeginFrame(std::chrono::nanoseconds{0});
  coroutines.RunReady(16);
  first.Start();
  second.Start();
  first.Advance(std::chrono::milliseconds(10));
  coroutines.BeginFrame(std::chrono::nanoseconds{1});
  coroutines.RunReady(16);
  if (steps != 1) {
    return 1;
  }
  second.Advance(std::chrono::milliseconds(10));
  coroutines.BeginFrame(std::chrono::nanoseconds{2});
  coroutines.RunReady(16);
  if (steps != 2) {
    return 1;
  }

  lume::AnimationScheduler reentrant;
  auto reentrant_controller =
      std::make_shared<lume::AnimationController>(0.0F, 1.0F, std::chrono::milliseconds(10));
  reentrant_controller->SetOnComplete([&reentrant] { reentrant.Clear(); });
  reentrant.Add(reentrant_controller);
  reentrant.Tick(std::chrono::milliseconds(20));
  if (!reentrant_controller->IsFinished() || reentrant.Size() != 0) {
    return 1;
  }

  controller->Start();
  if (!controller->IsRunning() || controller->IsFinished()) {
    return 1;
  }
  (void)controller->Advance(std::chrono::milliseconds(50));
  if (controller->Value() <= 0.0F || controller->Value() >= 1.0F) {
    return 1;
  }

  std::println("test_animation: ok");
  return 0;
}
