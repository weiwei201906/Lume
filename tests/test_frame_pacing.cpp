import std;
import lume;

namespace {

auto BumpedBy(const std::function<void()>& action) -> bool {
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  action();
  return lume::GlobalSceneGeneration().Value() != before;
}

auto TestSceneGenerationCounter() -> bool {
  lume::SceneGeneration generation;
  const bool starts_at_zero = generation.Value() == 0;
  generation.MarkDirty();
  generation.MarkDirty();
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  lume::MarkPaintDirty();
  return starts_at_zero && generation.Value() == 2 &&
         lume::GlobalSceneGeneration().Value() != before;
}

auto TestFirstFrameAndUnchangedScene() -> bool {
  lume::FrameGovernor governor;
  const std::uint64_t generation = lume::GlobalSceneGeneration().Value();
  if (!governor.FirstFramePending() || !governor.ShouldPaint(generation, false, 0)) {
    return false;
  }
  governor.RecordPainted(generation);
  if (governor.ShouldPaint(generation, false, 0)) {
    return false;
  }
  governor.RecordSkipped();
  return governor.SubmittedFrames() == 1 && governor.SkippedFrames() == 1;
}

auto TestBusyTicksForceFrames() -> bool {
  lume::FrameGovernor governor;
  const std::uint64_t generation = lume::GlobalSceneGeneration().Value();
  governor.RecordPainted(generation);
  if (!governor.ShouldPaint(generation, true, 0)) {
    return false;
  }
  if (!governor.ShouldPaint(generation, false, 1)) {
    return false;
  }
  governor.RequestFrame();
  return governor.ShouldPaint(generation, false, 0);
}

auto TestVisualSettersBumpGeneration() -> bool {
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(240.0F);
  root->SetHeight(120.0F);
  const bool background =
      BumpedBy([&root] { root->SetBackground(lume::Color::FromRgba8(1, 2, 3)); });
  const bool opacity = BumpedBy([&root] { root->SetOpacity(0.5F); });
  const bool visible = BumpedBy([&root] { root->SetVisible(false); });
  const bool child_added = BumpedBy([&root] { root->AddChild(std::make_shared<lume::Widget>()); });
  if (!background || !opacity || !visible || !child_added) {
    return false;
  }

  // A setter that writes the same value must not request a repaint.
  root->SetVisible(true);
  const std::uint64_t settled = lume::GlobalSceneGeneration().Value();
  root->SetVisible(true);
  return lume::GlobalSceneGeneration().Value() == settled;
}

auto TestTextSettersBumpGeneration() -> bool {
  auto text = std::make_shared<lume::Text>("one");
  const bool content = BumpedBy([&text] { text->SetText("two"); });
  const bool color = BumpedBy([&text] { text->SetColor(lume::Color::FromRgba8(9, 9, 9)); });
  const bool size = BumpedBy([&text] { text->SetFontSize(24.0F); });
  return content && color && size;
}

auto TestButtonPressBumpsGeneration() -> bool {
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

  const bool pressed = BumpedBy([&button, &down] { (void)button->OnPointerEvent(down); });
  lume::PointerEvent up = down;
  up.action = lume::PointerAction::kUp;
  const bool released = BumpedBy([&button, &up] { (void)button->OnPointerEvent(up); });
  return pressed && released;
}

auto TestFocusBumpsGeneration() -> bool {
  auto widget = std::make_shared<lume::Widget>();
  widget->SetFocusable(true);
  lume::WidgetTree tree;
  tree.Mount(widget);
  const bool focused = BumpedBy([&widget] { widget->RequestFocus(); });
  const bool unfocused = BumpedBy([&tree] { tree.ClearFocus(); });
  return focused && unfocused && tree.Focused() == nullptr;
}

auto TestCaretBumpsGeneration() -> bool {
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
  const bool moved = BumpedBy([&field, &left] { (void)field->OnKeyEvent(left); });
  tree.ClearFocus();
  return moved;
}

auto TestAnimationSchedulerReportsActivity() -> bool {
  lume::AnimationScheduler scheduler;
  auto controller =
      std::make_shared<lume::AnimationController>(0.0F, 1.0F, std::chrono::milliseconds(100));
  scheduler.Add(controller);
  if (!scheduler.Tick(std::chrono::milliseconds(10))) {
    return false;
  }
  controller->Stop();
  return !scheduler.Tick(std::chrono::milliseconds(10));
}

auto TestApplicationCountersStartAtZero() -> bool {
  const lume::Application application(std::make_shared<const lume::Config>());
  return application.SubmittedFrames() == 0 && application.SkippedFrames() == 0;
}

}  // namespace

auto main() -> int {
  const bool ok = TestSceneGenerationCounter() && TestFirstFrameAndUnchangedScene() &&
                  TestBusyTicksForceFrames() && TestVisualSettersBumpGeneration() &&
                  TestTextSettersBumpGeneration() && TestButtonPressBumpsGeneration() &&
                  TestFocusBumpsGeneration() && TestCaretBumpsGeneration() &&
                  TestAnimationSchedulerReportsActivity() && TestApplicationCountersStartAtZero();
  if (!ok) {
    return 1;
  }

  std::println("test_frame_pacing: ok");
  return 0;
}
