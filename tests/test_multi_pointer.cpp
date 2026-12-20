// Multi-pointer routing (#71): capture and click targets are tracked per
// pointer id, a new down on one pointer does not cancel another pointer's
// gesture, two GestureDetectors can drag simultaneously, and a detector ignores
// events for pointers it is not tracking.
#include "test_support.h"

import std;
import lume;

namespace {

auto MakePointer(lume::PointerAction action, float x, float y, std::uint32_t pointer_id = 0)
    -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  event.pointer_id = pointer_id;
  return event;
}

struct StackedCards {
  std::shared_ptr<lume::Column> root;
  std::shared_ptr<lume::Widget> first;
  std::shared_ptr<lume::Widget> second;
  int first_clicks = 0;
  int second_clicks = 0;
};

// Two stacked clickable cards in a 400x300 root: first occupies y in [0, 100),
// second y in [100, 200).
auto MakeStackedCards() -> StackedCards {
  StackedCards fixture;
  fixture.root = std::make_shared<lume::Column>();
  fixture.root->SetWidth(400.0F);
  fixture.root->SetHeight(300.0F);
  fixture.root->SetAlignItems(lume::AlignItems::kStart);
  fixture.first = std::make_shared<lume::Widget>();
  fixture.first->SetWidth(200.0F);
  fixture.first->SetHeight(100.0F);
  fixture.second = std::make_shared<lume::Widget>();
  fixture.second->SetWidth(200.0F);
  fixture.second->SetHeight(100.0F);
  fixture.first->SetOnClick([&fixture] { ++fixture.first_clicks; });
  fixture.second->SetOnClick([&fixture] { ++fixture.second_clicks; });
  fixture.root->AddChild(fixture.first);
  fixture.root->AddChild(fixture.second);
  return fixture;
}

LUME_TEST(two_pointers_capture_click_and_release_independently) {
  const StackedCards fixture = MakeStackedCards();
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(400.0F, 300.0F);
  const auto& first = fixture.first;
  const auto& second = fixture.second;
  LUME_CHECK_EQ(first->Bounds().top, 0.0F);
  LUME_CHECK_EQ(second->Bounds().top, 100.0F);

  // Pointer 1 presses the first card; the legacy no-argument accessors still
  // describe the mouse (pointer id 0) and stay empty.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 50.0F, 1)));
  LUME_CHECK(tree.PointerCapture(1U) == first);
  LUME_CHECK(tree.ClickTarget(1U) == first.get());
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);

  // Pointer 2 presses the second card. It must not cancel pointer 1.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 150.0F, 2)));
  LUME_CHECK(tree.PointerCapture(1U) == first);
  LUME_CHECK(tree.PointerCapture(2U) == second);
  LUME_CHECK(tree.ClickTarget(1U) == first.get());
  LUME_CHECK(tree.ClickTarget(2U) == second.get());

  // Moves route to each pointer's own capture.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 70.0F, 60.0F, 1)));
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 70.0F, 160.0F, 2)));
  LUME_CHECK(tree.PointerCapture(1U) == first);
  LUME_CHECK(tree.PointerCapture(2U) == second);

  // Releasing pointer 1 clicks only the first card; pointer 2 keeps its capture
  // and click target and can still complete its own click.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 70.0F, 60.0F, 1)));
  LUME_CHECK_EQ(fixture.first_clicks, 1);
  LUME_CHECK_EQ(fixture.second_clicks, 0);
  LUME_CHECK(tree.PointerCapture(1U) == nullptr);
  LUME_CHECK(tree.ClickTarget(1U) == nullptr);
  LUME_CHECK(tree.PointerCapture(2U) == second);
  LUME_CHECK(tree.ClickTarget(2U) == second.get());

  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 70.0F, 160.0F, 2)));
  LUME_CHECK_EQ(fixture.second_clicks, 1);
  LUME_CHECK(tree.PointerCapture(2U) == nullptr);
  LUME_CHECK(tree.ClickTarget(2U) == nullptr);

  // Pointer id 0 is the mouse and is what the legacy accessors report.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 50.0F)));
  LUME_CHECK(tree.PointerCapture() == first);
  LUME_CHECK(tree.ClickTarget() == first.get());
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 50.0F)));
  LUME_CHECK_EQ(fixture.first_clicks, 2);
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
}

