// Button pointer semantics: clickable Buttons capture and fire, while
// callback-less (disabled) Buttons are transparent to hit testing so a
// clickable card behind them still receives the gesture.
#include "test_support.h"

import std;
import lume;

namespace {

auto MakeEvent(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

auto CenterOf(const lume::Widget& widget) -> lume::Point {
  const lume::Rect& bounds = widget.Bounds();
  return lume::Point{bounds.left + (bounds.Width() * 0.5F), bounds.top + (bounds.Height() * 0.5F)};
}

}  // namespace

LUME_TEST(button_with_callback_captures_tracks_and_fires) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(1280.0F);
  root->SetHeight(720.0F);
  root->SetPadding(36.0F);
  root->SetAlignItems(lume::AlignItems::kStretch);

  auto title = std::make_shared<lume::Text>("Lume", 52.0F);
  root->AddChild(title);

  auto row = std::make_shared<lume::Row>();
  row->SetFlexGrow(1.0F);
  root->AddChild(row);

  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(300.0F);
  card->SetHeight(120.0F);
  root->AddChild(card);

  auto button = std::make_shared<lume::Button>("Click");
  int clicks = 0;
  button->SetOnClick([&clicks] { ++clicks; });
  card->AddChild(button);

  int card_clicks = 0;
  int root_clicks = 0;
  card->SetOnClick([&card_clicks] { ++card_clicks; });
  root->SetOnClick([&root_clicks] { ++root_clicks; });

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(1280.0F, 720.0F);

  const lume::Rect& bounds = button->Bounds();
  LUME_CHECK(bounds.Width() > 0.0F);
  LUME_CHECK(bounds.Height() > 0.0F);
  const lume::Point center = CenterOf(*button);
  LUME_CHECK(root->HitTest(center) == button);

  // A Button with a callback is the hit target, owns the capture, and consumes
  // down/up so the clickable card underneath does not also fire.
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == button);
  LUME_CHECK(tree.ClickTarget() == button.get());
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, center.x, center.y)));
  LUME_CHECK_EQ(clicks, 1);
  LUME_CHECK_EQ(card_clicks, 0);
  LUME_CHECK_EQ(root_clicks, 0);
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
}

LUME_TEST(card_click_through_callbackless_button) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(200.0F);
  card->SetHeight(100.0F);
  card->SetBackground(lume::Color::FromRgba8(30, 30, 30));

  auto button = std::make_shared<lume::Button>("Disabled");
  card->AddChild(button);
  root->AddChild(card);

  int card_clicks = 0;
  int root_clicks = 0;
  card->SetOnClick([&card_clicks] { ++card_clicks; });
  root->SetOnClick([&root_clicks] { ++root_clicks; });

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);

  const lume::Point center = CenterOf(*button);
  LUME_CHECK(button->Bounds().Contains(center));
  LUME_CHECK(card->Bounds().Contains(center));
  // The callback-less Button is disabled: hit testing falls through to the
  // clickable card, which becomes both the hit target and the captured widget.
  LUME_CHECK(button->HitTest(center) == nullptr);
  LUME_CHECK(root->HitTest(center) == card);
  LUME_CHECK(!tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == card);
  LUME_CHECK(tree.ClickTarget() == card.get());
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, center.x, center.y)));
  LUME_CHECK_EQ(card_clicks, 1);
  LUME_CHECK_EQ(root_clicks, 0);
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
}

LUME_TEST(callbackless_button_does_not_steal_capture) {
  auto button = std::make_shared<lume::Button>("No-op");
  button->SetWidth(100.0F);
  button->SetHeight(40.0F);

  lume::WidgetTree tree;
  tree.Mount(button);
  button->Layout(100.0F, 40.0F);

  const lume::Point center = CenterOf(*button);
  LUME_CHECK(button->HitTest(center) == nullptr);
  LUME_CHECK(!tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK(!tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == nullptr);
}

LUME_TEST(setting_and_clearing_callback_toggles_hit_testing) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(300.0F);
  root->SetHeight(200.0F);

  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(200.0F);
  card->SetHeight(100.0F);
  auto button = std::make_shared<lume::Button>("Maybe");
  card->AddChild(button);
  root->AddChild(card);

  int card_clicks = 0;
  int button_clicks = 0;
  card->SetOnClick([&card_clicks] { ++card_clicks; });
  button->SetOnClick([&button_clicks] { ++button_clicks; });

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 200.0F);
  const lume::Point center = CenterOf(*button);

  // With a callback the Button is interactive and owns the gesture.
  LUME_CHECK(root->HitTest(center) == button);
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == button);
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, center.x, center.y)));
  LUME_CHECK_EQ(button_clicks, 1);
  LUME_CHECK_EQ(card_clicks, 0);

  // Removing the callback disables the Button for hit testing, so the same
  // click now reaches the card and the Button does not capture the pointer.
  button->SetOnClick(nullptr);
  LUME_CHECK(root->HitTest(center) == card);
  LUME_CHECK(!tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == card);
  LUME_CHECK(tree.ClickTarget() == card.get());
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, center.x, center.y)));
  LUME_CHECK_EQ(button_clicks, 1);
  LUME_CHECK_EQ(card_clicks, 1);

  // Installing a new callback re-enables the Button on the next hit test.
  button->SetOnClick([&button_clicks] { ++button_clicks; });
  LUME_CHECK(root->HitTest(center) == button);
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, center.x, center.y)));
  LUME_CHECK(tree.PointerCapture() == button);
  LUME_CHECK(tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, center.x, center.y)));
  LUME_CHECK_EQ(button_clicks, 2);
  LUME_CHECK_EQ(card_clicks, 1);
}

LUME_TEST(callbackless_button_keeps_pressed_visual_on_direct_events) {
  auto button = std::make_shared<lume::Button>("Direct");
  button->SetWidth(100.0F);
  button->SetHeight(40.0F);
  button->Layout(100.0F, 40.0F);

  const lume::Point center = CenterOf(*button);
  const lume::PointerEvent down = MakeEvent(lume::PointerAction::kDown, center.x, center.y);
  const lume::PointerEvent up = MakeEvent(lume::PointerAction::kUp, center.x, center.y);

  // The legacy direct-call pressed visual is preserved for a callback-less
  // Button, but the Button no longer consumes the down/up events.
  const std::uint64_t before_down = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(!button->OnPointerEvent(down));
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before_down);
  const std::uint64_t before_up = lume::GlobalSceneGeneration().Value();
  LUME_CHECK(!button->OnPointerEvent(up));
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before_up);
}

auto main() -> int {
  return lume::test::RunAll();
}
