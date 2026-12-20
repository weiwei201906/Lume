#include "test_support.h"

import std;
import lume;

namespace {

auto BumpedBy(const std::function<void()>& action) -> bool {
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  action();
  return lume::GlobalSceneGeneration().Value() != before;
}

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

// Mirrors Application::Run's move policy: a move requests a frame only when
// the tree handled it or the scene generation advanced.
auto DispatchMoveAndRequestFrame(lume::WidgetTree& tree, lume::FrameGovernor& governor,
                                 const lume::PointerEvent& event) -> bool {
  const std::uint64_t generation_before = lume::GlobalSceneGeneration().Value();
  const bool handled = tree.DispatchPointer(event);
  if (handled || lume::GlobalSceneGeneration().Value() != generation_before) {
    governor.RequestFrame();
  }
  return handled;
}

// Runs one tick of the application loop's frame decision: submit when the
// governor allows it, otherwise record a skipped frame.
auto TickFrame(lume::FrameGovernor& governor) -> bool {
  const std::uint64_t generation = lume::GlobalSceneGeneration().Value();
  if (!governor.ShouldPaint(generation, false, 0)) {
    governor.RecordSkipped();
    return false;
  }
  governor.RecordPainted(generation);
  return true;
}

// Reports moves as handled so the application keeps presenting frames for a
// custom pointer gesture.
class MoveHandler : public lume::Widget {
 public:
  auto OnPointerEvent(const lume::PointerEvent& event) -> bool override {
    if (event.action == lume::PointerAction::kMove) {
      ++moves;
      return true;
    }
    return false;
  }

  int moves = 0;
};

// Repaints on every move but reports the event as unhandled: only the scene
// generation tells the loop that the frame changed.
class MoveBackground : public lume::Widget {
 public:
  auto OnPointerEvent(const lume::PointerEvent& event) -> bool override {
    if (event.action == lume::PointerAction::kMove) {
      ++moves;
      SetBackground(lume::Color::FromRgba8(static_cast<std::uint8_t>(moves), 40, 80));
    }
    return false;
  }

  int moves = 0;
};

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

LUME_TEST(hover_moves_and_static_tree_frame_policy) {
  // A tree with no hoverable widgets: uncaptured moves change the hovered
  // target but nothing paints, so no frame is requested and none is ticked.
  auto static_root = std::make_shared<lume::Column>();
  static_root->SetWidth(300.0F);
  static_root->SetHeight(200.0F);
  auto static_child = std::make_shared<lume::Widget>();
  static_child->SetWidth(300.0F);
  static_child->SetHeight(200.0F);
  static_root->AddChild(static_child);
  lume::WidgetTree static_tree;
  static_tree.Mount(static_root);
  static_root->Layout(300.0F, 200.0F);

  lume::FrameGovernor static_governor;
  static_governor.RequestFrame();
  LUME_CHECK(TickFrame(static_governor));
  LUME_CHECK_EQ(static_governor.SubmittedFrames(), std::uint64_t{1});
  for (int index = 0; index < 300; ++index) {
    const float x = 10.0F + static_cast<float>(index % 100);
    const auto move = MakePointer(lume::PointerAction::kMove, x, 20.0F);
    LUME_CHECK(!DispatchMoveAndRequestFrame(static_tree, static_governor, move));
    LUME_CHECK(!TickFrame(static_governor));
  }
  LUME_CHECK_EQ(static_governor.SubmittedFrames(), std::uint64_t{1});
  LUME_CHECK_EQ(static_governor.SkippedFrames(), std::uint64_t{300});
  LUME_CHECK(static_tree.Hovered() == static_child);
  static_tree.Unmount();

  // A stock Button has a hover visual (#71): entering repaints once, moves
  // inside it do not, and leaving repaints once. While captured, moves never
  // touch hover and the unchanged press visual does not repaint.
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  auto button = std::make_shared<lume::Button>("Hover");
  button->SetWidth(200.0F);
  button->SetHeight(80.0F);
  // A callback-less Button is disabled for hit testing (#58); give this
  // pressable stock button a no-op callback so it still captures the press.
  button->SetOnClick([] {});
  root->AddChild(button);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);
  LUME_CHECK_EQ(button->Bounds().Width(), 200.0F);

