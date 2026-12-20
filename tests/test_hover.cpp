// Hover routing (#71): uncaptured mouse moves hit-test and dispatch enter/leave,
// captured moves and non-mouse pointer ids never change hover, Button exposes a
// hover visual/callback without becoming hit-testable while disabled, and
// hiding, detaching, or unmounting the hovered subtree clears hover.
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

// Records hover transitions and repaints a distinct background on each, so a
// hover change is both observable and visible to the frame generation.
class HoverProbe : public lume::Widget {
 public:
  void OnHoverEvent(bool entered) override {
    events.push_back(entered);
    SetBackground(entered ? lume::Color::FromRgba8(36, 72, 108)
                          : lume::Color::FromRgba8(24, 24, 30));
  }

  std::vector<bool> events;
};

auto Count(const std::vector<bool>& events, bool value) -> std::size_t {
  return static_cast<std::size_t>(std::count(events.begin(), events.end(), value));
}

struct HoverTree {
  std::shared_ptr<lume::Column> root;
  std::shared_ptr<HoverProbe> first;
  std::shared_ptr<HoverProbe> second;
};

// Two stacked 100x80 probes inside a 400x300 root: the first occupies y in
// [0, 80), the second y in [80, 160), and the rest of the root is empty.
auto MakeHoverTree() -> HoverTree {
  HoverTree fixture;
  fixture.root = std::make_shared<lume::Column>();
  fixture.root->SetWidth(400.0F);
  fixture.root->SetHeight(300.0F);
  fixture.root->SetAlignItems(lume::AlignItems::kStart);
  fixture.first = std::make_shared<HoverProbe>();
  fixture.first->SetWidth(100.0F);
  fixture.first->SetHeight(80.0F);
  fixture.second = std::make_shared<HoverProbe>();
  fixture.second->SetWidth(100.0F);
  fixture.second->SetHeight(80.0F);
  fixture.root->AddChild(fixture.first);
  fixture.root->AddChild(fixture.second);
  return fixture;
}

LUME_TEST(uncaptured_mouse_moves_drive_enter_and_leave) {
  const HoverTree fixture = MakeHoverTree();
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(400.0F, 300.0F);
  const auto& first = fixture.first;
  const auto& second = fixture.second;
  LUME_CHECK(tree.Hovered() == nullptr);
  LUME_CHECK_EQ(first->Bounds().top, 0.0F);
  LUME_CHECK_EQ(second->Bounds().top, 80.0F);

  // Entering the first probe is handled, marks paint dirty, and reports enter.
  const std::uint64_t before_enter = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 50.0F, 40.0F)));
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before_enter);
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK_EQ(Count(first->events, true), std::size_t{1});
  LUME_CHECK_EQ(Count(first->events, false), std::size_t{0});

  // Moving within the hovered widget is not an enter/leave and is unhandled.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 60.0F, 40.0F)));
  LUME_CHECK_EQ(first->events.size(), std::size_t{1});

  // Entering the second leaves the first, with the leave delivered before the
  // enter and the move reported as handled.
  const std::uint64_t before_switch = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 50.0F, 120.0F)));
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before_switch);
  LUME_CHECK(tree.Hovered() == second);
  LUME_CHECK_EQ(Count(first->events, false), std::size_t{1});
  LUME_CHECK_EQ(Count(second->events, true), std::size_t{1});
  LUME_CHECK_EQ(first->events.size(), std::size_t{2});
  LUME_CHECK_EQ(second->events.size(), std::size_t{1});

  // Moving onto the plain root leaves the second probe but enters a widget
  // with no hover paint, so the move is handled only because the leave dirtied
  // the scene generation.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 300.0F, 250.0F)));
  LUME_CHECK(tree.Hovered() == fixture.root);
  LUME_CHECK_EQ(Count(second->events, false), std::size_t{1});

  // Moving inside the plain root changes nothing.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 320.0F, 260.0F)));
  LUME_CHECK(tree.Hovered() == fixture.root);

  // Leaving the root altogether clears hover without needing a frame.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 500.0F, 400.0F)));
  LUME_CHECK(tree.Hovered() == nullptr);
}

LUME_TEST(hover_is_frozen_during_capture_and_for_other_pointer_ids) {
  const HoverTree fixture = MakeHoverTree();
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(400.0F, 300.0F);
  const auto& first = fixture.first;
  const auto& second = fixture.second;

  // Hover the first probe, then press it with the mouse to capture the pointer.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 50.0F, 40.0F)));
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 50.0F, 40.0F)));
  LUME_CHECK(tree.PointerCapture() == first);

  // Captured moves over the second probe are delivered to the capture only;
  // they must not move hover.
  const std::size_t first_events = first->events.size();
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 50.0F, 120.0F)));
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK_EQ(first->events.size(), first_events);
  LUME_CHECK_EQ(second->events.size(), std::size_t{0});

  // An uncaptured move for a non-mouse pointer id never drives hover either.
  LUME_CHECK(!tree.DispatchPointer(
      MakePointer(lume::PointerAction::kMove, 50.0F, 120.0F, /*pointer_id=*/1)));
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK_EQ(second->events.size(), std::size_t{0});

  // Release; hover is unchanged until the next uncaptured mouse move.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 50.0F, 40.0F)));
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK_EQ(first->events.size(), first_events);

  // A complete press/release for another pointer id does not touch hover.
  LUME_CHECK(!tree.DispatchPointer(
      MakePointer(lume::PointerAction::kDown, 50.0F, 120.0F, /*pointer_id=*/2)));
  LUME_CHECK(tree.PointerCapture(2U) == second);
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK(!tree.DispatchPointer(
      MakePointer(lume::PointerAction::kUp, 50.0F, 120.0F, /*pointer_id=*/2)));
  LUME_CHECK(tree.PointerCapture(2U) == nullptr);
  LUME_CHECK(tree.Hovered() == first);
  LUME_CHECK_EQ(second->events.size(), std::size_t{0});

  // The next uncaptured mouse move finally moves hover to the second probe.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 50.0F, 120.0F)));
  LUME_CHECK(tree.Hovered() == second);
  LUME_CHECK_EQ(Count(first->events, false), std::size_t{1});
  LUME_CHECK_EQ(Count(second->events, true), std::size_t{1});
  tree.Unmount();
}