LUME_TEST(two_gesture_detectors_drag_simultaneously) {
  auto root = std::make_shared<lume::Row>();
  root->SetWidth(400.0F);
  root->SetHeight(100.0F);
  auto left = std::make_shared<lume::GestureDetector>();
  left->SetWidth(200.0F);
  left->SetHeight(100.0F);
  auto right = std::make_shared<lume::GestureDetector>();
  right->SetWidth(200.0F);
  right->SetHeight(100.0F);
  root->AddChild(left);
  root->AddChild(right);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 100.0F);
  LUME_CHECK_EQ(left->Bounds().left, 0.0F);
  LUME_CHECK_EQ(right->Bounds().left, 200.0F);

  int left_starts = 0;
  int left_updates = 0;
  int left_ends = 0;
  float left_total = 0.0F;
  int right_starts = 0;
  int right_updates = 0;
  int right_ends = 0;
  float right_total = 0.0F;
  left->SetOnDragStart([&left_starts] { ++left_starts; });
  left->SetOnDragUpdate([&left_updates, &left_total](float dx, float) {
    ++left_updates;
    left_total += dx;
  });
  left->SetOnDragEnd([&left_ends] { ++left_ends; });
  right->SetOnDragStart([&right_starts] { ++right_starts; });
  right->SetOnDragUpdate([&right_updates, &right_total](float dx, float) {
    ++right_updates;
    right_total += dx;
  });
  right->SetOnDragEnd([&right_ends] { ++right_ends; });

  // Two pointers press two detectors without releasing the first.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F, 1));
  LUME_CHECK(tree.PointerCapture(1U) == left);
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 220.0F, 20.0F, 2));
  LUME_CHECK(tree.PointerCapture(1U) == left);
  LUME_CHECK(tree.PointerCapture(2U) == right);

  // Each pointer drives only its own detector's drag.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 40.0F, 20.0F, 1)));
  LUME_CHECK_EQ(left_starts, 1);
  LUME_CHECK_EQ(left_updates, 1);
  LUME_CHECK_EQ(right_starts, 0);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 235.0F, 20.0F, 2)));
  LUME_CHECK_EQ(right_starts, 1);
  LUME_CHECK_EQ(right_updates, 1);
  LUME_CHECK_EQ(left_updates, 1);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 50.0F, 20.0F, 1)));
  LUME_CHECK_EQ(left_updates, 2);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 240.0F, 20.0F, 2)));
  LUME_CHECK_EQ(right_updates, 2);

  // Releasing pointer 1 ends only the left drag; the right pointer can still
  // move and finish its own drag.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 20.0F, 1)));
  LUME_CHECK_EQ(left_ends, 1);
  LUME_CHECK_EQ(right_ends, 0);
  LUME_CHECK(tree.PointerCapture(1U) == nullptr);
  LUME_CHECK(tree.PointerCapture(2U) == right);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 250.0F, 20.0F, 2)));
  LUME_CHECK_EQ(right_updates, 3);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 250.0F, 20.0F, 2)));
  LUME_CHECK_EQ(right_ends, 1);
  LUME_CHECK(tree.PointerCapture(2U) == nullptr);

  // 20 + 10 on the left, 15 + 5 + 10 on the right.
  LUME_CHECK_EQ(left_total, 30.0F);
  LUME_CHECK_EQ(right_total, 30.0F);
}