  lume::FrameGovernor governor;
  // The initial scene is always presented; input that changes nothing must not
  // request another frame.
  governor.RequestFrame();
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{1});
  LUME_CHECK(tree.Hovered() == nullptr);

  // The first move into the Button enters it: handled and generation bumped.
  LUME_CHECK(DispatchMoveAndRequestFrame(tree, governor,
                                         MakePointer(lume::PointerAction::kMove, 10.0F, 20.0F)));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{2});
  LUME_CHECK(tree.Hovered() == button);
  LUME_CHECK(button->IsHovered());

  // Further moves over the same hovered Button change nothing.
  for (int index = 0; index < 100; ++index) {
    const auto move =
        MakePointer(lume::PointerAction::kMove, 20.0F + static_cast<float>(index), 20.0F);
    LUME_CHECK(!DispatchMoveAndRequestFrame(tree, governor, move));
    LUME_CHECK(!TickFrame(governor));
  }
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{2});

  // A press captures the Button. The down forces a frame; captured moves over
  // the unchanged pressed visual do not request or submit frames.
  const auto down = MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F);
  governor.RequestFrame();
  LUME_CHECK(tree.DispatchPointer(down));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{3});
  for (int index = 0; index < 300; ++index) {
    const auto move =
        MakePointer(lume::PointerAction::kMove, 30.0F + static_cast<float>(index % 100), 20.0F);
    LUME_CHECK(!DispatchMoveAndRequestFrame(tree, governor, move));
    LUME_CHECK(!TickFrame(governor));
  }
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{3});

  // A release keeps forcing a frame. Moving off the Button then hovers the
  // root and clears the Button's hover paint: one handled move, one frame.
  const auto up = MakePointer(lume::PointerAction::kUp, 30.0F, 20.0F);
  governor.RequestFrame();
  LUME_CHECK(tree.DispatchPointer(up));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{4});
  LUME_CHECK(DispatchMoveAndRequestFrame(tree, governor,
                                         MakePointer(lume::PointerAction::kMove, 250.0F, 150.0F)));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), std::uint64_t{5});
  LUME_CHECK(tree.Hovered() == root);
  LUME_CHECK(!button->IsHovered());

  // Moves over the plain root change nothing and submit no frame.
  LUME_CHECK(!DispatchMoveAndRequestFrame(tree, governor,
                                          MakePointer(lume::PointerAction::kMove, 260.0F, 150.0F)));
  LUME_CHECK(!TickFrame(governor));
  LUME_CHECK_EQ(governor.SkippedFrames(), std::uint64_t{401});
  tree.Unmount();
}

LUME_TEST(handled_custom_move_requests_a_frame) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  auto sink = std::make_shared<MoveHandler>();
  sink->SetWidth(300.0F);
  sink->SetHeight(200.0F);
  root->AddChild(sink);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);

  lume::FrameGovernor governor;
  governor.RequestFrame();
  LUME_CHECK(TickFrame(governor));
  // A press captures the sink so moves are dispatched to it.
  governor.RequestFrame();
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  LUME_CHECK(TickFrame(governor));
  const std::uint64_t submitted = governor.SubmittedFrames();

  // The handler returns true, so the move requests a frame even though it did
  // not bump the scene generation.
  LUME_CHECK(DispatchMoveAndRequestFrame(tree, governor,
                                         MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F)));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(sink->moves, 1);
  LUME_CHECK_EQ(governor.SubmittedFrames(), submitted + 1);

  LUME_CHECK(DispatchMoveAndRequestFrame(tree, governor,
                                         MakePointer(lume::PointerAction::kMove, 30.0F, 20.0F)));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(sink->moves, 2);
  LUME_CHECK_EQ(governor.SubmittedFrames(), submitted + 2);
  LUME_CHECK(!TickFrame(governor));
  tree.Unmount();
}