LUME_TEST(button_hover_visual_callback_and_disabled_hit_testing) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(200.0F);
  root->SetAlignItems(lume::AlignItems::kStart);
  auto button = std::make_shared<lume::Button>("Hover");
  button->SetWidth(120.0F);
  button->SetHeight(44.0F);
  root->AddChild(button);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 200.0F);

  std::vector<bool> hover_events;
  button->SetOnHover([&hover_events](bool entered) { hover_events.push_back(entered); });

  // A callback-less Button is disabled: hit testing falls through to the root,
  // so the pointer never hovers it and its hover callback does not run.
  LUME_CHECK(button->HitTest({20.0F, 20.0F}) == nullptr);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F)));
  LUME_CHECK(tree.Hovered() == root);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(hover_events.empty());
  // Direct hover calls on a disabled Button are ignored as well.
  button->OnHoverEvent(true);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(hover_events.empty());

  // Installing a click callback enables the Button. Moving onto it hovers it,
  // bumps paint, and calls the hover callback with true.
  int clicks = 0;
  button->SetOnClick([&clicks] { ++clicks; });
  button->OnHoverEvent(false);
  LUME_CHECK(hover_events.empty());
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F)));
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before);
  LUME_CHECK(tree.Hovered() == button);
  LUME_CHECK(button->IsHovered());
  LUME_CHECK(hover_events == (std::vector<bool>{true}));

  // Repeated moves over the same Button do not call the callback again.
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 40.0F, 20.0F)));
  LUME_CHECK(hover_events == (std::vector<bool>{true}));

  // A press still clicks once and does not clear hover.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F)));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F)));
  LUME_CHECK_EQ(clicks, 1);
  LUME_CHECK(tree.Hovered() == button);

  // Disabling the hovered Button removes its hover state and visual; the
  // pending leave still reaches the hover callback.
  button->SetOnClick(nullptr);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 30.0F, 20.0F)));
  LUME_CHECK(tree.Hovered() == root);
  LUME_CHECK(hover_events == (std::vector<bool>{true, false}));

  // Re-enabling and moving back onto the Button enters again, and moving off
  // delivers the matching leave.
  button->SetOnClick([&clicks] { ++clicks; });
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 20.0F, 20.0F)));
  LUME_CHECK(button->IsHovered());
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 250.0F, 150.0F)));
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(hover_events == (std::vector<bool>{true, false, true, false}));
  LUME_CHECK_EQ(clicks, 1);
}

LUME_TEST(hover_clears_when_hovered_subtree_is_hidden_detached_or_unmounted) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetAlignItems(lume::AlignItems::kStart);
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(200.0F);
  card->SetHeight(100.0F);
  auto button = std::make_shared<lume::Button>("Inner");
  button->SetWidth(100.0F);
  button->SetHeight(44.0F);
  button->SetOnClick([] {});
  card->AddChild(button);
  root->AddChild(card);
  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);
  std::vector<bool> hover_events;
  button->SetOnHover([&hover_events](bool entered) { hover_events.push_back(entered); });

  const lume::PointerEvent over_button = MakePointer(lume::PointerAction::kMove, 30.0F, 20.0F);
  LUME_CHECK(tree.DispatchPointer(over_button));
  LUME_CHECK(tree.Hovered() == button);
  LUME_CHECK(button->IsHovered());

  // Hiding the hovered Button clears hover, delivers leave, and drops the
  // hover visual even though the widget stays mounted.
  button->SetVisible(false);
  LUME_CHECK(tree.Hovered() == nullptr);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(button->Tree() == &tree);
  LUME_CHECK(hover_events == (std::vector<bool>{true, false}));

  // Showing it again makes it hoverable on the next move.
  button->SetVisible(true);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK(tree.DispatchPointer(over_button));
  LUME_CHECK(tree.Hovered() == button);
  LUME_CHECK(hover_events == (std::vector<bool>{true, false, true}));

  // Hiding an ancestor clears hover for the descendant too.
  card->SetVisible(false);
  LUME_CHECK(tree.Hovered() == nullptr);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(hover_events == (std::vector<bool>{true, false, true, false}));

  // Detaching the subtree clears hover, delivers leave, and unmounts it.
  card->SetVisible(true);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK(tree.DispatchPointer(over_button));
  LUME_CHECK(tree.Hovered() == button);
  root->RemoveChild(card);
  LUME_CHECK(tree.Hovered() == nullptr);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(button->Tree() == nullptr);
  LUME_CHECK(hover_events == (std::vector<bool>{true, false, true, false, true, false}));

  // Unmounting the tree clears hover and delivers leave as well.
  root->AddChild(card);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK(tree.DispatchPointer(over_button));
  LUME_CHECK(tree.Hovered() == button);
  tree.Unmount();
  LUME_CHECK(tree.Hovered() == nullptr);
  LUME_CHECK(!button->IsHovered());
  LUME_CHECK(button->Tree() == nullptr);
  LUME_CHECK(hover_events ==
             (std::vector<bool>{true, false, true, false, true, false, true, false}));
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