LUME_TEST(gesture_detector_ignores_other_pointers) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  root->SetAlignItems(lume::AlignItems::kStart);
  auto detector = std::make_shared<lume::GestureDetector>();
  detector->SetWidth(200.0F);
  detector->SetHeight(100.0F);
  root->AddChild(detector);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);

  int taps = 0;
  int starts = 0;
  int updates = 0;
  int ends = 0;
  detector->SetOnTap([&taps] { ++taps; });
  detector->SetOnDragStart([&starts] { ++starts; });
  detector->SetOnDragUpdate([&updates](float, float) { ++updates; });
  detector->SetOnDragEnd([&ends] { ++ends; });

  // Pointer 1 presses the detector; pointer 2 presses the same detector while
  // pointer 1 is held. The detector keeps tracking pointer 1.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F, 1));
  LUME_CHECK(tree.PointerCapture(1U) == detector);
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 30.0F, 20.0F, 2));
  LUME_CHECK(tree.PointerCapture(2U) == detector);

  // Pointer 2's move is ignored: no drag starts and pointer 1's anchor is not
  // reset.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 120.0F, 20.0F, 2)));
  LUME_CHECK_EQ(starts, 0);
  LUME_CHECK_EQ(updates, 0);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 120.0F, 20.0F, 2)));
  LUME_CHECK_EQ(taps, 0);
  LUME_CHECK(tree.PointerCapture(1U) == detector);
  LUME_CHECK(tree.PointerCapture(2U) == nullptr);

  // Pointer 1 moved 20px from its own anchor (20 -> 40), past the 6px
  // threshold: the drag starts from pointer 1's press, not pointer 2's.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 40.0F, 20.0F, 1)));
  LUME_CHECK_EQ(starts, 1);
  LUME_CHECK_EQ(updates, 1);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 40.0F, 20.0F, 1)));
  LUME_CHECK_EQ(ends, 1);
  LUME_CHECK_EQ(taps, 0);
  LUME_CHECK(tree.PointerCapture(1U) == nullptr);

  // After the first gesture finishes, pointer 2 can tap normally.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F, 2));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F, 2)));
  LUME_CHECK_EQ(taps, 1);
  LUME_CHECK(tree.PointerCapture(2U) == nullptr);
}

LUME_TEST(hiding_or_unmounting_cancels_only_affected_pointers) {
  const StackedCards fixture = MakeStackedCards();
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(400.0F, 300.0F);
  const auto& first = fixture.first;
  const auto& second = fixture.second;

  // Both pointers press their own card.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 50.0F, 1)));
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 150.0F, 2)));
  LUME_CHECK(tree.PointerCapture(1U) == first);
  LUME_CHECK(tree.PointerCapture(2U) == second);

  // Hiding the first card cancels pointer 1's gesture only.
  first->SetVisible(false);
  LUME_CHECK(tree.PointerCapture(1U) == nullptr);
  LUME_CHECK(tree.ClickTarget(1U) == nullptr);
  LUME_CHECK(tree.PointerCapture(2U) == second);
  LUME_CHECK(tree.ClickTarget(2U) == second.get());
  // The cancelled pointer's release is not delivered and cannot click.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 50.0F, 1)));
  LUME_CHECK_EQ(fixture.first_clicks, 0);
  // Pointer 2 still completes its click on the untouched card.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 150.0F, 2)));
  LUME_CHECK_EQ(fixture.second_clicks, 1);

  // Unmounting clears every pointer's capture and click target.
  first->SetVisible(true);
  fixture.root->Layout(400.0F, 300.0F);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 50.0F, 1)));
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 150.0F, 3)));
  LUME_CHECK(tree.PointerCapture(1U) == first);
  LUME_CHECK(tree.PointerCapture(3U) == second);
  tree.Unmount();
  LUME_CHECK(tree.PointerCapture(1U) == nullptr);
  LUME_CHECK(tree.PointerCapture(3U) == nullptr);
  LUME_CHECK(tree.ClickTarget(1U) == nullptr);
  LUME_CHECK(tree.ClickTarget(3U) == nullptr);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 50.0F, 1)));
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 150.0F, 3)));
  LUME_CHECK_EQ(fixture.first_clicks, 0);
  LUME_CHECK_EQ(fixture.second_clicks, 1);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