LUME_TEST(move_that_changes_scene_without_handling_requests_a_frame) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);
  auto sink = std::make_shared<MoveBackground>();
  sink->SetWidth(300.0F);
  sink->SetHeight(200.0F);
  root->AddChild(sink);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);

  lume::FrameGovernor governor;
  governor.RequestFrame();
  LUME_CHECK(TickFrame(governor));
  governor.RequestFrame();
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  LUME_CHECK(TickFrame(governor));
  const std::uint64_t submitted = governor.SubmittedFrames();

  const auto move = MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F);
  const std::uint64_t generation_before = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(!DispatchMoveAndRequestFrame(tree, governor, move));
  LUME_CHECK_EQ(sink->moves, 1);
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != generation_before);
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), submitted + 1);
  LUME_CHECK(!TickFrame(governor));
  tree.Unmount();
}

LUME_TEST(unhandled_down_up_and_resize_keep_forcing_frames) {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 100.0F);

  lume::FrameGovernor governor;
  governor.RequestFrame();
  LUME_CHECK(TickFrame(governor));
  const std::uint64_t submitted = governor.SubmittedFrames();

  // An unhandled press does not bump the generation, but the loop still forces
  // a frame for it.
  governor.RequestFrame();
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F)));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), submitted + 1);

  // The unhandled release keeps forcing too.
  governor.RequestFrame();
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F)));
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), submitted + 2);

  // Resize is handled by the loop's explicit RequestFrame, not by dispatch.
  governor.RequestFrame();
  LUME_CHECK(TickFrame(governor));
  LUME_CHECK_EQ(governor.SubmittedFrames(), submitted + 3);
  tree.Unmount();
}

LUME_TEST(application_counters_start_at_zero) {
  const lume::Application application(std::make_shared<const lume::Config>());
  LUME_CHECK_EQ(application.SubmittedFrames(), std::uint64_t{0});
  LUME_CHECK_EQ(application.SkippedFrames(), std::uint64_t{0});
  LUME_CHECK_EQ(application.DroppedCommands(), std::uint64_t{0});
  LUME_CHECK_EQ(application.DroppedTextBytes(), std::uint64_t{0});
  LUME_CHECK_EQ(application.DropWarnings(), std::uint64_t{0});
}

LUME_TEST(drop_warning_limiter_logs_first_then_every_interval) {
  LUME_CHECK_EQ(lume::DropWarningLimiter::kIntervalFrames, std::uint64_t{60});
  lume::DropWarningLimiter limiter;
  // A clean frame never logs and does not start the interval.
  LUME_CHECK(!limiter.ShouldLog(0, false));
  LUME_CHECK_EQ(limiter.Warnings(), std::uint64_t{0});

  // A frame with drops is logged the first time it is seen, then at most once
  // per 60 frames that also have drops.
  int logged = 0;
  for (std::uint64_t frame = 0; frame <= 200; ++frame) {
    if (limiter.ShouldLog(frame, true)) {
      ++logged;
    }
  }
  LUME_CHECK_EQ(logged, 4);  // frames 0, 60, 120, 180
  LUME_CHECK_EQ(limiter.Warnings(), std::uint64_t{4});
  LUME_CHECK_EQ(limiter.Suppressed(), std::uint64_t{197});

  // The first drop is logged even when it comes late; clean frames in between
  // neither log nor reset the interval.
  lume::DropWarningLimiter sparse;
  LUME_CHECK(!sparse.ShouldLog(0, false));
  LUME_CHECK(sparse.ShouldLog(10, true));
  LUME_CHECK(!sparse.ShouldLog(11, false));
  LUME_CHECK(!sparse.ShouldLog(69, true));
  LUME_CHECK(sparse.ShouldLog(70, true));
  LUME_CHECK(!sparse.ShouldLog(71, true));
  LUME_CHECK(sparse.ShouldLog(130, true));
  LUME_CHECK_EQ(sparse.Warnings(), std::uint64_t{3});
  LUME_CHECK_EQ(sparse.Suppressed(), std::uint64_t{2});  // frames 69 and 71
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
