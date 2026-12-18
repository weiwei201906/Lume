#include "test_support.h"

import std;
import lume;

namespace {

auto BumpedBy(const std::function<void()>& action) -> bool {
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  action();
  return lume::GlobalSceneGeneration().Value() != before;
}

LUME_TEST(scene_generation_counter) {
  lume::SceneGeneration generation;
  LUME_CHECK_EQ(generation.Value(), std::uint64_t{0});
  generation.MarkDirty();
  generation.MarkDirty();
  LUME_CHECK_EQ(generation.Value(), std::uint64_t{2});
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  lume::MarkPaintDirty();
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before);
}

LUME_TEST(first_frame_and_unchanged_scene) {
  lume::FrameGovernor governor;
  const std::uint64_t generation = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(governor.FirstFramePending());
  LUME_CHECK(governor.ShouldPaint(generation, false, 0));
  governor.RecordPainted(generation);
  LUME_CHECK(!governor.ShouldPaint(generation, false, 0));
  governor.RecordSkipped();
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{1});
  LUME_CHECK_EQ(governor.SkippedFrames(), std::uint64_t{1});
}

LUME_TEST(busy_ticks_force_frames) {
  lume::FrameGovernor governor;
  const std::uint64_t generation = lume::GlobalSceneGeneration().Value();
  governor.RecordPainted(generation);
  LUME_CHECK(governor.ShouldPaint(generation, true, 0));
  LUME_CHECK(governor.ShouldPaint(generation, false, 1));
  governor.RequestFrame();
  LUME_CHECK(governor.ShouldPaint(generation, false, 0));
}

LUME_TEST(visual_setters_bump_generation) {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(240.0F);
  root->SetHeight(120.0F);
  LUME_CHECK(BumpedBy([&root] { root->SetBackground(lume::Color::FromRgba8(1, 2, 3)); }));
  LUME_CHECK(BumpedBy([&root] { root->SetOpacity(0.5F); }));
  LUME_CHECK(BumpedBy([&root] { root->SetVisible(false); }));
  LUME_CHECK(BumpedBy([&root] { root->AddChild(std::make_shared<lume::Widget>()); }));

  // A setter that writes the same value must not request a repaint.
  root->SetVisible(true);
  const std::uint64_t settled = lume::GlobalSceneGeneration().Value();
  root->SetVisible(true);
  LUME_CHECK_EQ(lume::GlobalSceneGeneration().Value(), settled);
}

LUME_TEST(text_setters_bump_generation) {
  auto text = std::make_shared<lume::Text>("one");
  LUME_CHECK(BumpedBy([&text] { text->SetText("two"); }));
  LUME_CHECK(BumpedBy([&text] { text->SetColor(lume::Color::FromRgba8(9, 9, 9)); }));
  LUME_CHECK(BumpedBy([&text] { text->SetFontSize(24.0F); }));
}

LUME_TEST(button_press_bumps_generation) {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  auto button = std::make_shared<lume::Button>("press");
  root->AddChild(button);
  root->Layout(200.0F, 100.0F);

  lume::PointerEvent down;
  down.action = lume::PointerAction::kDown;
  down.button = lume::PointerButton::kLeft;
  down.x = button->Bounds().left + 4.0F;
  down.y = button->Bounds().top + 4.0F;

  LUME_CHECK(BumpedBy([&button, &down] { (void)button->OnPointerEvent(down); }));
  lume::PointerEvent up = down;
  up.action = lume::PointerAction::kUp;
  LUME_CHECK(BumpedBy([&button, &up] { (void)button->OnPointerEvent(up); }));
}

LUME_TEST(focus_bumps_generation) {
  auto widget = std::make_shared<lume::Widget>();
  widget->SetFocusable(true);
  lume::WidgetTree tree;
  tree.Mount(widget);
  LUME_CHECK(BumpedBy([&widget] { widget->RequestFocus(); }));
  LUME_CHECK(BumpedBy([&tree] { tree.ClearFocus(); }));
  LUME_CHECK(tree.Focused() == nullptr);
}

LUME_TEST(caret_bumps_generation) {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(240.0F);
  root->SetHeight(80.0F);
  auto field = std::make_shared<lume::TextField>("name");
  root->AddChild(field);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(240.0F, 80.0F);
  field->SetText("ab");

  lume::KeyEvent left;
  left.action = lume::KeyAction::kDown;
  left.code = lume::KeyCode::kLeft;
  LUME_CHECK(BumpedBy([&field, &left] { (void)field->OnKeyEvent(left); }));
  tree.ClearFocus();
}

LUME_TEST(animation_scheduler_reports_activity) {
  lume::AnimationScheduler scheduler;
  auto controller =
      std::make_shared<lume::AnimationController>(0.0F, 1.0F, std::chrono::milliseconds(100));
  scheduler.Add(controller);
  LUME_CHECK(scheduler.Tick(std::chrono::milliseconds(10)));
  controller->Stop();
  LUME_CHECK(!scheduler.Tick(std::chrono::milliseconds(10)));
}

LUME_TEST(application_counters_start_at_zero) {
  const lume::Application application(std::make_shared<const lume::Config>());
  LUME_CHECK_EQ(application.SubmittedFrames(), std::uint64_t{0});
  LUME_CHECK_EQ(application.SkippedFrames(), std::uint64_t{0});
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
