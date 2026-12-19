#include "test_support.h"

import std;
import lume;

namespace {

using namespace std::chrono_literals;

auto MakeController() -> std::shared_ptr<lume::AnimationController> {
  return std::make_shared<lume::AnimationController>(0.0F, 1.0F, 100ms, lume::Curve::kLinear);
}

// Clearing on_update_ from inside the callback destroys the callback object
// that is currently executing. Advance must invoke a snapshot, so the
// heap-allocated capture stays alive for the rest of the callback.
LUME_TEST(update_callback_can_clear_itself) {
  auto controller = MakeController();
  int calls = 0;
  float seen_value = -1.0F;
  std::string seen_after_clear;
  controller->SetOnUpdate(
      [&controller, &calls, &seen_value, &seen_after_clear,
       captured = std::make_shared<std::string>("heap-captured-state")](float value) {
        ++calls;
        seen_value = value;
        controller->SetOnUpdate(nullptr);
        // The member callback was just destroyed and its capture was the last
        // owner of the string; read it through the snapshot's copy.
        seen_after_clear = *captured;
      });

  controller->Start();
  LUME_CHECK(!controller->Advance(50ms));
  LUME_CHECK_EQ(calls, 1);
  LUME_CHECK_EQ(seen_value, 0.5F);
  LUME_CHECK_EQ(seen_after_clear, std::string{"heap-captured-state"});
  LUME_CHECK(controller->IsRunning());
  LUME_CHECK(!controller->IsFinished());
  LUME_CHECK(!controller->IsCancelled());
  LUME_CHECK_EQ(controller->Value(), 0.5F);

  // A cleared callback stays cleared: later ticks only finish the animation.
  LUME_CHECK(controller->Advance(60ms));
  LUME_CHECK_EQ(calls, 1);
  LUME_CHECK_EQ(controller->Value(), 1.0F);
  LUME_CHECK(controller->IsFinished());
  LUME_CHECK(!controller->IsCancelled());
}

// Replacing on_update_ from inside the old callback destroys the member's old
// target. The old callback must keep working through its snapshot, and the
// replacement must take over from the next tick.
LUME_TEST(update_callback_can_replace_itself) {
  auto controller = MakeController();
  int first_calls = 0;
  int second_calls = 0;
  std::string first_seen_after_replace;
  std::string second_seen;

  controller->SetOnUpdate(
      [&controller, &first_calls, &second_calls, &first_seen_after_replace, &second_seen,
       first_capture = std::make_shared<std::string>("first-generation"),
       second_capture = std::make_shared<std::string>("second-generation")](float) {
        ++first_calls;
        controller->SetOnUpdate([&second_calls, &second_seen, second_capture](float) {
          ++second_calls;
          second_seen = *second_capture;
        });
        // The old callback object was destroyed by SetOnUpdate, taking its
        // heap capture with it; the snapshot's copy must still be alive here.
        first_seen_after_replace = *first_capture;
      });

  controller->Start();
  LUME_CHECK(!controller->Advance(25ms));
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(second_calls, 0);
  LUME_CHECK_EQ(first_seen_after_replace, std::string{"first-generation"});
  LUME_CHECK_EQ(controller->Value(), 0.25F);

  // The replacement installed during the first tick runs from the next tick.
  LUME_CHECK(!controller->Advance(25ms));
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(second_calls, 1);
  LUME_CHECK_EQ(second_seen, std::string{"second-generation"});
  LUME_CHECK_EQ(controller->Value(), 0.5F);

  // The replacement persists across further ticks.
  LUME_CHECK(!controller->Advance(25ms));
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(second_calls, 2);
  LUME_CHECK_EQ(controller->Value(), 0.75F);
}

// Replacing on_update_ on the final tick must not disturb completion: the
// snapshot runs once, on_complete runs once, and the new callback never runs.
LUME_TEST(update_callback_replacement_preserves_completion) {
  auto controller = MakeController();
  int first_calls = 0;
  int second_calls = 0;
  int completions = 0;
  std::string seen_after_replace;
  controller->SetOnUpdate([&controller, &first_calls, &second_calls, &seen_after_replace,
                           captured = std::make_shared<std::string>("completion-state")](float) {
    ++first_calls;
    controller->SetOnUpdate([&second_calls](float) { ++second_calls; });
    seen_after_replace = *captured;
  });
  controller->SetOnComplete([&completions] { ++completions; });

  controller->Start();
  LUME_CHECK(controller->Advance(100ms));
  LUME_CHECK(controller->IsFinished());
  LUME_CHECK(!controller->IsRunning());
  LUME_CHECK(!controller->IsCancelled());
  LUME_CHECK_EQ(controller->Value(), 1.0F);
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(second_calls, 0);
  LUME_CHECK_EQ(seen_after_replace, std::string{"completion-state"});
  LUME_CHECK_EQ(completions, 1);

  // A finished controller stays terminal and runs neither callback again.
  LUME_CHECK(controller->Advance(100ms));
  LUME_CHECK_EQ(second_calls, 0);
  LUME_CHECK_EQ(completions, 1);
}

// Replacing the callback and stopping in the same tick keeps Stop terminal:
// the replacement does not run until an explicit restart, the completion
// callback is suppressed, and the old callback can still read its capture.
LUME_TEST(update_callback_can_replace_and_stop) {
  auto controller = MakeController();
  int first_calls = 0;
  int replacement_calls = 0;
  int completions = 0;
  std::string seen_after_stop;
  controller->SetOnUpdate([&controller, &first_calls, &replacement_calls, &seen_after_stop,
                           captured = std::make_shared<std::string>("stopped-state")](float) {
    ++first_calls;
    controller->SetOnUpdate([&replacement_calls](float) { ++replacement_calls; });
    controller->Stop();
    seen_after_stop = *captured;
  });
  controller->SetOnComplete([&completions] { ++completions; });

  controller->Start();
  LUME_CHECK(controller->Advance(50ms));
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(replacement_calls, 0);
  LUME_CHECK_EQ(completions, 0);
  LUME_CHECK(controller->IsCancelled());
  LUME_CHECK(controller->IsFinished());
  LUME_CHECK(!controller->IsRunning());
  LUME_CHECK_EQ(seen_after_stop, std::string{"stopped-state"});
  const float stopped_value = controller->Value();
  LUME_CHECK_EQ(stopped_value, 0.5F);

  LUME_CHECK(controller->Advance(100ms));
  LUME_CHECK_EQ(controller->Value(), stopped_value);
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(replacement_calls, 0);
  LUME_CHECK_EQ(completions, 0);

  // The replacement is the installed callback and runs after a restart.
  controller->Start();
  LUME_CHECK(!controller->Advance(25ms));
  LUME_CHECK_EQ(first_calls, 1);
  LUME_CHECK_EQ(replacement_calls, 1);
  LUME_CHECK_EQ(completions, 0);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
