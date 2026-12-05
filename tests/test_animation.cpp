import std;
import lume;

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

  std::println("test_animation: ok");
  return 0;
}
